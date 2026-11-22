#include "garmindevice.h"
#include "amazfishconfig.h"
#include "deviceinfoservice.h"
#include "hrmservice.h"
#include "services/garmin/communicator_v2.h"
#include "services/garmin/garmintypes.h"
#include "services/garmin/garminweathermessage.h"

#include <QDateTime>
#include <QTime>
#include <QTimer>
#include <QDomDocument>
#include <QStringList>

const char* UUID_SERVICE_GARMIN_GFDI_V0 = "9b012401-bc30-ce9a-e111-0f67e491abde";
const char* UUID_CHARACTERISTIC_GARMIN_GFDI_V0_SEND = "df334c80-e6a7-d082-274a-78fc66f85e16";
const char* UUID_CHARACTERISTIC_GARMIN_GFDI_V0_RECEIVE = "4acbcd28-7425-868e-f447-915c8f00d0cb";

const char* UUID_SERVICE_GARMIN_GFDI_V1 = "6a4e2401-667b-11e3-949a-0800200c9a66";
const char* UUID_CHARACTERISTIC_GARMIN_GFDI_V1_SEND = "6a4e4c80-667b-11e3-949a-0800200c9a66";
const char* UUID_CHARACTERISTIC_GARMIN_GFDI_V1_RECEIVE = "6a4ecd28-667b-11e3-949a-0800200c9a66";

const char* UUID_SERVICE_GARMIN_ML_GFDI = "6a4e2800-667b-11e3-949a-0800200c9a66";

GarminDevice::GarminDevice(const QString &pairedName, QObject *parent) : AbstractDevice(pairedName, parent)
{
    qDebug() << Q_FUNC_INFO << pairedName;
    connect(this, &QBLEDevice::propertiesChanged, this, &GarminDevice::onPropertiesChanged, Qt::UniqueConnection);
    m_pairing= false;
    // Start from the time, so that ids stay new when the daemon restarts and the watch still
    // keeps notifications sent before.
    mNextNotificationId = qint32((QDateTime::currentMSecsSinceEpoch() / 1000) & 0x3FFFFFFF);
}

Amazfish::Features GarminDevice::supportedFeatures() const
{

    //HRM and steps should be supported on all devices

    Amazfish::Features features = Amazfish::Feature::FEATURE_NONE
        | Amazfish::Feature::FEATURE_HRM
        | Amazfish::Feature::FEATURE_STEPS
        | Amazfish::Feature::FEATURE_ALERT
        | Amazfish::Feature::FEATURE_WEATHER;
#ifdef MER_EDITION_SAILFISH
    // Replies use the nemo notifications' remote actions.
    features |= Amazfish::Feature::FEATURE_NOTIFICATIONREPLIES;
#endif
    return features;
}


Amazfish::DataTypes GarminDevice::supportedDataTypes() const
{
    return Amazfish::DataType::TYPE_SPO2
            | Amazfish::DataType::TYPE_HRV
            | Amazfish::DataType::TYPE_HEART_RATE
            ;

}

QString GarminDevice::deviceType() const
{
    return "garmin";
}

AbstractFirmwareInfo *GarminDevice::firmwareInfo(const QByteArray &bytes, const QString &path)
{
    Q_UNUSED(bytes);
    Q_UNUSED(path);
    qDebug() << Q_FUNC_INFO;
    return nullptr;
}

