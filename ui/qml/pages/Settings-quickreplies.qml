import QtQuick 2.0
import uk.co.piggz.amazfish 1.0
import "../components"
import "../components/platform"

// The replies the watch offers for a message the phone app can answer (for example Threesea or
// YAST): one per line. Empty: the built-in replies, in the phone's language.
DialogPL {
    id: page

    title: qsTr("Quick replies")
    acceptText: qsTr("Save Settings")

    Column {
        width: parent.width
        spacing: styler.themePaddingMedium

        LabelPL {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: styler.themeHorizontalPageMargin
            anchors.rightMargin: styler.themeHorizontalPageMargin
            wrapMode: Text.WordWrap
            color: styler.themeSecondaryHighlightColor
            text: qsTr("The watch offers these replies for a message that the phone app can answer. One reply per line. Leave empty to use the built-in replies (OK, Yes, No, ...).")
        }

        TextAreaPL {
            id: repliesArea
            label: qsTr("One reply per line")
            placeholderText: qsTr("Replies")
            text: AmazfishConfig.quickReplies
        }
    }

    onAccepted: {
        // One reply per line, without empty lines and extra spaces.
        var lines = repliesArea.text.split("\n");
        var replies = [];
        for (var i = 0; i < lines.length; i++) {
            var reply = lines[i].trim();
            if (reply.length > 0)
                replies.push(reply);
        }
        AmazfishConfig.quickReplies = replies.join("\n");
        // The watch then asks for the list again.
        DaemonInterfaceInstance.applyDeviceSetting(Amazfish.SETTING_QUICK_REPLIES);
    }
}
