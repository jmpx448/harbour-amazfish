import QtQuick 2.0
import uk.co.piggz.amazfish 1.0
import "../components"
import "../components/platform"

DialogListPL {
    id: page

    title: qsTr("Notifications settings")
    acceptText: qsTr("Save Settings")
    onAccepted: {
        saveSettings();
    }

    model: ListModel {
        id: settingsListModel
    }
    delegate: ListItemPL {
        id: listItem
        width: parent.width
        contentHeight: textSwitch.height

        TextSwitchPL {
            id: textSwitch
            // A name of one's own on the watch, in brackets after the app.
            text: name + (watchNameSet ? " (" + (watchName.length > 0 ? watchName : qsTr("no name")) + ")" : "")
            checked: value
            anchors.verticalCenter: parent.verticalCenter
            onCheckedChanged: {
                settingsListModel.setProperty(index, "value", checked)
            }
            // The switch takes the press, so it opens the item's menu itself.
            onPressAndHold: listItem.showMenu()
        }
        menu: ContextMenuPL {
            id: contextMenu

            ContextMenuItemPL {
                text: qsTr("Change display name")
                onClicked: page.changeName(index)
            }

            ContextMenuItemPL {
                iconName: styler.iconDelete
                text: qsTr("Remove")
                onClicked: {
                    settingsListModel.remove(index)
                }
            }

        }

    }

    Component {
        id: nameDialog

        DialogPL {
            id: dialog
            property string appName
            property string watchName
            property bool watchNameSet

            title: appName

            Column {
                width: parent.width

                TextSwitchPL {
                    id: showName
                    text: qsTr("Name on the watch")
                    checked: !dialog.watchNameSet || dialog.watchName.length > 0
                }

                TextFieldPL {
                    id: nameField
                    width: parent.width
                    visible: showName.checked
                    label: qsTr("Display name")
                    placeholderText: qsTr("The app's own name")
                    text: dialog.watchName
                }
            }

            onAccepted: {
                if (!showName.checked) {
                    dialog.watchName = "";
                    dialog.watchNameSet = true;
                } else {
                    dialog.watchName = nameField.text;
                    dialog.watchNameSet = nameField.text.length > 0;
                }
            }
        }
    }

    function changeName(row) {
        var item = settingsListModel.get(row);
        var dialog = app.pages.push(nameDialog, {
                                        appName: item.name,
                                        watchName: item.watchName,
                                        watchNameSet: item.watchNameSet
                                    });
        dialog.accepted.connect(function() {
            settingsListModel.setProperty(row, "watchName", dialog.watchName);
            settingsListModel.setProperty(row, "watchNameSet", dialog.watchNameSet);
        });
    }

    Component.onCompleted: {
        var settings = AmazfishConfig.notificationSettings;
        var names = AmazfishConfig.notificationNames;
        var keys = Object.keys(settings);

        settingsListModel.clear();

        for (var i = 0; i < keys.length; i++) {
            var key = keys[i];
            var nameSet = names.hasOwnProperty(key);
            settingsListModel.append({"name": key, "value": settings[key],
                                      "watchName": nameSet ? names[key] : "",
                                      "watchNameSet": nameSet});
        }
    }

    function saveSettings() {
            var newSettings = {};
            var newNames = {};

            for (var i = 0; i < settingsListModel.count; i++) {
                var item = settingsListModel.get(i);
                newSettings[item.name] = item.value;
                // Only names of one's own; the others are the app's own name.
                if (item.watchNameSet) {
                    newNames[item.name] = item.watchName;
                }
            }
            AmazfishConfig.notificationSettings = newSettings;
            AmazfishConfig.notificationNames = newNames;
        }
}