void GarminDevice::sendAlert(const Amazfish::WatchNotification &notification)
{
    qDebug() << Q_FUNC_INFO << "notification from " << notification.appName;
    if (mNotificationHandler)
    {
        NotificationSpec note;
        note.body = notification.body;
        note.sourceName = notification.appName;
        note.title = notification.summary;
        // The watch shows the subtitle below the title, in smaller text.
        note.subtitle = notification.appLabel;
        // Configure notification type based on Appname (small list so far, needs to be extended);
        if (notification.appName=="Whisperfish")
            note.notificationType=NotificationType::GenericSocial;
        else if (notification.appName=="Signal")
            note.notificationType=NotificationType::GenericSocial;
        // It seems for emails we don't see the app name but the sender address. Bug or feature?
        else if (notification.appName.contains('@'))
            note.notificationType=NotificationType::GenericEmail;
        else if (notification.appName=="Calendar")
            note.notificationType=NotificationType::GenericCalendar;
        else note.notificationType = NotificationType::Generic;
        // A notification that can be answered is a message: the watch offers its reply list only
        // for messages (category SMS, as Gadgetbridge sends chat apps).
        if (!notification.replyLabel.isEmpty()) {
            note.notificationType = NotificationType::GenericChat;
            qInfo() << Q_FUNC_INFO << "Garmin: notification" << notification.id << "of" << notification.appName << "can be answered";
        }
        // The watch replaces a notification it already has with the same id. Chat apps (Jolla
        // Messages, Threesea) keep one notification per conversation and replace its text with
        // each new message, so a chat message gets a new id on the watch and the earlier
        // messages stay readable there. Other notifications that change (e.g. a list) keep
        // their id, so the watch shows only the latest text.
        const QString &category = notification.category;
        const bool chatMessage = category.startsWith(QLatin1String("x-nemo.messaging."))
                || category == QLatin1String("im") || category.startsWith(QLatin1String("im."));
        const bool update = !chatMessage && mWatchNotificationIds.contains(notification.id);
        if (notification.id == 0) {
            // Not a phone notification (calendar reminder, Amazfish's own alert): always new, never closed.
            note.id = mNextNotificationId++;
        } else if (!update) {
            if (mWatchNotificationIds.size() >= 100)
                mWatchNotificationIds.clear();
            QList<qint32> &ids = mWatchNotificationIds[notification.id];
            ids.append(mNextNotificationId++);
            if (ids.size() > 20)
                ids.removeFirst();
            note.id = ids.last();
        } else {
            note.id = mWatchNotificationIds.value(notification.id).last();
        }
        // Without a banner on the phone, an update changes the notification on the watch quietly.
        note.quietUpdate = update && !notification.preview;
        note.replyTitle = notification.replyLabel;
        // The watch asks for the actions (Dismiss and Reply) only when the notification says it has them.
        note.hasActions = !note.replyTitle.isEmpty();
        mNotificationHandler->onNotification(note);
    }
    else qDebug() << Q_FUNC_INFO << "Garmin: No notification handler!";
}

void GarminDevice::sendAlertClosed(quint32 nid, quint32 reason)
{
    // Closed by the user or by the app (e.g. a chat read on the phone): remove it, and for a chat all its messages,
    // from the watch too. A notification that only expired on the phone (reason 1) stays on the watch.
    if (reason != 2 && reason != 3)
        return;
    if (!mNotificationHandler || !mWatchNotificationIds.contains(int(nid)))
        return;
    const QList<qint32> ids = mWatchNotificationIds.take(int(nid));
    for (qint32 id : ids)
        mNotificationHandler->removeNotification(id);
}

void GarminDevice::incomingCall(const QString &caller)
{
    qDebug() << Q_FUNC_INFO << caller;
    if (mNotificationHandler)
    {
        CallSpec call;
        call.name = caller;
        call.command = CallCommand::Incoming;
        mNotificationHandler->onSetCallState(call);
    }
    else qDebug() << Q_FUNC_INFO << "Garmin: No notification handler!";
}

void GarminDevice::incomingCallEnded()
{
    qDebug() << Q_FUNC_INFO;
    if (mNotificationHandler)
    {
        CallSpec call;
        call.command = CallCommand::End;
        mNotificationHandler->onSetCallState(call);
    }
    else qDebug() << Q_FUNC_INFO << "Garmin: No notification handler!";
}

namespace {
// One MusicControlEntityUpdate (5049) record: [len][entityId][ordinal][0][utf8 value].
// len counts its own byte plus the three header bytes; a value is at most 252 bytes.
constexpr quint8 MUSIC_ENTITY_PLAYER = 0;
constexpr quint8 MUSIC_ENTITY_TRACK = 2;
constexpr quint8 PLAYER_PLAYBACK_INFO = 1;
constexpr quint8 TRACK_ARTIST = 0;
constexpr quint8 TRACK_ALBUM = 1;
constexpr quint8 TRACK_TITLE = 2;
constexpr quint8 TRACK_DURATION = 3;

// MusicControl command ordinals, same list as sent in the capabilities reply.
constexpr quint8 MUSIC_CMD_PLAYPAUSE = 0;
constexpr quint8 MUSIC_CMD_NEXT = 1;
constexpr quint8 MUSIC_CMD_PREV = 2;
constexpr quint8 MUSIC_CMD_VOLUP = 3;
constexpr quint8 MUSIC_CMD_VOLDOWN = 4;

void appendMusicEntityRecord(QByteArray& payload, quint8 entityId, quint8 ordinal, const QString& value)
{
    QString text = value;
    QByteArray bytes = text.toUtf8();
    while (bytes.size() > 252) {
        text.chop(1);
        bytes = text.toUtf8();
    }
    payload.append(char(bytes.size() + 3));
    payload.append(char(entityId));
    payload.append(char(ordinal));
    payload.append(char(0)); // 4th byte, purpose unknown, Gadgetbridge sends 0
    payload.append(bytes);
}
}

