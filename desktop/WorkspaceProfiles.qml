pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: panel
    objectName: "workspace-profiles"
    implicitWidth: 430
    implicitHeight: 470
    radius: Math.min(14, Theme.radius)
    color: Theme.glass
    border.color: Theme.rim
    clip: true
    GlassPane {}
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }
    readonly property var store: desk.workspaceProfiles
    property string removing: ""
    readonly property bool contextOpen: !!removing
    Shortcut {
        enabled: panel.contextOpen
        sequence: "Escape"
        onActivated: panel.removing = ""
    }
    function save() {
        if (!nameField.text.trim() || store.busy) return;
        removing = "";
        store.save(nameField.text);
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 10
        RowLayout {
            Layout.fillWidth: true
            Icon { name: "grid"; size: 20; color: Theme.tint }
            QuickLabel {
                text: "Workspace profiles"
                Layout.fillWidth: true
                font.pixelSize: Theme.px(18)
                font.weight: Font.DemiBold
            }
            QuickButton {
                text: "Close"
                glyph: "x"
                onClicked: desk.toggle("workspaces")
            }
        }
        QuickLabel {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            font.pixelSize: Theme.px(13)
            color: Theme.muted
            text: "Save app positions and sizes across desktops and displays. Restore reopens available apps. Documents and browser tabs are not saved."
        }
        RowLayout {
            Layout.fillWidth: true
            TextField {
                id: nameField
                objectName: "workspace-profile-name"
                Layout.fillWidth: true
                Layout.minimumWidth: 55
                Layout.preferredHeight: 36
                enabled: !panel.store.busy
                maximumLength: 48
                placeholderText: "Profile name"
                Accessible.name: placeholderText
                font.family: Theme.fontFamily
                font.pixelSize: Theme.px(14)
                color: Theme.text
                leftPadding: 10
                selectionColor: Theme.selection
                placeholderTextColor: Theme.muted
                background: Rectangle {
                    radius: 6
                    color: "#18000000"
                    border.color: nameField.activeFocus ? Theme.tint : Theme.line
                }
                onAccepted: panel.save()
                Component.onCompleted: forceActiveFocus()
            }
            QuickButton {
                objectName: "workspace-profile-save"
                text: "Save"
                primary: true
                enabled: !!nameField.text.trim() && !panel.store.busy
                onClicked: panel.save()
            }
        }
        QuickLabel {
            Layout.fillWidth: true
            visible: !!text
            text: panel.store.message
            font.pixelSize: Theme.px(13)
            wrapMode: Text.Wrap
            color: Theme.tint
        }
        ListView {
            id: saved
            Layout.fillHeight: true
            Layout.fillWidth: true
            model: panel.store.entries
            clip: true
            spacing: 6
            ScrollBar.vertical: ScrollBar {}
            QuickLabel {
                anchors.centerIn: parent
                visible: !saved.count
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                color: Theme.muted
                text: "No saved profiles"
            }
            delegate: Rectangle {
                id: entry
                required property var modelData
                required property int index
                width: saved.width - 8
                height: 68
                radius: 8
                color: "#0cffffff"
                border.color: Theme.line
                readonly property bool confirming: panel.removing === modelData.name
                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 9
                    spacing: 5
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3
                        QuickLabel {
                            Layout.fillWidth: true
                            text: entry.modelData.name
                            font.weight: Font.DemiBold
                        }
                        QuickLabel {
                            Layout.fillWidth: true
                            font.pixelSize: Theme.px(12)
                            color: Theme.muted
                            text: entry.confirming ? "Delete this profile?" :
                                entry.modelData.windows + (entry.modelData.windows === 1 ? " window" : " windows")
                                + " · " + entry.modelData.desktops + (entry.modelData.desktops === 1 ? " desktop" : " desktops")
                                + " · " + entry.modelData.displays + (entry.modelData.displays === 1 ? " display" : " displays")
                        }
                    }
                    QuickButton {
                        objectName: "workspace-restore-" + entry.index
                        text: entry.confirming ? "Delete" : "Restore"
                        enabled: !panel.store.busy
                        framed: true
                        onClicked: {
                            const remove = entry.confirming;
                            panel.removing = "";
                            if (remove) panel.store.remove(entry.modelData.name);
                            else panel.store.restore(entry.modelData.name);
                        }
                    }
                    QuickButton {
                        text: entry.confirming ? "Cancel" : "Delete profile"
                        glyph: entry.confirming ? "x" : "trash"
                        enabled: !panel.store.busy
                        onClicked: panel.removing = entry.confirming ? "" : entry.modelData.name
                    }
                }
            }
        }
    }
}
