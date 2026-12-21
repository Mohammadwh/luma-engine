pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

Rectangle {
    id: desktop
    color: Theme.base
    readonly property var source: typeof lumaDesktop === "undefined" ? null : lumaDesktop
    readonly property var entries: Theme.options.desktopIcons && source ? Array.from(source.entries) : []
    readonly property int edge: Theme.barEdge
    readonly property int bar: Theme.options.barHeight ?? 48
    readonly property int cellWidth: Theme.px(95)
    readonly property int cellHeight: Theme.px(100)
    readonly property int workHeight: height - 16 - (edge < 2 ? bar : 0)
    readonly property bool needPager: entries.length > Math.min(128, columns * Math.max(1, Math.floor(workHeight / cellHeight)))
    readonly property int rows: Math.max(1, Math.floor((workHeight - (needPager ? 46 : 0)) / cellHeight))
    readonly property int columns: Math.max(1, Math.floor((width - 16 - (edge >= 2 ? bar : 0)) / cellWidth))
    readonly property int capacity: Math.min(128, columns * rows)
    readonly property int pages: Math.ceil(entries.length / capacity)
    property int page: 0
    readonly property var items: entries.slice(page * capacity, (page + 1) * capacity)
    property var selected: []
    property var previous: []
    property point start
    property bool dragging: false
    onEntriesChanged: {
        if (menu) menu.close();
        page = 0;
        selected = [];
    }
    onPagesChanged: page = Math.max(0, Math.min(page, pages - 1))
    onPageChanged: selected = []
    Connections {
        target: desktop.Window.window
        function onActiveChanged() {
            if (!desktop.Window.window.active) desktop.finish(true);
        }
    }
    function finish(cancelled) {
        if (!dragging) return;
        dragging = false;
        if (cancelled) selected = previous;
        if ((Theme.options.marqueeFade ?? true) && Theme.animations) {
            fade.duration = Theme.ms((Theme.options.marqueeDuration ?? 220) /
                (cancelled && (Theme.options.marqueeInactive ?? true) ? 4 : 1));
            fade.restart();
        } else band.opacity = 0;
    }
    function itemsMenu(index, point) {
        const entry = items[index];
        if (!selected.includes(entry.name)) selected = [entry.name];
        const names = selected.slice();
        menu.showAt(desktop, point.x, point.y, [
            ["arrow-right", "Open", () => source.open(entry.name,false)],
            ["folder", "Show in Files", () => source.open(entry.name,true)],
            ["copy", "Copy", () => source.copy(names,false)],
            ["clipboard", "Copy as path", () => source.copy(names,true)],
            ["grid", "Select all", () => selected = items.map(i => i.name)],
            ["refresh-cw", "Refresh", () => source.refresh()]
        ]);
    }
    readonly property var pausedScreens: typeof desk !== "undefined" && desk ? desk.fullscreenOutputs || [] : []
    readonly property bool obscured: Theme.gaming || pausedScreens.includes("*") || pausedScreens.includes(Screen.name)
    WallpaperView { id: wallpaper; anchors.fill: parent; suspended: desktop.obscured }
    AppMenu { id: menu }
    MouseArea {
        id: pad
        anchors.fill: parent
        acceptedButtons: Qt.RightButton | Qt.LeftButton
        preventStealing: true
        hoverEnabled: (wallpaper.web || wallpaper.scene) && !desktop.obscured
        onPressed: mouse => {
            desktop.finish(true);
            fade.stop();
            band.opacity = 0;
            if (mouse.button !== Qt.LeftButton) return;
            desktop.start = Qt.point(mouse.x,mouse.y);
            desktop.previous = desktop.selected;
            if (!(mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier))) desktop.selected = [];
        }
        onPositionChanged: mouse => {
            if (hoverEnabled && !pressedButtons) wallpaper.pointer(mouse.x, mouse.y, false);
            if (!(pressedButtons & Qt.LeftButton)) return;
            const from = desktop.start;
            if (!desktop.dragging && Math.hypot(from.x-mouse.x,from.y-mouse.y) < 4) return;
            desktop.dragging = true;
            band.x = Math.min(from.x, mouse.x);
            band.y = Math.min(from.y, mouse.y);
            band.width = Math.abs(from.x - mouse.x);
            band.height = Math.abs(from.y - mouse.y);
            band.opacity = 1;
            const ctrl = mouse.modifiers & Qt.ControlModifier;
            const selection = new Set((ctrl || (mouse.modifiers & Qt.ShiftModifier)) ? desktop.previous : []);
            for (let i=0; i<icons.count; ++i) {
                const cell = icons.itemAt(i);
                if (cell && cell.x < band.x+band.width && cell.y < band.y+band.height
                    && cell.x+cell.width > band.x && cell.y+cell.height > band.y) {
                    const name = cell.modelData.name;
                    if (ctrl && selection.has(name)) selection.delete(name);
                    else selection.add(name);
                }
            }
            desktop.selected = Array.from(selection);
        }
        onReleased: desktop.finish(false)
        onCanceled: desktop.finish(true)
        onClicked: mouse => {
            if (hoverEnabled && mouse.button === Qt.LeftButton && Math.hypot(mouse.x-desktop.start.x, mouse.y-desktop.start.y) < 4)
                wallpaper.pointer(mouse.x, mouse.y, true);
            if (mouse.button === Qt.RightButton) {
                desktop.selected = [];
                desk.contextMenu("desktop", Qt.point(mouse.x, mouse.y));
            }
        }
    }
    WidgetLayer { suspended: desktop.obscured }
    Repeater {
        id: icons
        model: desktop.items
        delegate: Rectangle {
            id: cell
            required property int index
            required property var modelData
            objectName: "desktop-item-" + index
            readonly property bool chosen: desktop.selected.includes(modelData.name)
            x: 8 + (desktop.edge === 2 ? desktop.bar : 0) + Math.floor(index / desktop.rows)*desktop.cellWidth
            y: 8 + (desktop.edge === 1 ? desktop.bar : 0) + (index % desktop.rows)*desktop.cellHeight
            width: desktop.cellWidth - 6
            height: desktop.cellHeight - 5
            radius: Math.min(7, Theme.radius)
            color: chosen ? Qt.alpha(Theme.selection, .74) : hit.containsMouse ? "#27ffffff" : "transparent"
            border.color: chosen ? Theme.tint : "transparent"
            Accessible.name: modelData.name
            Accessible.role: Accessible.ListItem
            Accessible.selected: chosen
            Image {
                y: 5
                anchors.horizontalCenter: parent.horizontalCenter
                width: Theme.px(48)
                height: width
                sourceSize: Qt.size(96,96)
                source: cell.modelData.icon ? Theme.icon(cell.modelData.icon) : ""
                fillMode: Image.PreserveAspectFit
                Icon {
                    anchors.centerIn: parent
                    visible: parent.status !== Image.Ready
                    name: cell.modelData.directory ? "folder" : "file"
                    size: Theme.px(39)
                    color: "white"
                }
            }
            Text {
                x: 3; y: Theme.px(55)
                width: parent.width - 6
                text: cell.modelData.name
                textFormat: Text.PlainText
                font.family: Theme.fontFamily
                font.pixelSize: Theme.px(13)
                wrapMode: Text.Wrap
                elide: Text.ElideRight
                maximumLineCount: 2
                horizontalAlignment: Text.AlignHCenter
                color: "white"
                style: Text.Outline
                styleColor: "#88000000"
            }
            MouseArea {
                id: hit
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onClicked: mouse => {
                    if (mouse.button === Qt.RightButton)
                        desktop.itemsMenu(cell.index, mapToItem(desktop, mouse.x,mouse.y));
                    else if (mouse.modifiers & Qt.ControlModifier)
                        desktop.selected = cell.chosen ? desktop.selected.filter(n => n !== cell.modelData.name)
                                                       : desktop.selected.concat([cell.modelData.name]);
                    else if ((mouse.modifiers & Qt.ShiftModifier) && desktop.selected.length) {
                        const anchor = desktop.items.findIndex(i => i.name === desktop.selected[0]);
                        desktop.selected = desktop.items.slice(Math.min(anchor,cell.index),
                            Math.max(anchor,cell.index)+1).map(i => i.name);
                    } else desktop.selected = [cell.modelData.name];
                }
                onDoubleClicked: mouse => {
                    if (mouse.button === Qt.LeftButton) desktop.source.open(cell.modelData.name,false);
                }
            }
        }
    }
    Rectangle {
        anchors.right: parent.right
        anchors.rightMargin: 10 + (desktop.edge === 3 ? desktop.bar : 0)
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 8 + (desktop.edge === 0 ? desktop.bar : 0)
        visible: desktop.pages > 1
        width: 139; height: 38; radius: 8
        color: Theme.panel; border.color: Theme.rim
        Row {
            anchors.centerIn: parent
            QuickButton {
                glyph: "chevron-left"; text: "Previous icons"
                enabled: desktop.page > 0
                onClicked: desktop.page--
            }
            QuickLabel {
                width: 64; height: 34; horizontalAlignment: Text.AlignHCenter
                text: (desktop.page+1) + " / " + desktop.pages
            }
            QuickButton {
                glyph: "chevron-right"; text: "Next icons"
                enabled: desktop.page + 1 < desktop.pages
                onClicked: desktop.page++
            }
        }
    }
    Rectangle {
        id: band
        objectName: "desktop-marquee"
        opacity: 0
        visible: opacity > 0
        readonly property color paint: Theme.options.marqueeColor || Theme.accent
        color: Qt.alpha(paint, .26)
        border.color: Qt.lighter(paint,1.35)
        NumberAnimation { id: fade; target: band; property: "opacity"; to: 0; easing.type: Easing.OutQuad }
    }
}