void GarminDevice::setMusicStatus(bool playing, const QString& title, const QString& artist, const QString& album, int duration, int position)
{
    qDebug() << Q_FUNC_INFO << playing << artist << album << title;
    if (!mCommunicator) {
        return;
    }
    QByteArray payload;
    appendMusicEntityRecord(payload, MUSIC_ENTITY_TRACK, TRACK_ARTIST, artist);
    appendMusicEntityRecord(payload, MUSIC_ENTITY_TRACK, TRACK_ALBUM, album);
    appendMusicEntityRecord(payload, MUSIC_ENTITY_TRACK, TRACK_TITLE, title);
    appendMusicEntityRecord(payload, MUSIC_ENTITY_TRACK, TRACK_DURATION, QString::number(duration));
    // PLAYER.PLAYBACK_INFO is "playing,rate,position"; the rate stays 1.0 while playing.
    appendMusicEntityRecord(payload, MUSIC_ENTITY_PLAYER, PLAYER_PLAYBACK_INFO,
        QString(playing ? "1,1.0," : "0,0.0,") + QString::number(position));
    mCommunicator->sendMessage("MUSIC UPDATE", wrapInGfdiEnvelope(MessageId::MusicControlEntityUpdate, payload));
}

void GarminDevice::phoneAlarm(quint32 cookie, const QString &title, bool canSnooze)
{
    if (!mNotificationHandler)
        return;
    // The dialog can open again for the same alarm; then the watch replaces the notification.
    if (!mAlarmNotificationIds.contains(cookie))
        mAlarmNotificationIds.insert(cookie, mNextNotificationId++);

    // As a call, the watch shows the buttons at its own buttons: accept (green, START) dismisses and reject (red)
    // snoozes, but without their titles. As a notification, the buttons are in a menu with their titles.
    const bool asCall = AmazfishConfig::instance()->devicePhoneAlarmAsCall();
    NotificationSpec note = NotificationSpec::create(mAlarmNotificationIds.value(cookie),
        asCall ? NotificationType::GenericPhone : NotificationType::GenericAlarmClock);
    note.title = title.isEmpty() ? tr("Alarm") : title;
    note.body = QTime::currentTime().toString(QStringLiteral("HH:mm"));
    note.sourceName = tr("Alarm");
    // The order of the buttons gives the index in onNotificationCustomAction(). Positions: 2 right, 4 left.
    const NotificationAction dismiss
        = asCall ? NotificationAction::ACCEPT_INCOMING_CALL : NotificationAction::CUSTOM_ACTION_1;
    const NotificationAction snooze
        = asCall ? NotificationAction::REJECT_INCOMING_CALL : NotificationAction::CUSTOM_ACTION_2;
    note.customActions << NotificationSpec::CustomAction{tr("Dismiss"), quint8(dismiss), quint8(asCall ? 2 : 0)};
    if (canSnooze) {
        mAlarmsWithoutSnooze.remove(cookie);
        note.customActions << NotificationSpec::CustomAction{tr("Snooze"), quint8(snooze), quint8(asCall ? 4 : 0)};
    } else {
        mAlarmsWithoutSnooze.insert(cookie);
        // As a call the watch always shows the red button too: there it dismisses as well.
        if (asCall)
            note.customActions << NotificationSpec::CustomAction{tr("Dismiss"), quint8(snooze), 4};
    }
    mNotificationHandler->onNotification(note);
}

