#ifndef GARMINQUICKREPLIES_H
#define GARMINQUICKREPLIES_H

#include <QByteArray>
#include <QStringList>

// The watch's list of quick replies (Smart.sms_notification_service, gdi_sms_notification.proto,
// as in Gadgetbridge). The watch asks for the list (SmsCannedListRequest) and shows it under the
// Reply button of a notification; the reply chosen comes back as a notification action.
namespace GarminQuickReplies {

// The replies from the settings (one per line), or the built-in ones.
QStringList replies();

// An answer to the Smart message that holds a SmsCannedListRequest; empty if the message is not one.
QByteArray answerRequest(const QByteArray &smsNotificationService);

// A Smart message telling the watch that the reply list changed: it then asks for it.
QByteArray listChanged();

}

#endif // GARMINQUICKREPLIES_H
