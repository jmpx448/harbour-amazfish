#include "garminhttpproxy.h"
#include "communicator_v2.h"
#include "protobuftools.h"

#include <QDateTime>
#include <QDebug>
// Log lines are qInfo(): they stay visible when debug output is turned off
// (QT_LOGGING_RULES=*.debug=false). They name host and path only.
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

namespace {

// ConnectIQHTTPService fields (gdi_http.proto)
const quint32 SERVICE_RAW_RESOURCE_REQUEST = 5;
const quint32 SERVICE_RAW_RESOURCE_RESPONSE = 6;
// RawResourceRequest fields
const quint32 REQ_URL = 1;
const quint32 REQ_METHOD = 3;
const quint32 REQ_HEADERS = 5;
const quint32 REQ_USE_DATA_XFER = 6;
// RawResourceResponse fields and statuses
const quint32 RESP_STATUS = 1;
const quint32 RESP_HTTP_STATUS = 2;
const quint32 RESP_DATA = 3;
const quint32 RESP_HEADERS = 5;
const int RAW_OK = 100;
const int RAW_NETWORK_REQUEST_TIMED_OUT = 200;
// RawResourceRequest.HTTPMethod
const quint64 METHOD_GET = 1;
// Smart.connect_iq_http_service
const quint32 SMART_HTTP_SERVICE = 2;

const quint32 RESP_XFER_DATA = 4;
// Smart.data_transfer_service, DataTransferService and DataDownloadRequest/Response fields
const quint32 SMART_DATA_TRANSFER_SERVICE = 7;
const quint32 XFER_DOWNLOAD_REQUEST = 1;
const quint32 XFER_DOWNLOAD_RESPONSE = 2;
const int DOWNLOAD_SUCCESS = 1;
const int DOWNLOAD_INVALID_ID = 2;
const int DOWNLOAD_INVALID_OFFSET = 3;

const int REQUEST_TIMEOUT_MS = 30000;
const qint64 MAX_RESPONSE_BYTES = 64 * 1024;        // answered within the protobuf message
const qint64 MAX_TRANSFER_BYTES = 1024 * 1024;      // answered by data transfer (AGPS)
const int MAX_TRANSFERS = 4;

// Only Garmin's weather service and its satellite data for the GPS (AGPS, by data transfer).
// The watch sends its own credentials with the request.
bool isAllowed(const QUrl &url, bool dataTransfer)
{
    if (url.scheme() != QLatin1String("https"))
        return false;
    if (dataTransfer)
        return url.host() == QLatin1String("api.gcs.garmin.com") && url.path().startsWith(QLatin1String("/ephemeris/"));
    // cache.dciwx.com is Garmin's weather provider (the watch asks it for wind maps).
    return (url.host() == QLatin1String("api.gcs.garmin.com") || url.host() == QLatin1String("cache.dciwx.com"))
            && url.path().startsWith(QLatin1String("/weather/"));
}

quint64 varintValue(const QByteArray &bytes)
{
    quint64 value = 0;
    int read = 0;
    decodeVarint(bytes, value, read);
    return value;
}

} // namespace

GarminHttpProxy::GarminHttpProxy(CommunicatorV2 *communicator, QObject *parent)
    : QObject(parent)
    , mCommunicator(communicator)
    , mNetwork(new QNetworkAccessManager(this))
    , mNextTransferId(quint32(QDateTime::currentMSecsSinceEpoch() & 0x3fffffff))
{
}