void GarminDevice::phoneAlarmStopped(quint32 cookie)
{
    mAlarmsWithoutSnooze.remove(cookie);
    if (mNotificationHandler && mAlarmNotificationIds.contains(cookie))
        mNotificationHandler->removeNotification(mAlarmNotificationIds.take(cookie));
}

quint32 GarminDevice::phoneNotificationId(qint32 watchId) const
{
    for (auto it = mWatchNotificationIds.constBegin(); it != mWatchNotificationIds.constEnd(); ++it) {
        if (it.value().contains(watchId))
            return quint32(it.key());
    }
    return 0;
}

void GarminDevice::onNotificationReplyChosen(qint32 notificationId, const QString &text)
{
    const quint32 nid = phoneNotificationId(notificationId);
    if (nid != 0)
        emit notificationReply(nid, text);
    else
        qInfo() << Q_FUNC_INFO << "No phone notification for watch notification" << notificationId;
}

void GarminDevice::onNotificationDismissed(qint32 notificationId)
{
    // Dismissed on the watch: close it on the phone too, as Gadgetbridge does.
    const quint32 nid = phoneNotificationId(notificationId);
    if (nid != 0)
        emit notificationDismissed(nid);
}

void GarminDevice::onNotificationCustomAction(qint32 notificationId, int index)
{
    const quint32 cookie = mAlarmNotificationIds.key(notificationId, 0);
    if (cookie == 0)
        return;
    mAlarmNotificationIds.remove(cookie);
    const bool dismissOnly = mAlarmsWithoutSnooze.remove(cookie);
    const bool snooze = index == 1 && !dismissOnly;
    emit phoneAlarmResponse(cookie, snooze);
}

void GarminDevice::onPropertiesChanged(QString interface, QVariantMap map, QStringList list)
{
    qDebug() << Q_FUNC_INFO << interface << map << list;

    if (interface == "org.bluez.Device1") {
        // Captured before initialise(): on a first connect that call creates the communicator and
        // its constructor talks to the watch. Only a reconnect has nothing created and needs a re-run.
        CommunicatorV2* svc = mCommunicator.data();
        if (deviceProperty("ServicesResolved").toBool() ) {
            initialise();
            if (svc) {
                qDebug() << Q_FUNC_INFO << "Garmin: Communicator already exists, re-initialising";
                svc->onConnectionStateChange(true);
                // drv_createService() set this state on the first connect and is not reached again.
                setConnectionState("authenticated");
            }
        }
        if (map.contains("Connected")) {
            bool value = map["Connected"].toBool();
            if (!value) {
                // A weather request from this connection must not be answered on the next one.
                mWeatherRequested = false;
                mWeatherRefreshRequested = false;
                setConnectionState("disconnected");
                if (svc)
                {
                    qDebug() << Q_FUNC_INFO << "Garmin: Communicator already exists, sending disconnect";
                    svc->onConnectionStateChange(false);
                }
            } else {
                setConnectionState("connected");
            }
        }
    }
}
void GarminDevice::onAnswerCallEvent() {
    emit deviceEvent(AbstractDevice::EVENT_ANSWER_CALL);
}

void GarminDevice::onRejectCallEvent(){
    emit deviceEvent(AbstractDevice::EVENT_DECLINE_CALL);
}

void GarminDevice::onFindPhoneRequested()
{
    emit deviceEvent(AbstractDevice::EVENT_FIND_PHONE);
}

void GarminDevice::onFindPhoneCancelled()
{
    emit deviceEvent(AbstractDevice::EVENT_CANCEL_FIND_PHONE);
}

void GarminDevice::onMusicControlCommand(quint8 command)
{
    switch (command) {
    case MUSIC_CMD_PLAYPAUSE:
        emit deviceEvent(AbstractDevice::EVENT_MUSIC_PLAYPAUSE);
        break;
    case MUSIC_CMD_NEXT:
        emit deviceEvent(AbstractDevice::EVENT_MUSIC_NEXT);
        break;
    case MUSIC_CMD_PREV:
        emit deviceEvent(AbstractDevice::EVENT_MUSIC_PREV);
        break;
    case MUSIC_CMD_VOLUP:
        emit deviceEvent(AbstractDevice::EVENT_MUSIC_VOLUP);
        break;
    case MUSIC_CMD_VOLDOWN:
        emit deviceEvent(AbstractDevice::EVENT_MUSIC_VOLDOWN);
        break;
    default:
        qDebug() << Q_FUNC_INFO << "Garmin: Unknown music command" << command;
    }
}

