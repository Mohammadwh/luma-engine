pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: card
    required property var modelData
    property bool toast: false
    readonly property bool hiddenContent: toast && (Theme.options.toastPrivate ?? false)
    readonly property bool capture: !!modelData.capture
    readonly property bool sleeping: !!modelData.until
    property bool choosingDelay: false
    readonly property bool clickable: !sleeping && !choosingDelay &&
        (capture ? !!modelData.hasDefault && !hiddenContent
                 : !!(modelData.hasDefault || modelData.openAction || modelData.canFocus))
    readonly property int messageId: modelData.id
    color: hit.containsMouse && clickable ? Qt.tint(Theme.panel, Theme.hover) : Theme.glass
    radius: Math.min(13, Theme.radius)
    GlassPane {}
    border.color: modelData.urgency === 2 ? "#dd7985" : toast ? Theme.rim : Theme.line
    implicitHeight: body.implicitHeight + 24
    Accessible.role: Accessible.AlertMessage
    Accessible.name: hiddenContent ? modelData.app : modelData.app + " " + modelData.summary + " " + modelData.body
    activeFocusOnTab: clickable
    Keys.onReturnPressed: event => { if (clickable) invoke(); else event.accepted = false; }
    Keys.onEnterPressed: event => { if (clickable) invoke(); else event.accepted = false; }
    Keys.onEscapePressed: event => {
        if (choosingDelay) choosingDelay = false;
        else event.accepted = false;
    }
    Accessible.onPressAction: if (clickable) invoke()
    function invoke(key) {
        // Activation may remove this delegate synchronously.
        const shell = desk, service = notifications, id = messageId;
        const success = key === undefined && !capture ? service.activate(id) : service.invoke(id,key ?? "default");
        if (success && shell.popup === "notifications")
            shell.toggle("notifications");
    }
    HoverHandler {
        id: pointer
        onHoveredChanged: if (card.toast)
            notifications.setHovered(card.messageId, hovered)
    }
    Component.onDestruction: if (toast && pointer.hovered && typeof notifications !== "undefined")
        notifications.setHovered(messageId, false)
    MouseArea {
        id: hit
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        cursorShape: card.clickable ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: mouse => {
            if (mouse.button === Qt.MiddleButton)
                notifications.dismiss(card.messageId);
            else if (mouse.button === Qt.LeftButton && card.clickable)
                card.invoke();
        }
    }
    component Caption: Text {
        textFormat: Text.PlainText
        color: Theme.text
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(13)
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
        Layout.minimumWidth: 0
    }
    ColumnLayout {
        id: body
        x: 15
        y: 10
        width: parent.width - 30
        spacing: 5
        RowLayout {
            spacing: 9
            Item {
                Layout.preferredWidth: 23
                Layout.preferredHeight: 23
                Image {
                    id: art
                    anchors.fill: parent
                    fillMode: Image.PreserveAspectFit
                    source: card.modelData.icon || ""
                    sourceSize: Qt.size(52, 52)
                }
                Icon {
                    visible: art.status !== Image.Ready
                    anchors.centerIn: parent
                    name: card.capture ? "scissors" : "bell"
                    size: 18
                    color: Theme.tint
                }
            }
            Caption {
                Layout.fillWidth: true
                text: card.modelData.app
                color: Theme.muted
            }
            Caption {
                text: card.sleeping ? "Until " + Qt.formatDateTime(card.modelData.until, "ddd HH:mm") : card.modelData.time
                visible: !card.toast || (Theme.options.toastTime ?? true)
                color: card.sleeping ? Theme.tint : Theme.muted
                font.pixelSize: Theme.px(12)
            }
            QuickButton {
                objectName: "snooze-notification-" + card.messageId
                visible: !!card.modelData.canSnooze
                text: card.choosingDelay ? "Cancel" : card.sleeping ? "Change reminder" : "Snooze"
                glyph: "clock"
                iconSize: 16
                Layout.preferredWidth: 28
                Layout.preferredHeight: 27
                primary: card.choosingDelay
                onClicked: card.choosingDelay = !card.choosingDelay
            }
            AbstractButton {
                id: closeBtn
                objectName: "dismiss-notification-" + card.messageId
                implicitWidth: 28
                implicitHeight: 27
                Accessible.name: card.sleeping ? "Cancel reminder and dismiss" : "Dismiss"
                hoverEnabled: true
                onClicked: notifications.dismiss(card.messageId)
                background: Rectangle {
                    color: closeBtn.hovered || closeBtn.visualFocus ? Theme.hover : "transparent"
                    radius: 5
                }
                Icon {
                    anchors.centerIn: parent
                    name: "x"
                    size: 14
                }
            }
        }
        Rectangle {
            visible: card.capture && !card.hiddenContent && !!card.modelData.thumbnail
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(159, Math.max(80, Screen.height * .21))
            Layout.bottomMargin: 5
            radius: Math.min(8, Theme.radius)
            color: "#38000000"
            border.color: Theme.line
            Image {
                objectName: "capture-thumbnail"
                anchors.fill: parent
                anchors.margins: 5
                source: parent.visible ? card.modelData.thumbnail || "" : ""
                cache: false
                smooth: true
                fillMode: Image.PreserveAspectFit
            }
        }
        Caption {
            Layout.fillWidth: true
            text: card.hiddenContent ? "New notification" : card.modelData.summary
            visible: !!text
            font.pixelSize: Theme.px(15)
            font.weight: Font.DemiBold
            maximumLineCount: card.toast && !card.capture ? 1 : 2
            wrapMode: Text.Wrap
        }
        Caption {
            Layout.fillWidth: true
            text: card.hiddenContent ? "" : card.modelData.body
            visible: !!text
            wrapMode: Text.Wrap
            maximumLineCount: card.toast ? 3 : 10
            font.pixelSize: Theme.px(14)
            color: Qt.tint(Theme.muted, "#64ffffff")
        }
        RowLayout {
            visible: card.choosingDelay
            Layout.fillWidth: true
            Layout.topMargin: 5
            spacing: 5
            Repeater {
                model: card.choosingDelay ? [5, 15, 60, 240] : []
                QuickButton {
                    required property int modelData
                    objectName: "snooze-" + modelData + "-" + card.messageId
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.preferredWidth: 64
                    Layout.preferredHeight: 30
                    framed: true
                    text: modelData < 60 ? modelData + " min" : (modelData / 60) + " h"
                    Accessible.name: "Remind me in " + text
                    onClicked: notifications.snooze(card.messageId, modelData * 60000)
                }
            }
        }
        QuickButton {
            visible: card.sleeping && !card.choosingDelay
            objectName: "wake-notification-" + card.messageId
            text: "Show now"
            framed: true
            Layout.alignment: Qt.AlignRight
            Layout.preferredHeight: 30
            onClicked: notifications.wake(card.messageId)
        }
        RowLayout {
            visible: !card.sleeping && !card.choosingDelay && row.count > 0
            Layout.topMargin: visible ? 6 : 0
            Layout.fillWidth: true
            spacing: 6
            Repeater {
                id: row
                model: card.hiddenContent || (card.toast && Theme.options.toastActions === false) ? [] : card.modelData.actions
                AbstractButton {
                    id: button
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.preferredWidth: 90
                    Layout.preferredHeight: 32
                    hoverEnabled: true
                    Accessible.name: modelData.label
                    onClicked: card.invoke(modelData.key)
                    background: Rectangle {
                        color: button.hovered ? Theme.hover : "#0fffffff"
                        border.color: button.visualFocus ? Theme.tint : Theme.line
                        radius: 6
                    }
                    contentItem: Caption {
                        horizontalAlignment: Text.AlignHCenter
                        text: button.modelData.label
                        leftPadding: 6
                        rightPadding: 6
                    }
                }
            }
        }
    }
}