bool GarminHttpProxy::handleService(quint16 requestId, const QByteArray &service)
{
    QByteArray request;
    int cursor = 0;
    while (cursor < service.size()) {
        quint32 field;
        quint8 wireType;
        QByteArray data;
        int next;
        if (!parseField(service, cursor, field, wireType, data, next))
            break;
        if (field == SERVICE_RAW_RESOURCE_REQUEST && wireType == 2)
            request = data;
        cursor = next;
    }
    if (request.isEmpty()) {
        qInfo() << Q_FUNC_INFO << "Garmin: HTTP service message without a raw resource request";
        return false;
    }

    QUrl url;
    quint64 method = METHOD_GET;
    bool useDataXfer = false;
    Headers headers;
    cursor = 0;
    while (cursor < request.size()) {
        quint32 field;
        quint8 wireType;
        QByteArray data;
        int next;
        if (!parseField(request, cursor, field, wireType, data, next))
            break;
        if (field == REQ_URL && wireType == 2) {
            url = QUrl(QString::fromUtf8(data));
        } else if (field == REQ_METHOD && wireType == 0) {
            method = varintValue(data);
        } else if (field == REQ_USE_DATA_XFER && wireType == 0) {
            useDataXfer = varintValue(data) != 0;
        } else if (field == REQ_HEADERS && wireType == 2) {
            QByteArray key, value;
            int c = 0;
            while (c < data.size()) {
                quint32 f;
                quint8 w;
                QByteArray d;
                int n;
                if (!parseField(data, c, f, w, d, n))
                    break;
                if (f == 1)
                    key = d;
                else if (f == 2)
                    value = d;
                c = n;
            }
            if (!key.isEmpty())
                headers.append(qMakePair(key, value));
        }
        cursor = next;
    }

    // Host and path only: the query carries the location and the headers the credentials.
    qInfo() << Q_FUNC_INFO << "Garmin: HTTP request" << requestId << "method" << method
             << url.host() << url.path() << "data transfer" << useDataXfer;

    if (mInFlight.contains(requestId)) {
        qInfo() << Q_FUNC_INFO << "Garmin: HTTP request" << requestId << "repeated, already asked from Garmin";
        return true;
    }
    if (!url.isValid() || method != METHOD_GET || !isAllowed(url, useDataXfer)) {
        qInfo() << Q_FUNC_INFO << "Garmin: HTTP request not passed on, answering timed out";
        sendRawResponse(requestId, RAW_NETWORK_REQUEST_TIMED_OUT, 0, QByteArray(), Headers());
        return true;
    }

    QNetworkRequest networkRequest(url);
    for (const auto &header : headers) {
        // Accept-Encoding is passed on as well: Qt then leaves a gzip reply compressed and
        // the watch gets it as Garmin sent it, with its Content-Encoding.
        networkRequest.setRawHeader(header.first, header.second);
    }
    QNetworkReply *reply = mNetwork->get(networkRequest);
    mInFlight.insert(requestId);

    QTimer *timeout = new QTimer(reply);
    timeout->setSingleShot(true);
    connect(timeout, &QTimer::timeout, reply, &QNetworkReply::abort);
    timeout->start(REQUEST_TIMEOUT_MS);

    connect(reply, &QNetworkReply::finished, this, [this, reply, requestId, useDataXfer]() {
        reply->deleteLater();
        mInFlight.remove(requestId);
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (httpStatus == 0) { // no reply: network error, timeout
            qInfo() << "Garmin: HTTP request" << requestId << "failed:" << reply->errorString();
            sendRawResponse(requestId, RAW_NETWORK_REQUEST_TIMED_OUT, 0, QByteArray(), Headers());
            return;
        }
        const qint64 limit = useDataXfer ? MAX_TRANSFER_BYTES : MAX_RESPONSE_BYTES;
        const QByteArray body = reply->read(limit + 1);
        if (body.size() > limit) {
            qInfo() << "Garmin: HTTP request" << requestId << "answer too large, not passed on";
            sendRawResponse(requestId, RAW_NETWORK_REQUEST_TIMED_OUT, 0, QByteArray(), Headers());
            return;
        }
        Headers headers;
        for (const QByteArray &name : { QByteArray("Content-Type"), QByteArray("Content-Encoding") }) {
            if (reply->hasRawHeader(name))
                headers.append(qMakePair(name, reply->rawHeader(name)));
        }
        qInfo() << "Garmin: HTTP request" << requestId << "answered" << httpStatus << body.size() << "bytes"
                << (useDataXfer ? "by data transfer" : "");
        if (useDataXfer && httpStatus == 200) {
            // The watch downloads the data with DataTransferService requests.
            const quint32 id = mNextTransferId++;
            mTransfers.insert(id, body);
            mTransferOrder.append(id);
            while (mTransferOrder.size() > MAX_TRANSFERS)
                mTransfers.remove(mTransferOrder.takeFirst());
            QByteArray item;
            addVarint(item, 1, id);
            addVarint(item, 2, quint64(body.size()));
            sendRawResponse(requestId, RAW_OK, httpStatus, QByteArray(), headers, item);
            return;
        }
        sendRawResponse(requestId, RAW_OK, httpStatus, body, headers);
    });
    return true;
}

