pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: panel
    objectName: "tray-panel"
    readonly property var items: trayModel.items
    readonly property bool menuMode: !!trayMenu.title || trayMenu.busy || trayMenu.entries.length > 0
    readonly property bool contextOpen: menuMode
    property bool returning: false
    readonly property int columns: Math.max(1, Math.min(5, items.length))
    implicitWidth: menuMode ? 288 : Math.max(212, 26 + columns * 48)
    implicitHeight: menuMode ? 59 + Math.max(48, Math.min(420, list.contentHeight)) : !items.length ? 100 : 62 + Math.min(6, Math.ceil(items.length / columns)) * 46
    color: Theme.glass
    GlassPane {}
    radius: Math.min(14, Theme.radius)
    border.color: Theme.rim
    clip: true
    function dismiss() {
        if (desk.popup === "tray")
            desk.toggle("tray");
    }
    function back() {
        if (trayMenu.canGoBack)
            trayMenu.back();
        else {
            returning = true;
            trayMenu.close();
            returning = false;
        }
    }
    Connections {
        target: trayMenu
        function onDismissed() {
            if (!panel.returning)
                panel.dismiss();
        }
    }
    Shortcut {
        enabled: panel.menuMode
        sequences: ["Escape", "Backspace", "Left"]
        onActivated: panel.back()
    }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
    }
    component LabelText: Text {
        color: Theme.text
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        verticalAlignment: Text.AlignVCenter
        textFormat: Text.PlainText
        elide: Text.ElideRight
    }
    Rectangle {
        x: 10
        y: 8
        width: 31
        height: 31
        radius: 6
        color: panel.menuMode && backMouse.containsMouse ? Theme.hover : "transparent"
        Icon {
            anchors.centerIn: parent
            name: panel.menuMode ? "arrow-left" : "grid"
            color: Theme.tint
            size: 16
        }
        MouseArea {
            id: backMouse
            enabled: panel.menuMode
            anchors.fill: parent
            hoverEnabled: true
            onClicked: panel.back()
        }
    }
    LabelText {
        x: 47
        width: parent.width - 57
        height: 47
        text: panel.menuMode ? trayMenu.title || "Application" : "Background apps"
        font.weight: Font.DemiBold
    }
    Rectangle {
        x: 12
        y: 46
        width: parent.width - 24
        height: 1
        color: Theme.line
    }
    LabelText {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 51
        height: 39
        font.pixelSize: Theme.px(13)
        color: Theme.muted
        text: panel.menuMode ? "Loading menu…" : "No background icons"
        visible: panel.menuMode ? !list.count : !panel.items.length
    }
    GridView {
        id: grid
        visible: !panel.menuMode && count > 0
        x: Math.round((parent.width - width) / 2)
        y: 54
        height: parent.height - 62
        width: Math.min(parent.width - 16, panel.columns * 48)
        cellWidth: 48
        cellHeight: 46
        model: panel.items
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        focus: visible
        ScrollBar.vertical: ScrollBar {
            policy: ScrollBar.AsNeeded
        }
        delegate: AbstractButton {
            id: item
            required property var modelData
            required property int index
            width: 46
            height: 44
            hoverEnabled: true
            objectName: "tray-item-" + index
            Accessible.name: modelData.title
            function activate(button) {
                const point = mapToGlobal(width / 2, height / 2);
                if (button === Qt.RightButton || (button !== Qt.MiddleButton && modelData.menuOnly)) {
                    trayMenu.open(modelData, point.x, point.y);
                    return;
                }
                if (button === Qt.MiddleButton)
                    trayModel.secondaryActivate(modelData.id, point.x, point.y);
                else
                    trayModel.activate(modelData.id, point.x, point.y);
                panel.dismiss();
            }
            onClicked: activate(Qt.LeftButton)
            Keys.onReturnPressed: activate(Qt.LeftButton)
            Keys.onMenuPressed: activate(Qt.RightButton)
            background: Rectangle {
                radius: 8
                color: item.hovered || item.down || rightMouse.containsMouse ? Theme.hover : "transparent"
                border.color: item.visualFocus ? Theme.tint : "transparent"
            }
            Image {
                id: art
                anchors.centerIn: parent
                width: 25
                height: 25
                source: item.modelData.icon
                fillMode: Image.PreserveAspectFit
                sourceSize: Qt.size(56, 56)
            }
            Rectangle {
                visible: art.status !== Image.Ready
                anchors.centerIn: parent
                radius: 7
                width: 26
                height: 26
                color: Theme.selection
                LabelText {
                    text: item.modelData.title.slice(0, 1).toUpperCase()
                    anchors.centerIn: parent
                    font.weight: Font.DemiBold
                }
            }
            Rectangle {
                visible: item.modelData.status === "NeedsAttention"
                width: 9
                height: 9
                radius: 5
                x: 30
                y: 6
                color: Theme.tint
                border.color: Theme.base
            }
            MouseArea {
                id: rightMouse
                anchors.fill: parent
                acceptedButtons: Qt.RightButton | Qt.MiddleButton
                hoverEnabled: true
                onClicked: event => item.activate(event.button)
                onWheel: wheel => trayModel.scroll(item.modelData.id, wheel.angleDelta.y || wheel.angleDelta.x, wheel.angleDelta.y ? "vertical" : "horizontal")
            }
            ToolTip.delay: 450
            ToolTip.visible: grid.visible && (hovered || rightMouse.containsMouse)
            ToolTip.text: modelData.title.replace(/&/g, "&amp;").replace(/</g, "&lt;")
        }
    }
    ListView {
        id: list
        visible: panel.menuMode
        focus: visible
        x: 6
        y: 52
        width: parent.width - 12
        height: parent.height - 59
        model: trayMenu.entries
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        delegate: AbstractButton {
            id: row
            required property var modelData
            required property int index
            width: list.width
            height: modelData.separator ? 9 : 35
            hoverEnabled: true
            enabled: !modelData.separator && modelData.enabled && !trayMenu.busy
            focusPolicy: enabled ? Qt.StrongFocus : Qt.NoFocus
            Accessible.name: modelData.text || ""
            onClicked: trayMenu.trigger(modelData.id)
            Keys.onReturnPressed: trayMenu.trigger(modelData.id)
            Keys.onRightPressed: if (modelData.submenu)
                trayMenu.trigger(modelData.id)
            background: Rectangle {
                color: row.hovered || row.visualFocus ? Theme.hover : "transparent"
                radius: 5
            }
            Rectangle {
                visible: row.modelData.separator
                anchors.centerIn: parent
                height: 1
                width: parent.width - 16
                color: Theme.line
            }
            contentItem: RowLayout {
                spacing: 7
                visible: !row.modelData.separator
                opacity: row.enabled ? 1 : .45
                Item {
                    Layout.preferredWidth: 24
                    Layout.preferredHeight: 22
                    Icon {
                        anchors.centerIn: parent
                        name: row.modelData.checked ? "check" : /quit|exit|close/i.test(row.modelData.text) ? "x" : /setting|preference/i.test(row.modelData.text) ? "settings" : ""
                        color: row.modelData.checked ? Theme.tint : Theme.text
                        size: 15
                    }
                }
                LabelText {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: row.modelData.text || ""
                }
                Icon {
                    visible: !!row.modelData.submenu
                    name: "chevron-right"
                    size: 15
                    Layout.rightMargin: 8
                }
            }
        }
    }
}
