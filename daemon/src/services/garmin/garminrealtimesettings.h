#ifndef GARMINREALTIMESETTINGS_H
#define GARMINREALTIMESETTINGS_H

#include <QByteArray>

// Smart.realtime_settings_service (field 42; Gadgetbridge's gdi_realtime_settings.proto): the
// phone can change the watch's settings menu. Only switches are used here (focus modes).
class GarminRealtimeSettings
{
public:
    // Focus mode screens of the Forerunner 170 menu (Settings -> Focus modes); entry 0 is the
    // on/off switch of the mode.
    enum : quint32 {
        FOCUS_SLEEP = 527152,
        FOCUS_THEATER = 658224
    };

    static QByteArray initRequest();
    static QByteArray switchChangeRequest(quint32 screenId, quint32 entryId, bool enabled);
};

#endif
