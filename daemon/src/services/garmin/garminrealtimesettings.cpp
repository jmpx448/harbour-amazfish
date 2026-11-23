#include "garminrealtimesettings.h"
#include "protobuftools.h"

namespace {
const quint32 SMART_REALTIME_SETTINGS = 42;

QByteArray smart(const QByteArray &service)
{
    QByteArray s;
    addByteArray(s, SMART_REALTIME_SETTINGS, service);
    return s;
}
}

// InitRequest (service field 8): language 1, region 2.
QByteArray GarminRealtimeSettings::initRequest()
{
    QByteArray init;
    addByteArray(init, 1, QByteArray("fi_FI"));
    addByteArray(init, 2, QByteArray("us"));
    QByteArray service;
    addByteArray(service, 8, init);
    return smart(service);
}

// ChangeRequest (service field 5): screenId 1, entryId 2, switch 3 { value 1 }.
QByteArray GarminRealtimeSettings::switchChangeRequest(quint32 screenId, quint32 entryId, bool enabled)
{
    QByteArray sw;
    addVarint(sw, 1, enabled ? 1 : 0);
    QByteArray request;
    addVarint(request, 1, screenId);
    addVarint(request, 2, entryId);
    addByteArray(request, 3, sw);
    QByteArray service;
    addByteArray(service, 5, request);
    return smart(service);
}
