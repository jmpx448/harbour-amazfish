#include "garminrealtimesettings.h"
#include "protobuftools.h"

namespace {
const quint32 SMART_REALTIME_SETTINGS = 42;
const char *LOCALE = "fi_FI";

QByteArray smart(const QByteArray &service)
{
    QByteArray s;
    addByteArray(s, SMART_REALTIME_SETTINGS, service);
    return s;
}
}

// Read with GarminSettingsTool. deviceName is the Bluetooth name ("fenix 8 - 47mm"); the name in
// the device information is only "fenix". The sleep and theater modes are the 8th and 10th mode
// on both watches ((index << 16) | base), but the base differs, so the ids are kept per model.
GarminRealtimeSettings::FocusModes GarminRealtimeSettings::focusModes(const QString &deviceName)
{
    if (deviceName.startsWith(QLatin1String("fenix 8"), Qt::CaseInsensitive))
        return {527445, 658517};
    if (deviceName.startsWith(QLatin1String("Forerunner 170"), Qt::CaseInsensitive))
        return {527152, 658224};
    return {0, 0};
}

// InitRequest (service field 8): language 1, region 2.
QByteArray GarminRealtimeSettings::initRequest()
{
    QByteArray init;
    addByteArray(init, 1, QByteArray(LOCALE));
    addByteArray(init, 2, QByteArray("us"));
    QByteArray service;
    addByteArray(service, 8, init);
    return smart(service);
}

// ScreenDefinitionRequest (service field 1): screenId 1, unk2 2, locale 3.
QByteArray GarminRealtimeSettings::definitionRequest(quint32 screenId)
{
    QByteArray request;
    addVarint(request, 1, screenId);
    addVarint(request, 2, 0);
    addByteArray(request, 3, QByteArray(LOCALE));
    QByteArray service;
    addByteArray(service, 1, request);
    return smart(service);
}

// ScreenStateRequest (service field 3): screenId 1.
QByteArray GarminRealtimeSettings::stateRequest(quint32 screenId)
{
    QByteArray request;
    addVarint(request, 1, screenId);
    QByteArray service;
    addByteArray(service, 3, request);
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
