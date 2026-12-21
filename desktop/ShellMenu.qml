pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

Rectangle {
    id: menu
    objectName: "shell-context"
    radius: Math.min(12, Theme.radius)
    color: Theme.glass
    GlassPane {}
    border.color: Theme.rim
    implicitHeight: 14 + rows.reduce((h, row) => h + (row.divider ? 46 : 37), 0)
    readonly property var rows: {
        const result = [];
        let divider = false;
        function row(id, text, symbol, hint) {
            result.push({id: id, text: text, symbol: symbol, hint: hint || "", divider: divider});
            divider = false;
        }
        function clipboard() { row("clipboard", "Clipboard history", "clipboard", Theme.shortcut(6)); }
        function files() { row("files", "File Explorer", "folder", Theme.shortcut(0)); }
        function terminal() {
            if (desk.available("terminal"))
                row("terminal", "Terminal", "terminal", "Ctrl+Alt+T");
        }
        function overview() {
            row("overview", "Task view", "restore", "Win+Tab");
            row("workspaces", "Workspace profiles", "grid");
        }
        function showDesktop() { row("desktop", "Show or restore desktop", "monitor", Theme.shortcut(2)); }
        function quick() { row("quick", "Quick settings", "grid", Theme.shortcut(4)); }
        function searchToggle() {
            if (Theme.store)
                row("toggle-search", Theme.showSearch ? "Hide search" : "Show search", "search");
        }
        function taskbarSettings() { row("Taskbar", "Taskbar settings", "settings"); }

        switch (desk.contextTarget) {
        case "window":
            if (desk.windowMaximized)
                row("restore", "Restore", "restore", "Win+↓");
            else
                row("maximize", "Maximize", "square", "Win+↑");
            row("minimize", "Minimize", "minus", Theme.shortcut(5));
            divider = true;
            row("left", "Snap left", "arrow-left", "Win+←");
            row("right", "Snap right", "arrow-right", "Win+→");
            divider = true;
            row("close", "Close window", "x", "Alt+F4");
            break;
        case "desktop":
            if (desk.available("place:desktop"))
                row("place:desktop", "Open Desktop folder", "folder");
            else
                files();
            terminal();
            divider = true;
            clipboard();
            overview();
            divider = true;
            row("Displays", "Display settings", "monitor");
            row("Personalization", "Personalize", "image");
            break;
        case "start":
            row("System", "System", "monitor");
            row("settings", "Settings", "settings", Theme.shortcut(1));
            files();
            terminal();
            divider = true;
            row("launcher", "Search", "search", "Win+S");
            clipboard();
            divider = true;
            row("power", "Shut down or sign out", "power");
            showDesktop();
            break;
        case "finder-file": {
            const app = Array.from(desk.tasks).find(t => t.active);
            if (app?.launch) row("finder-new", "New " + app.label + " window", "plus");
            files();
            terminal();
            clipboard();
            if (app?.windows?.some(w => w.active)) {
                divider = true;
                const front = app.windows.find(w => w.active);
                row("finder-close-" + front.key, "Close active window", "x", "Alt+F4");
            }
            break;
        }
        case "finder-go":
            for (const place of desk.apps)
                if (place.id.startsWith("place:")) row(place.id, place.name, place.symbol || "folder");
            divider = result.length > 0;
            row("Apps", "Applications", "grid");
            row("launcher", "Search", "search", "Win+S");
            break;
        case "finder-window":
            overview();
            showDesktop();
            divider = true;
            for (const app of desk.tasks)
                for (const win of app.windows)
                    row("finder-focus-" + win.key, win.title || app.label,
                        win.active ? "check" : win.minimized ? "minus" : "square");
            break;
        case "finder-view":
            row("Displays", "Displays", "monitor");
            row("Personalization", "Appearance", "image");
            taskbarSettings();
            divider = true;
            if (Theme.store) {
                row("finder-glass", Theme.liquid ? "Disable liquid glass" : "Enable liquid glass", "sun");
                searchToggle();
            }
            quick();
            break;
        case "search":
            row("launcher", "Search apps and folders", "search", "Win+S");
            clipboard();
            divider = true;
            searchToggle();
            taskbarSettings();
            break;
        case "overview":
            overview();
            divider = true;
            for (let n = 1; n <= (desk.workspaceCount || 4); ++n)
                row("workspace-" + n, "Desktop " + n, desk.workspace === n ? "check" : "monitor", "Win+Ctrl+" + n);
            break;
        case "layout":
            row("english", "English (US)", desk.layoutIndex === 0 ? "check" : "");
            row("persian", "فارسی (ایران)", desk.layoutIndex === 1 ? "check" : "");
            divider = true;
            row("layout", "Switch language", "arrow-down-up", "Alt+Shift");
            break;
        case "network":
            row("Network", "Network settings", "wifi");
            if (controls.hasTool("network"))
                row("connections", "Manage connections", "list");
            row("Bluetooth", "Bluetooth settings", "bluetooth");
            divider = true;
            quick();
            break;
        case "sound":
            row("Sound", "Sound settings", "volume-2");
            if (controls.volume >= 0 && !controls.busy)
                row("muted", controls.muted ? "Unmute" : "Mute", controls.muted ? "volume-2" : "volume-x");
            if (controls.hasTool("audio"))
                row("audio", "Volume mixer", "list");
            divider = true;
            quick();
            break;
        case "battery":
            quick();
            row("power", "Power options", "power");
            row("System", "System information", "monitor");
            break;
        case "clock":
            row("calendar", "Open calendar", "clock");
            row("copy-time", "Copy date and time", "copy");
            divider = true;
            row("Notifications", "Notification settings", "bell");
            break;
        case "edge":
            showDesktop();
            overview();
            break;
        default:
            overview();
            showDesktop();
            clipboard();
            divider = true;
            searchToggle();
            if (Theme.store)
                row("align", Theme.taskbarLeft ? "Center taskbar icons" : Theme.verticalBar ? "Align icons to the top" : "Align icons to the left", "list");
            taskbarSettings();
        }
        return result;
    }

    function activate(id) {
        if (desk.contextTarget === "window") {
            desk.windowAction(id);
            return;
        }
        if (id.startsWith("place:")) {
            desk.launch(id);
            return;
        }
        if (id.startsWith("finder-focus-") || id.startsWith("finder-close-")) {
            desk.taskAction(Number(id.split("-")[2]), id.startsWith("finder-close-"));
            return;
        }
        switch (id) {
        case "finder-glass": Theme.store.apply({liquidGlass: !Theme.liquid}); break;
        case "finder-new": {
            const app = Array.from(desk.tasks).find(t => t.active);
            if (app?.launch) desk.newWindow(app.launch);
            return;
        }
        case "desktop": desk.showDesktop(); return;
        case "overview": desk.overview(); return;
        case "copy-time": desk.copyDateTime(); return;
        case "clipboard": case "calendar": case "quick": case "launcher": case "power": case "workspaces":
            desk.toggle(id);
            return;
        case "files": case "terminal": case "settings":
            desk.launch(id);
            return;
        case "layout": case "english": case "persian":
            if (id === "layout" || (id === "persian") !== (desk.layoutIndex === 1))
                desk.switchLayout();
            break;
        case "connections": case "audio":
            controls.openTool(id === "audio" ? "audio" : "network");
            break;
        case "muted": controls.toggle("muted"); break;
        case "toggle-search": Theme.store.apply({showSearch: !Theme.showSearch}); break;
        case "align": Theme.store.apply({taskbarLeft: !Theme.taskbarLeft}); break;
        default:
            if (id.startsWith("workspace-"))
                desk.switchWorkspace(Number(id.slice(-1)));
            else {
                desk.openSettings(id);
                return;
            }
        }
        desk.toggle("context");
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
    }
    ListView {
        id: list
        anchors.fill: parent
        anchors.margins: 7
        clip: true
        focus: true
        model: menu.rows
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationWraps: true
        ScrollBar.vertical: ScrollBar {}
        Keys.onReturnPressed: if (currentItem) currentItem.clicked()
        Keys.onEnterPressed: if (currentItem) currentItem.clicked()
        Keys.onSpacePressed: if (currentItem) currentItem.clicked()
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
                currentIndex = event.key === Qt.Key_Home ? 0 : count - 1;
                event.accepted = true;
            }
        }
        delegate: AbstractButton {
            id: action
            required property var modelData
            required property int index
            objectName: "shell-" + modelData.id
            width: list.width
            height: topInset + 37
            topInset: modelData.divider ? 9 : 0
            topPadding: topInset
            text: modelData.text
            hoverEnabled: true
            activeFocusOnTab: false
            Accessible.name: text
            onHoveredChanged: if (hovered) list.currentIndex = index
            onClicked: menu.activate(modelData.id)
            Rectangle {
                visible: action.modelData.divider
                x: 5
                y: 4
                height: 1
                width: parent.width - x * 2
                color: Theme.line
            }
            background: Rectangle {
                radius: 6
                color: action.down ? Theme.selection : action.ListView.isCurrentItem ? Theme.hover : "transparent"
            }
            contentItem: Item {
                Icon {
                    x: 9
                    anchors.verticalCenter: parent.verticalCenter
                    name: action.modelData.symbol
                    color: name === "check" ? Theme.tint : Theme.text
                    size: 17
                }
                Text {
                    x: 38
                    anchors.verticalCenter: parent.verticalCenter
                    width: hint.x - x - 6
                    color: Theme.text
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.px(14)
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    text: action.text
                }
                Text {
                    id: hint
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    color: Theme.muted
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.px(12)
                    text: action.modelData.hint
                }
            }
        }
    }
}
