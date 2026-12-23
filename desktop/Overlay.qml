pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: overlay
    readonly property bool powerOpen: desk.popup === "power"
    readonly property bool start: desk.popup === "launcher"
    readonly property bool atTop: Theme.barEdge === 1
    readonly property bool atLeft: Theme.barEdge === 2
    readonly property bool vertical: Theme.verticalBar
    readonly property int thickness: Theme.options.barHeight ?? 48
    // A floating auto-hide layer takes no work area. Leave room when a menu
    // reveals it, without reserving the same space twice on a docked bar.
    readonly property int free: powerOpen || !Theme.options.barAutoHide ? 0 : Math.max(0, Math.min(thickness,
        thickness - (vertical ? Screen.width - width : Screen.height - height)))
    readonly property bool tasks: desk.popup === "tasks"
    readonly property bool tray: desk.popup === "tray"
    readonly property bool notificationsOpen: desk.popup === "notifications"
    readonly property bool quick: desk.popup === "quick"
    readonly property bool calendar: desk.popup === "calendar"
    readonly property bool workspaces: desk.popup === "workspaces"
    readonly property bool assist: ["emoji", "voice", "accessibility"].includes(desk.popup)
    readonly property bool clipboard: desk.popup === "clipboard" || assist
    readonly property bool contextMenu: desk.popup === "context"
    readonly property bool pointerMenu: contextMenu && (desk.contextTarget === "desktop" || desk.contextTarget === "window")
    Shortcut {
        enabled: !overlay.powerOpen && !overlay.start && !!desk.popup && !(panel.item && panel.item.contextOpen)
        sequence: "Escape"
        autoRepeat: false
        onActivated: {
            if (overlay.quick && panel.item && panel.item.back()) return;
            desk.toggle(desk.popup);
        }
    }
    Rectangle {
        objectName: "power-backdrop"
        anchors.fill: parent
        visible: overlay.powerOpen
        color: "#74060616"
    }
    MouseArea {
        anchors.fill: parent
        enabled: !overlay.powerOpen || !desk.powerBusy
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: desk.toggle(desk.popup)
    }
    Loader {
        id: panel
        function anchored(coord, span, limit) {
            // Place a desktop menu beside the pointer. Flip under pressure
            // instead of covering the point that opened the menu.
            const desired = coord + span + 8 <= limit ? coord : coord - span;
            return Math.round(Math.max(8, Math.min(limit - span - 8, desired)));
        }
        x: {
            if (overlay.pointerMenu)
                return anchored(desk.contextPoint.x - (overlay.atLeft ? overlay.thickness - overlay.free : 0), width, parent.width);
            if (overlay.vertical && !overlay.powerOpen && !overlay.clipboard)
                return overlay.atLeft ? overlay.free + 10 : parent.width - width - overlay.free - 10;
            if (overlay.contextMenu || overlay.tasks) {
                const center = overlay.tasks ? desk.taskCenter : desk.contextPoint.x;
                return Math.round(Math.max(8, Math.min(parent.width - width - 8, center - width / 2)));
            }
            if (overlay.tray)
                return Math.max(8, parent.width - width - 86);
            if (overlay.start && Theme.taskbarLeft)
                return 8;
            if (overlay.powerOpen || overlay.start || overlay.clipboard || overlay.workspaces)
                return Math.round((parent.width - width) / 2);
            return parent.width - width - 12;
        }
        y: {
            if (overlay.pointerMenu) {
                // Pointer coordinates are output-relative. The overlay instead
                // starts at the upper edge of the work area below a top bar.
                const offset = overlay.atTop ? overlay.thickness - overlay.free : 0;
                return anchored(desk.contextPoint.y - offset, height, parent.height);
            }
            if (overlay.vertical) {
                if (overlay.contextMenu || overlay.tasks) {
                    const center = overlay.tasks ? desk.taskCenter : desk.contextPoint.y;
                    return Math.round(Math.max(8, Math.min(parent.height - height - 8, center - height / 2)));
                }
                if (overlay.start) return Theme.taskbarLeft ? 12 : Math.round((parent.height - height) / 2);
                if (!overlay.powerOpen && !overlay.clipboard) return parent.height - height - 12;
            }
            if (overlay.powerOpen || overlay.clipboard && overlay.vertical)
                return Math.round((parent.height - height) / 2);
            return overlay.atTop ? 12 + overlay.free : parent.height - height - 12 - overlay.free;
        }
        width: Math.min(parent.width - 20 - (overlay.vertical ? overlay.free : 0), overlay.tray || overlay.quick ? (item ? item.implicitWidth : 254) : overlay.start ? (item ? item.implicitWidth : 618) : overlay.tasks ? 335 : overlay.calendar ? 346
                        : overlay.clipboard ? 410 : overlay.contextMenu ? 292 : overlay.powerOpen ? (item ? item.implicitWidth : 350) : 430)
        height: Math.min(parent.height - 24 - (overlay.vertical ? 0 : overlay.free), overlay.powerOpen ? (item ? item.implicitHeight : 221) : overlay.start ? (item ? item.implicitHeight : 678)
                         : overlay.workspaces ? 470 : overlay.notificationsOpen ? 554 : overlay.tasks || overlay.tray || overlay.quick || overlay.contextMenu ? (item ? item.implicitHeight : 96)
                         : overlay.calendar ? 365 : overlay.assist ? (item ? item.implicitHeight : 384) : overlay.clipboard ? 530 : 326)
        focus: true
        source: {
            switch (desk.popup) {
            case "tray": return "TrayPanel.qml";
            case "workspaces": return "WorkspaceProfiles.qml";
            case "notifications": return "NotificationCenter.qml";
            case "power": return "PowerPanel.qml";
            case "launcher": return "Launcher.qml";
            case "tasks": return "TaskMenu.qml";
            case "calendar": return "CalendarPanel.qml";
            case "emoji": case "voice": case "accessibility": return "AssistPanel.qml";
            case "clipboard": return "ClipboardPanel.qml";
            case "context": return "ShellMenu.qml";
            case "quick": return "QuickPanel.qml";
            default: return "";
            }
        }
        transform: Translate {
            id: slide
        }
        onLoaded: if (Theme.animations)
            enter.restart()
        ParallelAnimation {
            id: enter
            NumberAnimation {
                target: slide
                property: overlay.vertical && !overlay.powerOpen ? "x" : "y"
                from: overlay.contextMenu ? 3 : overlay.powerOpen ? 7 : overlay.atTop || overlay.atLeft ? -34 : 34
                to: 0
                duration: Theme.ms(overlay.contextMenu ? 80 : 170)
                easing.type: Easing.OutCubic
            }
            NumberAnimation {
                target: panel
                property: "opacity"
                from: 0.2
                to: 1
                duration: Theme.ms(overlay.contextMenu ? 80 : 145)
                easing.type: Easing.OutCubic
            }
        }
    }
}
