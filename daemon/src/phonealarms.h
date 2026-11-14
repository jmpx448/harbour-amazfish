#ifndef PHONEALARMS_H
#define PHONEALARMS_H

#include <QObject>
#include <QSet>
#include <QTimer>

// Alarms and reminders that ring on the phone: timed (com.nokia.time) shows them in the alarm dialog
// (com.nokia.voland). This class notices when an alarm is answered on the phone, and answers an alarm
// for the watch the same way the alarm dialog does.
class PhoneAlarms : public QObject {
    Q_OBJECT
public:
    explicit PhoneAlarms(QObject* parent = nullptr);

    void opened(quint32 cookie);
    void closed(quint32 cookie);
    void respond(quint32 cookie, bool snooze);

Q_SIGNALS:
    // The alarm no longer rings.
    void stopped(quint32 cookie);

private:
    void checkRinging();
    void stop(quint32 cookie);

    QSet<quint32> m_ringing;
    QTimer m_checkTimer;
};

#endif // PHONEALARMS_H