QBLEService *GarminDevice::drv_createService(const QString &uuid, const QString &path)
{
    qDebug() << Q_FUNC_INFO << "Creating Communicator service for Garmin";
    // Only the preferred GFDI generation gets a CommunicatorV2.
    if (uuid != mPreferredService) {
        return nullptr;
    }

    QSharedPointer<CommunicatorV2> com = QSharedPointer<CommunicatorV2>::create(path, this);
    if (com) {
        mCommunicator = com;
        connect(com.data(), &CommunicatorV2::informationChanged, this, &GarminDevice::informationChanged, Qt::UniqueConnection);
        // add notification handler
        qDebug() << Q_FUNC_INFO << "Garmin: Adding notification handler";
        if (!mNotificationHandler)
            mNotificationHandler = QSharedPointer<GarminNotificationHandler>::create(mCommunicator);
        connect(com.data(), &CommunicatorV2::NotificationDataRequested, mNotificationHandler.data(), &GarminNotificationHandler::onNotificationDataRequested);
        connect(com.data(), &CommunicatorV2::NotificationPerformAction, mNotificationHandler.data(), &GarminNotificationHandler::onNotificationPerformAction);
        connect(mNotificationHandler.data(), &GarminNotificationHandler::acceptIncomingCall, this, &GarminDevice::onAnswerCallEvent);
        connect(mNotificationHandler.data(), &GarminNotificationHandler::rejectIncomingCall, this, &GarminDevice::onRejectCallEvent);
        connect(com.data(), &CommunicatorV2::weatherRequestReceived, this, &GarminDevice::onWeatherRequestReceived, Qt::UniqueConnection);
        connect(com.data(), &CommunicatorV2::findPhoneRequested, this, &GarminDevice::onFindPhoneRequested, Qt::UniqueConnection);
        connect(com.data(), &CommunicatorV2::findPhoneCancelled, this, &GarminDevice::onFindPhoneCancelled, Qt::UniqueConnection);
        connect(com.data(), &CommunicatorV2::musicControlCommand, this, &GarminDevice::onMusicControlCommand, Qt::UniqueConnection);
        connect(mNotificationHandler.data(), &GarminNotificationHandler::customAction, this, &GarminDevice::onNotificationCustomAction, Qt::UniqueConnection);
        connect(mNotificationHandler.data(), &GarminNotificationHandler::replyChosen, this, &GarminDevice::onNotificationReplyChosen, Qt::UniqueConnection);
        connect(mNotificationHandler.data(), &GarminNotificationHandler::dismissed, this, &GarminDevice::onNotificationDismissed, Qt::UniqueConnection);
        setConnectionState("authenticated");
        return com.data();
    }
    // if we are here, no Garmin device was detected or serice already created
    return nullptr;
}

void GarminDevice::initialise()
{
    qDebug() << Q_FUNC_INFO;
    // A watch can advertise more than one GFDI generation. Use the newest one available.
    // The last case is unconditional: if BlueZ reports no UUIDs, the V0 link is still the
    // safest guess.
    const QStringList advertised = deviceProperty("UUIDs").toStringList();
    if (advertised.contains(UUID_SERVICE_GARMIN_ML_GFDI)) {
        mPreferredService = UUID_SERVICE_GARMIN_ML_GFDI;
    } else if (advertised.contains(UUID_SERVICE_GARMIN_GFDI_V1)) {
        mPreferredService = UUID_SERVICE_GARMIN_GFDI_V1;
    } else {
        mPreferredService = UUID_SERVICE_GARMIN_GFDI_V0;
    }
    parseServices();
}

void GarminDevice::sendWeather(CurrentWeather* weather)
{
    mWeather = weather;
    if (mWeatherRequested) {
        // The watch asked before the first weather reply had arrived.
        mWeatherRequested = false;
        sendWeatherToWatch();
    }
}

void GarminDevice::onWeatherRequestReceived()
{
    if (!mWeather) {
        mWeatherRequested = true;
        if (!mWeatherRefreshRequested) {
            // The next scheduled fetch can be an hour away, so ask for one now. Once per
            // connection: the watch asks again every few seconds while it has nothing.
            mWeatherRefreshRequested = true;
            emit weatherRequested();
        }
        qDebug() << Q_FUNC_INFO << "Garmin: No weather data yet, answering when the next update arrives";
        return;
    }
    sendWeatherToWatch();
}

