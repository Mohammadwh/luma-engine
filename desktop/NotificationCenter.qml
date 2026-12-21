pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: center
    objectName: "notification-center"
    radius: Math.min(16, Theme.radius)
    color: Theme.glass
    GlassPane {}
    border.color: Theme.rim
    clip: true
    readonly property bool contextOpen: false
    readonly property int laterCount: notifications.snoozed.length
    property bool showingLater: false
    onLaterCountChanged: if (!laterCount) showingLater = false
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
    }
    component Caption: Text {
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        color: Theme.text
        textFormat: Text.PlainText
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    component Action: AbstractButton {
        id: btn
        implicitHeight: 31
        implicitWidth: label.implicitWidth + 24
        hoverEnabled: true
        opacity: enabled ? 1 : .4
        Accessible.name: text
        background: Rectangle {
            color: btn.checked ? Theme.selection : btn.hovered ? Theme.hover : "#0effffff"
            border.color: btn.visualFocus ? Theme.tint : Theme.line
            radius: 6
        }
        contentItem: Caption {
            id: label
            horizontalAlignment: Text.AlignHCenter
            text: btn.text
            font.pixelSize: Theme.px(13)
        }
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: 12
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Icon {
                name: notifications.dnd ? "moon" : "bell"
                size: 20
                color: Theme.tint
            }
            Caption {
                Layout.fillWidth: true
                text: "Notifications"
                font.weight: Font.DemiBold
                font.pixelSize: Theme.px(17)
            }
            Action {
                objectName: "notifications-clear"
                text: "Clear all"
                visible: !center.showingLater
                enabled: history.count > 0
                onClicked: notifications.clear(false)
            }
        }
        RowLayout {
            visible: center.laterCount > 0
            Layout.fillWidth: true
            Action {
                objectName: "notifications-inbox"
                Layout.fillWidth: true
                checked: !center.showingLater
                text: "Inbox"
                onClicked: center.showingLater = false
            }
            Action {
                objectName: "notifications-snoozed"
                Layout.fillWidth: true
                checked: center.showingLater
                text: "Snoozed · " + center.laterCount
                onClicked: center.showingLater = true
            }
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: Theme.line
        }
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            ListView {
                id: history
                SmoothWheel { view: history }
                clip: true
                anchors.fill: parent
                model: center.showingLater ? notifications.snoozed : notifications.entries
                focus: count > 0
                spacing: 9
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {
                    policy: ScrollBar.AsNeeded
                }
                delegate: NotificationCard {
                    width: history.width - 6
                    height: implicitHeight
                }
            }
            Column {
                visible: history.count === 0
                width: parent.width
                anchors.centerIn: parent
                spacing: 13
                Icon {
                    anchors.horizontalCenter: parent.horizontalCenter
                    name: notifications.dnd ? "moon" : "bell"
                    size: 37
                    color: Theme.tint
                }
                Caption {
                    width: parent.width
                    text: notifications.available ? "No notifications" : "Another service may be handling notifications."
                    color: Theme.muted
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                }
            }
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: Theme.line
        }
        RowLayout {
            Icon {
                name: "moon"
                color: notifications.dnd ? Theme.tint : Theme.muted
            }
            Caption {
                text: "Do not disturb"
                Layout.fillWidth: true
            }
            Action {
                objectName: "notifications-quiet"
                checked: notifications.dnd
                text: notifications.dnd ? "On" : "Off"
                enabled: notifications.available
                onClicked: notifications.dnd = !notifications.dnd
            }
            Action {
                text: "Settings"
                onClicked: desk.openSettings("Notifications")
            }
        }
    }
}
