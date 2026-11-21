#include "garminquickreplies.h"
#include "protobuftools.h"
#include "amazfishconfig.h"

#include <QCoreApplication>
#include <QDebug>

namespace {
// Smart.sms_notification_service
const quint32 SMART_SMS_NOTIFICATION_SERVICE = 16;
// SmsNotificationService fields
const quint32 SERVICE_CANNED_LIST_CHANGED = 3;
const quint32 SERVICE_CANNED_LIST_REQUEST = 4;
const quint32 SERVICE_CANNED_LIST_RESPONSE = 5;
// CannedListType
const quint64 SMS_MESSAGE_RESPONSE = 1;
// SmsCannedListResponse: status 1, lists 2; SmsCannedList: type 1, responses 2
const quint64 STATUS_SUCCESS = 0;
const quint64 STATUS_GENERIC_ERROR = 1;
}

QStringList GarminQuickReplies::replies()
{
    QStringList list;
    const QStringList lines = AmazfishConfig::instance()->quickReplies().split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        const QString reply = line.trimmed();
        if (!reply.isEmpty())
            list << reply;
    }
    if (list.isEmpty()) {
        list << QCoreApplication::translate("GarminQuickReplies", "OK")
             << QCoreApplication::translate("GarminQuickReplies", "Yes")
             << QCoreApplication::translate("GarminQuickReplies", "No")
             << QCoreApplication::translate("GarminQuickReplies", "I'll get back to you soon")
             << QCoreApplication::translate("GarminQuickReplies", "I'm busy, I'll call later")
             << QCoreApplication::translate("GarminQuickReplies", "On my way");
    }
    return list;
}

QByteArray GarminQuickReplies::answerRequest(const QByteArray &service)
{
    // Find the request in the service and the list types it asks for.
    QList<quint64> types;
    bool isRequest = false;
    int cursor = 0;
    while (cursor < service.size()) {
        quint32 field;
        quint8 wireType;
        QByteArray data;
        int next;
        if (!parseField(service, cursor, field, wireType, data, next))
            return QByteArray();
        cursor = next;
        if (field != SERVICE_CANNED_LIST_REQUEST || wireType != 2)
            continue;
        isRequest = true;
        int c = 0;
        while (c < data.size()) {
            quint32 f;
            quint8 w;
            QByteArray d;
            int n;
            if (!parseField(data, c, f, w, d, n))
                break;
            c = n;
            if (f != 1)
                continue;
            if (w == 0) {
                quint64 v;
                int read;
                if (decodeVarint(d, v, read))
                    types << v;
            } else if (w == 2) { // packed
                int p = 0;
                while (p < d.size()) {
                    quint64 v;
                    int read;
                    if (!decodeVarint(d.mid(p), v, read) || read <= 0)
                        break;
                    types << v;
                    p += read;
                }
            }
        }
    }
    if (!isRequest)
        return QByteArray();

    // Only the message replies: a rejected call cannot be answered with a text from here.
    QByteArray response;
    // A request without types is taken as one for the message replies.
    if (types.isEmpty() || types.contains(SMS_MESSAGE_RESPONSE)) {
        addVarint(response, 1, STATUS_SUCCESS);
        QByteArray list;
        addVarint(list, 1, SMS_MESSAGE_RESPONSE);
        for (const QString &reply : replies())
            addByteArray(list, 2, reply.toUtf8());
        addByteArray(response, 2, list);
    } else {
        addVarint(response, 1, STATUS_GENERIC_ERROR);
    }
    qInfo() << Q_FUNC_INFO << "Garmin: quick reply list asked for types" << types;
    QByteArray answer;
    addByteArray(answer, SERVICE_CANNED_LIST_RESPONSE, response);
    QByteArray smart;
    addByteArray(smart, SMART_SMS_NOTIFICATION_SERVICE, answer);
    return smart;
}

QByteArray GarminQuickReplies::listChanged()
{
    QByteArray changed;
    addVarint(changed, 1, SMS_MESSAGE_RESPONSE);
    QByteArray service;
    addByteArray(service, SERVICE_CANNED_LIST_CHANGED, changed);
    QByteArray smart;
    addByteArray(smart, SMART_SMS_NOTIFICATION_SERVICE, service);
    return smart;
}
