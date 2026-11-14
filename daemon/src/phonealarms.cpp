#include "phonealarms.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDebug>
#include <QList>
#include <QMap>
#include <QString>

namespace {
const char* TIMED_SERVICE = "com.nokia.time";
const char* TIMED_PATH = "/com/nokia/time";
const char* TIMED_INTERFACE = "com.nokia.time";
const char* VOLAND_SERVICE = "com.nokia.voland";
const char* VOLAND_PATH = "/com/nokia/voland";
const char* VOLAND_INTERFACE = "com.nokia.voland";
}

PhoneAlarms::PhoneAlarms(QObject* parent)
    : QObject(parent)
{
    m_checkTimer.setInterval(3000);
    connect(&m_checkTimer, &QTimer::timeout, this, &PhoneAlarms::checkRinging);
}

void PhoneAlarms::opened(quint32 cookie)
{
    m_ringing.insert(cookie);
    if (!m_checkTimer.isActive())
        m_checkTimer.start();
}

void PhoneAlarms::closed(quint32 cookie)
{
    if (m_ringing.contains(cookie))
        stop(cookie);
}

void PhoneAlarms::respond(quint32 cookie, bool snooze)
{
    qInfo() << Q_FUNC_INFO << "Phone alarm" << cookie << (snooze ? "snoozed" : "dismissed") << "on the watch";

    // The answers of the alarm dialog: -1 snoozes, -2 dismisses.
    QDBusMessage response = QDBusMessage::createMethodCall(TIMED_SERVICE, TIMED_PATH, TIMED_INTERFACE, "dialog_response");
    response << cookie << (snooze ? -1 : -2);
    QDBusPendingCallWatcher* watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(response), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [cookie](QDBusPendingCallWatcher* call) {
        call->deleteLater();
        // timed does not close the dialog after an answer from elsewhere. Closed without an answer, it would come back.
        QDBusMessage close = QDBusMessage::createMethodCall(VOLAND_SERVICE, VOLAND_PATH, VOLAND_INTERFACE, "close");
        close << cookie;
        QDBusConnection::sessionBus().asyncCall(close);
    });

    if (m_ringing.contains(cookie))
        stop(cookie);
}

void PhoneAlarms::checkRinging()
{
    const QList<quint32> cookies = m_ringing.values();
    for (quint32 cookie : cookies) {
        QDBusMessage query = QDBusMessage::createMethodCall(TIMED_SERVICE, TIMED_PATH, TIMED_INTERFACE, "get_attributes_by_cookie");
        query << cookie;
        QDBusPendingCallWatcher* watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(query), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, cookie](QDBusPendingCallWatcher* call) {
            call->deleteLater();
            const QDBusMessage reply = call->reply();
            if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
                return; // ask again next time
            QMap<QString, QString> attributes;
            reply.arguments().at(0).value<QDBusArgument>() >> attributes;
            // DLG_WAIT, DLG_REQU, DLG_USER and DLG_CNTR: the dialog shows the alarm. DLG_RESP and later: answered.
            // A removed alarm has no attributes.
            const QString state = attributes.value(QStringLiteral("STATE"));
            if ((!state.startsWith(QLatin1String("DLG_")) || state == QLatin1String("DLG_RESP")) && m_ringing.contains(cookie))
                stop(cookie);
        });
    }
}

void PhoneAlarms::stop(quint32 cookie)
{
    m_ringing.remove(cookie);
    if (m_ringing.isEmpty())
        m_checkTimer.stop();
    emit stopped(cookie);
}
