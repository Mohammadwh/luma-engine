pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

Rectangle {
    id: panel
    implicitWidth: 430
    implicitHeight: 238
    radius: Theme.radius
    border.color: Theme.rim
    GlassPane {}
    gradient: Gradient {
        GradientStop {
            position: 0
            color: Theme.liquid ? Theme.glass : Qt.lighter(Theme.panel, 1.3)
        }
        GradientStop {
            position: 1
            color: Theme.liquid ? Theme.glass : Theme.base
        }
    }

    readonly property int inset: width < 360 ? 14 : 22
    readonly property bool busy: desk.powerBusy
    property string choice: ""
    property bool attempted: false
    readonly property string failure: attempted && !busy ? desk.powerError : ""
    readonly property bool confirming: choice !== ""
    readonly property string actionText: choice === "logout" ? "Log out" : choice === "reboot" ? "Restart" : "Shut down"
    readonly property string prompt: choice === "logout" ? "Log out of Luma?" : choice === "reboot" ? "Restart this computer?" : "Shut down this computer?"

    Component.onCompleted: {
        if (["logout", "reboot", "poweroff"].includes(desk.powerChoice))
            choose(desk.powerChoice);
    }

    function choose(action) {
        if (busy || confirming)
            return;
        choice = action;
        cancel.forceActiveFocus(Qt.TabFocusReason);
    }
    function back() {
        if (busy)
            return;
        if (!confirming) {
            desk.toggle("power");
            return;
        }
        const previous = choice;
        attempted = false;
        choice = "";
        const item = previous === "logout" ? logout : previous === "reboot" ? reboot : poweroff;
        item.forceActiveFocus(Qt.TabFocusReason);
    }

    // Consume clicks in the panel's gaps so only the backdrop dismisses it.
    MouseArea {
        anchors.fill: parent
    }
    Shortcut {
        sequence: "Escape"
        autoRepeat: false
        enabled: desk.popup === "power" && !panel.busy
        onActivated: panel.back()
    }

    component LabelText: Text {
        font.family: Theme.fontFamily
        textFormat: Text.PlainText
        color: Theme.text
        font.pixelSize: Theme.px(14)
        verticalAlignment: Text.AlignVCenter
    }
    component ControlButton: AbstractButton {
        id: button
        property color surface: Qt.lighter(Theme.panel, 1.46)
        property color accent: Theme.tint
        focusPolicy: Qt.StrongFocus
        Accessible.name: text
        hoverEnabled: true
        enabled: !panel.busy
        opacity: enabled ? 1 : 0.62
        padding: 0
        background: Rectangle {
            radius: 9
            color: button.down ? Qt.darker(button.surface, 1.2) : button.hovered ? Qt.lighter(button.surface, 1.28) : button.surface
            border.color: button.activeFocus ? button.accent : "#365e527b"
            border.width: button.activeFocus ? 2 : 1
        }
        contentItem: LabelText {
            text: button.text
            horizontalAlignment: Text.AlignHCenter
            font.weight: Font.Medium
        }
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                event.accepted = true;
                if (!event.isAutoRepeat)
                    button.clicked();
            }
        }
    }

    LabelText {
        id: title
        x: panel.inset
        y: 17
        width: closeButton.x - x - 5
        height: 34
        font.pixelSize: panel.width < 360 ? 17 : 20
        font.weight: Font.DemiBold
        elide: Text.ElideRight
        text: panel.confirming ? panel.prompt : "Power"
    }
    ControlButton {
        id: closeButton
        objectName: "power-close"
        text: "Close"
        width: 32
        height: 32
        x: panel.width - panel.inset - width
        y: 18
        surface: Qt.lighter(Theme.panel, 1.65)
        contentItem: Item {
            Icon {
                name: "x"
                size: 17
                anchors.centerIn: parent
            }
        }
        onClicked: desk.toggle("power")
    }
    LabelText {
        objectName: "power-message"
        x: panel.inset
        y: title.y + title.height + 4
        width: parent.width - x * 2
        height: (panel.confirming ? confirmation.y : choices.y) - y - 10
        color: panel.failure ? "#ffacbb" : Theme.muted
        font.pixelSize: panel.width < 360 ? 13 : 14
        verticalAlignment: Text.AlignTop
        wrapMode: Text.Wrap
        elide: Text.ElideRight
        text: panel.busy ? "Waiting for the system…" : !panel.confirming ? "Save your work before leaving this session." : panel.failure || "Your applications will close. Unsaved changes may be lost."
    }

    component ChoiceButton: ControlButton {
        id: item
        required property string commandId
        required property string symbol
        objectName: "power-" + commandId
        width: (choices.width - 2 * choices.spacing) / 3
        height: choices.height
        contentItem: Column {
            topPadding: Math.max(0, (item.height - 51) / 2)
            spacing: 10
            Icon {
                anchors.horizontalCenter: parent.horizontalCenter
                name: item.symbol
                color: item.accent
                size: 24
            }
            LabelText {
                anchors.horizontalCenter: parent.horizontalCenter
                text: item.text
                font.pixelSize: panel.width < 360 ? 13 : 14
                font.weight: Font.Medium
            }
        }
        onClicked: panel.choose(commandId)
    }
    Row {
        id: choices
        visible: !panel.confirming
        x: panel.inset
        width: parent.width - 2 * x
        height: Math.min(110, parent.height - 115)
        anchors.bottom: parent.bottom
        anchors.bottomMargin: panel.inset
        spacing: 9
        ChoiceButton {
            id: logout
            text: "Log out"
            commandId: "logout"
            symbol: "logout"
            focus: true
            KeyNavigation.right: reboot
            KeyNavigation.left: poweroff
        }
        ChoiceButton {
            id: reboot
            text: "Restart"
            commandId: "reboot"
            symbol: "restart"
            KeyNavigation.right: poweroff
        }
        ChoiceButton {
            id: poweroff
            text: "Shut down"
            commandId: "poweroff"
            symbol: "power"
            accent: "#ff98ae"
            KeyNavigation.right: logout
        }
    }
    Row {
        id: confirmation
        visible: panel.confirming
        x: panel.inset
        width: parent.width - 2 * x
        height: 44
        anchors.bottom: parent.bottom
        anchors.bottomMargin: panel.inset
        spacing: 10
        ControlButton {
            id: cancel
            objectName: "power-cancel"
            width: (parent.width - parent.spacing) / 2
            height: parent.height
            text: "Cancel"
            KeyNavigation.right: confirm
            onClicked: panel.back()
        }
        ControlButton {
            id: confirm
            objectName: "power-confirm"
            width: cancel.width
            height: parent.height
            text: panel.actionText
            surface: panel.choice === "poweroff" ? "#b83250" : Theme.accent
            KeyNavigation.left: cancel
            onClicked: {
                if (panel.confirming && !panel.busy) {
                    panel.attempted = true;
                    desk.powerAction(panel.choice);
                }
            }
        }
    }
}