void GarminDevice::sendWeatherToWatch()
{
    if (!mCommunicator || !mWeather) {
        return;
    }
    const FitWeatherFrames frames = GarminWeatherMessage::encodeWeather(mWeather);
    mCommunicator->sendWeatherFrames(frames.fitDefinition, frames.fitData);
}

void GarminDevice::refreshInformation()
{
    // The UI asks for this when it starts. The values are sent only when they change, so send the latest ones.
    CommunicatorV2 *com = mCommunicator.data();
    if (!com)
        return;
    emit informationChanged(Amazfish::Info::INFO_BATTERY, QString::number(com->batteryLevel()));
    emit informationChanged(Amazfish::Info::INFO_STEPS, QString::number(com->steps()));
    emit informationChanged(Amazfish::Info::INFO_HEARTRATE, QString::number(com->heartRate()));
    if (com->handshakeComplete())
        com->getBatteryLevel();
}

void GarminDevice::requestManualHeartrate() const
{
    // Without the "Realtime HRM measurement" setting the watch sends no heart rate. For a manual measurement,
    // open the realtime heart rate for 30 seconds.
    CommunicatorV2 *com = mCommunicator.data();
    if (!com || !com->handshakeComplete() || !(supportedFeatures() & Amazfish::Feature::FEATURE_HRM)
        || AmazfishConfig::instance()->deviceRealtimeHRMMeasurement())
        return;
    qInfo() << Q_FUNC_INFO << "Garmin: realtime heart rate for 30 s";
    com->registerService(Service::RealtimeHr, true);
    QTimer::singleShot(30000, com, [com]() {
        if (!AmazfishConfig::instance()->deviceRealtimeHRMMeasurement())
            com->closeService(Service::RealtimeHr);
    });
}

QString GarminDevice::information(Amazfish::Info i) const
{

    if (!mCommunicator.data()) {
        qDebug() << Q_FUNC_INFO << "No communicator found!";
        return QString();
    }

    struct deviceInfo info=mCommunicator.data()->deviceInfo();
    switch(i) {
    case Amazfish::Info::INFO_SWVER:
        return info.softwareRevision;
        break;
    case Amazfish::Info::INFO_SERIAL:
        return info.serialNumber;
        break;
    case Amazfish::Info::INFO_BATTERY:
        return QString::number(mCommunicator.data()->batteryLevel());
        break;
    case Amazfish::Info::INFO_MODEL:
        return info.deviceModel;
        break;
    case Amazfish::Info::INFO_MANUFACTURER:
        return info.deviceManufacturer;
    case Amazfish::Info::INFO_STEPS:
        qDebug() << Q_FUNC_INFO << "Steps: " << mCommunicator.data()->steps();
        return QString::number(mCommunicator.data()->steps());
        break;
    case Amazfish::Info::INFO_HEARTRATE:
        qDebug() << Q_FUNC_INFO << "Heart rate: " << mCommunicator.data()->heartRate();
        return QString::number(mCommunicator.data()->heartRate());
        break;
    default:
        return QString("");
    }
    return QString();
}

void GarminDevice::authenticated(bool ready)
{
    qDebug() << Q_FUNC_INFO << ready;

    if (ready) {
        setConnectionState("authenticated");
    } else {
        setConnectionState("authfailed");
    }
}

void GarminDevice::applyDeviceSetting(Amazfish::Settings s)
{
    qDebug() << Q_FUNC_INFO << s;
    // Realtime heart rate: the watch sends it every second while the service is open.
    if (s == Amazfish::Settings::SETTING_DEVICE_REALTIME_HRM_MEASUREMENT && mCommunicator
            && (supportedFeatures() & Amazfish::Feature::FEATURE_HRM)) {
        if (AmazfishConfig::instance()->deviceRealtimeHRMMeasurement())
            mCommunicator->registerService(Service::RealtimeHr, true);
        else
            mCommunicator->closeService(Service::RealtimeHr);
    }
    if (s == Amazfish::Settings::SETTING_QUICK_REPLIES && mCommunicator)
        mCommunicator->sendQuickRepliesChanged();
}
