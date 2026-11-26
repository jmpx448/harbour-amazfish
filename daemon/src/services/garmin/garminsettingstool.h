#ifndef GARMINSETTINGSTOOL_H
#define GARMINSETTINGSTOOL_H

#include <QObject>
#include <QList>

class CommunicatorV2;
class QTimer;
class QFileSystemWatcher;

// Developer tool, off by default: reads the watch's settings menu through the realtime
// settings service (Smart field 42), for example to find the focus mode screens of a new model.
// On when the daemon runs with AMAZFISH_GARMIN_SETTINGS_TOOL=1 (a systemd drop-in). Commands are
// written to /tmp/amazfish-rts/komento, one per file:
//   crawl                            the whole menu tree (at most 150 screens)
//   read <screen>                    one screen: definition and state
//   change <screen> <entry> <0|1>    turn a switch on or off
// Everything the watch answers is written to /tmp/amazfish-rts.txt (the menu, no user data).
class GarminSettingsTool : public QObject
{
    Q_OBJECT
public:
    explicit GarminSettingsTool(CommunicatorV2 *communicator);
    static bool enabled();

    void connected();
    void disconnected();
    void received(const QByteArray &service);

private:
    void command();
    void requestScreens(const QList<quint32> &screens);
    void sendNextScreen();
    void sendScreen(quint32 screen);

    CommunicatorV2 *mCommunicator;
    QList<quint32> mRequested;
    QList<quint32> mQueue;
    QTimer *mTimer;
    QFileSystemWatcher *mWatcher = nullptr;
    bool mConnected = false;
    bool mCommandRetried = false;
};

#endif