void GarminHttpProxy::sendRawResponse(quint16 requestId, int status, int httpStatus, const QByteArray &body, const Headers &headers, const QByteArray &xferItem)
{
    QByteArray response;
    addVarint(response, RESP_STATUS, quint64(status));
    if (status == RAW_OK) {
        addVarint(response, RESP_HTTP_STATUS, quint64(httpStatus));
        if (xferItem.isEmpty())
            addByteArray(response, RESP_DATA, body);
        else
            addByteArray(response, RESP_XFER_DATA, xferItem);
        for (const auto &header : headers) {
            QByteArray h;
            addByteArray(h, 1, header.first);
            addByteArray(h, 2, header.second);
            addByteArray(response, RESP_HEADERS, h);
        }
    }
    QByteArray service;
    addByteArray(service, SERVICE_RAW_RESOURCE_RESPONSE, response);
    QByteArray smart;
    addByteArray(smart, SMART_HTTP_SERVICE, service);
    if (mCommunicator)
        mCommunicator->sendProtobufResponse(requestId, smart);
}

bool GarminHttpProxy::handleDataTransfer(quint16 requestId, const QByteArray &service)
{
    QByteArray request;
    int cursor = 0;
    while (cursor < service.size()) {
        quint32 field;
        quint8 wireType;
        QByteArray data;
        int next;
        if (!parseField(service, cursor, field, wireType, data, next))
            break;
        if (field == XFER_DOWNLOAD_REQUEST && wireType == 2)
            request = data;
        cursor = next;
    }
    if (request.isEmpty()) {
        qInfo() << Q_FUNC_INFO << "Garmin: data transfer message is not a download request";
        return false;
    }
    quint64 id = 0, offset = 0, maxChunk = 0;
    cursor = 0;
    while (cursor < request.size()) {
        quint32 field;
        quint8 wireType;
        QByteArray data;
        int next;
        if (!parseField(request, cursor, field, wireType, data, next))
            break;
        if (wireType == 0) {
            if (field == 1)
                id = varintValue(data);
            else if (field == 2)
                offset = varintValue(data);
            else if (field == 3)
                maxChunk = varintValue(data);
        }
        cursor = next;
    }

    QByteArray response;
    const QByteArray stored = mTransfers.value(quint32(id));
    int status = DOWNLOAD_SUCCESS;
    QByteArray chunk;
    if (!mTransfers.contains(quint32(id)))
        status = DOWNLOAD_INVALID_ID;
    else if (offset > quint64(stored.size()))
        status = DOWNLOAD_INVALID_OFFSET;
    else
        chunk = stored.mid(int(offset), maxChunk > 0 ? int(qMin<quint64>(maxChunk, 1024 * 1024)) : -1);
    addVarint(response, 1, quint64(status));
    addVarint(response, 2, id);
    addVarint(response, 3, offset);
    if (status == DOWNLOAD_SUCCESS)
        addByteArray(response, 4, chunk);
    qInfo() << Q_FUNC_INFO << "Garmin: data transfer" << id << "offset" << offset << "of" << stored.size()
            << "chunk" << chunk.size() << "status" << status;

    QByteArray xfer;
    addByteArray(xfer, XFER_DOWNLOAD_RESPONSE, response);
    QByteArray smart;
    addByteArray(smart, SMART_DATA_TRANSFER_SERVICE, xfer);
    if (mCommunicator)
        mCommunicator->sendProtobufResponse(requestId, smart);
    return true;
}
