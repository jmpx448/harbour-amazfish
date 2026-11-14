#ifndef GARMINHTTPPROXY_H
#define GARMINHTTPPROXY_H

#include <QByteArray>
#include <QHash>
#include <QSet>
#include <QList>
#include <QObject>
#include <QPair>

class QNetworkAccessManager;
class CommunicatorV2;

// Answers the watch's raw HTTP requests (Smart.connect_iq_http_service.raw_resource_request)
// as Garmin Connect does: the request goes to Garmin with the watch's own headers and the
// reply goes back to the watch. The watch has its own credentials once it has been set up
// with Garmin Connect. Only Garmin's weather service and the satellite data for the GPS
// (AGPS, which the watch downloads by data transfer) are passed on; every other request gets
// NETWORK_REQUEST_TIMED_OUT, so that the watch has an answer and does not keep retrying.
class GarminHttpProxy : public QObject
{
    Q_OBJECT
public:
    explicit GarminHttpProxy(CommunicatorV2 *communicator, QObject *parent = nullptr);

    // service: the ConnectIQHTTPService message. Returns true if it is a raw resource
    // request, which is then answered now or when Garmin replies.
    bool handleService(quint16 requestId, const QByteArray &service);

    // service: the DataTransferService message. The watch downloads answers it asked to get
    // by data transfer (AGPS data) in chunks. Returns true if it was a download request.
    bool handleDataTransfer(quint16 requestId, const QByteArray &service);

private:
    typedef QList<QPair<QByteArray, QByteArray>> Headers;
    void sendRawResponse(quint16 requestId, int status, int httpStatus, const QByteArray &body, const Headers &headers,
                         const QByteArray &xferItem = QByteArray());

    CommunicatorV2 *mCommunicator;
    QNetworkAccessManager *mNetwork;
    QSet<quint16> mInFlight;             // requests waiting for Garmin: a repeat is not fetched again
    QHash<quint32, QByteArray> mTransfers; // answers the watch downloads by data transfer
    QList<quint32> mTransferOrder;       // oldest first
    quint32 mNextTransferId;
};

#endif // GARMINHTTPPROXY_H
