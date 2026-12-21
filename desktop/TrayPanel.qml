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
    property bool editingPins: false
    property string dragging: ""
    property bool overBar: false
    readonly property var menuItem: menuMode ? items.find(entry => entry.id === trayMenu.itemId) : null
    function pin(id, value) {
        if (!trayModel.setPinned(id, value))
            errorTime.restart();
    }
    function towardBar(point) {
        const p = mapFromItem(null, point);
        return [p.y >= height, p.y <= 0, p.x <= 0, p.x >= width][Theme.barEdge];
    }
    Timer { id: errorTime; interval: 2300 }
    readonly property int columns: Math.max(1, Math.min(5, items.length))
    implicitWidth: menuMode ? 288 : Math.max(246, 26 + columns * 48)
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
        width: parent.width - 57 - (pinButton.visible ? pinButton.width + 6 : 0)
        height: 47
        text: errorTime.running ? "Could not save pin" :
              panel.menuMode ? trayMenu.title || "Application" :
              panel.dragging ? (panel.overBar ? "Release to pin" : "Drag to taskbar") :
              panel.editingPins ? "Select tray pins" : "Background apps"
        color: panel.overBar ? Theme.tint : Theme.text
        font.weight: Font.DemiBold
    }
    AbstractButton {
        id: pinButton
        objectName: "tray-edit-pins"
        visible: panel.menuMode ? !!panel.menuItem?.pinnable && !trayMenu.canGoBack : panel.items.length > 0
        width: Math.max(46, pinTitle.implicitWidth + 18)
        height: 29
        anchors.right: parent.right
        anchors.rightMargin: 10
        y: 9
        text: panel.menuMode ? (panel.menuItem?.pinned ? "Unpin" : "Pin") : panel.editingPins ? "Done" : "Pin"
        Accessible.name: panel.menuMode ? text + " " + trayMenu.title : panel.editingPins ? "Finish pinning" : "Pin apps to taskbar"
        hoverEnabled: true
        onClicked: {
            if (panel.menuMode && panel.menuItem)
                panel.pin(panel.menuItem.id, !panel.menuItem.pinned);
            else
                panel.editingPins = !panel.editingPins;
        }
        background: Rectangle {
            radius: 6
            color: pinButton.hovered || pinButton.down ? Theme.hover : "#12ffffff"
            border.color: pinButton.visualFocus ? Theme.tint : Theme.line
        }
        contentItem: LabelText {
            id: pinTitle
            text: pinButton.text
            horizontalAlignment: Text.AlignHCenter
            font.pixelSize: Theme.px(12)
            color: Theme.tint
        }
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
        // The overlay and the taskbar live on different Wayland surfaces.
        // Track the original grab to the edge without exporting a MIME drag.
        DragHandler {
            target: null
            enabled: panel.editingPins || grid.contentHeight <= grid.height
            acceptedButtons: Qt.LeftButton
            dragThreshold: 8
            grabPermissions: PointerHandler.CanTakeOverFromAnything | PointerHandler.ApprovesCancellation
            onGrabChanged: (transition, point) => {
                if (transition === PointerDevice.GrabExclusive) {
                    const pos = grid.contentItem.mapFromItem(null, point.scenePressPosition);
                    const row = panel.items[grid.indexAt(pos.x, pos.y)];
                    panel.dragging = row?.pinnable ? row.id : "";
                } else if (transition === PointerDevice.CancelGrabExclusive || transition === PointerDevice.UngrabExclusive) {
                    const id = panel.dragging;
                    panel.dragging = "";
                    panel.overBar = false;
                    if (id && transition === PointerDevice.UngrabExclusive && panel.towardBar(point.scenePosition))
                        Qt.callLater(() => panel.pin(id, true));
                }
            }
            onCentroidChanged: if (active && panel.dragging) panel.overBar = panel.towardBar(centroid.scenePosition)
        }
        delegate: AbstractButton {
            id: item
            required property var modelData
            required property int index
            width: 46
            height: 44
            hoverEnabled: true
            objectName: "tray-item-" + index
            Accessible.name: (panel.editingPins ? (modelData.pinned ? "Unpin " : "Pin ") : "") + modelData.title
            function activate(button) {
                if (button === Qt.LeftButton && panel.editingPins) {
                    panel.pin(modelData.id, !modelData.pinned);
                    return;
                }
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
                border.color: item.visualFocus || panel.dragging === item.modelData.id ||
                              (panel.editingPins && item.modelData.pinned) ? Theme.tint : "transparent"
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
            Rectangle {
                visible: item.modelData.pinned || panel.editingPins
                x: 30; y: 28
                width: 15; height: width; radius: 5
                color: item.modelData.pinned ? Theme.tint : Theme.panel
                border.color: Theme.line
                Icon {
                    visible: item.modelData.pinned
                    name: "check"; size: 12; stroke: 2.3
                    color: Theme.base
                    anchors.centerIn: parent
                }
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
            ToolTip.visible: grid.visible && !panel.dragging && (hovered || rightMouse.containsMouse)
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
