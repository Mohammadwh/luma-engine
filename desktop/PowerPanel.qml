pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

Rectangle {
    id: panel
    objectName: "power-dialog"
    implicitWidth: 350
    implicitHeight: confirming
        ? Math.max(172, message.y + Math.ceil(message.implicitHeight) + 24 + confirmation.height + inset)
        : 57 + choices.implicitHeight + inset
    radius: 15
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

    readonly property int inset: width < 360 ? 16 : 20
    readonly property bool busy: desk.powerBusy
    property string choice: ""
    property bool attempted: false
    readonly property string failure: attempted && !busy ? desk.powerError : ""
    readonly property bool confirming: choice !== ""
    readonly property bool reloading: choice === "reload-compositor"
    readonly property bool restartingShell: choice === "restart-shell"
    readonly property string actionText: reloading || restartingShell || choice === "reboot" ? "Restart"
        : choice === "logout" ? "Log out" : choice === "suspend" ? "Sleep" : choice === "hibernate" ? "Hibernate" : "Shut down"
    readonly property bool sleeping: choice === "suspend" || choice === "hibernate"
    readonly property string prompt: reloading ? "Restart compositor?" : restartingShell ? "Restart shell?"
        : choice === "logout" ? "Log out of Luma?" : choice === "reboot" ? "Restart this computer?"
        : choice === "hibernate" ? "Hibernate this computer?" : choice === "suspend" ? "Put this computer to sleep?" : "Shut down this computer?"
    readonly property string warning: reloading
        ? "Close all apps on every desktop first. You stay signed in, but background clients will disconnect. Temporary notifications and clipboard history will be cleared."
        : restartingShell ? "Apps stay open. Temporary notifications and clipboard history will be cleared."
        : sleeping ? "Your session will lock first. Open applications stay available."
        : "Your applications will close. Unsaved changes may be lost."

    Component.onCompleted: {
        if (["logout", "reboot", "poweroff", "suspend", "hibernate", "restart-shell"].includes(desk.powerChoice)
                || (desk.powerChoice === "reload-compositor" && desk.canReloadCompositor === true))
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
        const item = previous === "reload-compositor" ? reloadCompositor : previous === "restart-shell" ? restartShell
            : previous === "logout" ? logout : previous === "reboot" ? reboot : previous === "suspend" ? sleep : previous === "hibernate" ? hibernate : poweroff;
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
            color: Theme.inkFor(button.surface)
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
        objectName: "power-title"
        x: panel.inset
        y: 13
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
        y: 14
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
        id: message
        objectName: "power-message"
        visible: panel.confirming
        x: panel.inset
        y: title.y + title.height + 4
        width: parent.width - x * 2
        height: implicitHeight
        color: panel.failure ? (Theme.light ? "#a22037" : "#ffacbb") : Theme.muted
        font.pixelSize: panel.width < 360 ? 13 : 14
        verticalAlignment: Text.AlignTop
        wrapMode: Text.Wrap
        elide: Text.ElideRight
        text: panel.busy ? "Waiting for the system…" : !panel.confirming ? "" : panel.failure || panel.warning
    }

    component ChoiceButton: ControlButton {
        id: item
        required property string commandId
        required property string symbol
        objectName: "power-" + commandId
        width: choices.width
        height: 42
        background: Rectangle {
            radius: 8
            color: item.down ? Qt.alpha(Theme.text,.16) : item.hovered || item.activeFocus ? Qt.alpha(Theme.text,.09) : "transparent"
            border.color: item.visualFocus ? Theme.rim : "transparent"
            Rectangle {
                visible: item.visualFocus
                width: 3; height: 18; radius: 1.5; color: Theme.tint
                anchors.verticalCenter: parent.verticalCenter
                anchors.left: parent.left; anchors.leftMargin: 3
            }
        }
        contentItem: Item {
            Icon {
                x: 13; anchors.verticalCenter: parent.verticalCenter
                name: item.symbol; size: 19; color: Theme.text
            }
            LabelText {
                x: 48; height: parent.height; width: parent.width - x - 6
                text: item.text; font.weight: Font.Normal
            }
        }
        onClicked: {
            if (commandId === "lock") desk.lockSession()
            else panel.choose(commandId)
        }
    }
    Column {
        id: choices
        visible: !panel.confirming
        x: panel.inset
        width: parent.width - 2 * x
        y: 57
        spacing: 2
        ChoiceButton { id: sleep; visible: desk.canSuspend === true; text: "Sleep"; commandId: "suspend"; symbol: "moon" }
        ChoiceButton { id: hibernate; visible: desk.canHibernate === true; text: "Hibernate"; commandId: "hibernate"; symbol: "hard-drive" }
        ChoiceButton { id: poweroff; text: "Shut down"; commandId: "poweroff"; symbol: "power" }
        ChoiceButton { id: reboot; text: "Restart"; commandId: "reboot"; symbol: "restart" }
        ChoiceButton { id: restartShell; text: "Restart shell"; commandId: "restart-shell"; symbol: "refresh-cw" }
        ChoiceButton { id: reloadCompositor; visible: desk.canReloadCompositor === true; text: "Restart compositor"; commandId: "reload-compositor"; symbol: "monitor" }
        ChoiceButton { id: lock; text: "Lock"; commandId: "lock"; symbol: "lock" }
        ChoiceButton { id: logout; text: "Log out"; commandId: "logout"; symbol: "logout"; focus: true }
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
