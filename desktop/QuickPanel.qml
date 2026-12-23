pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root
    readonly property int tileColumns: (Theme.options.quickColumns ?? 1) + 2
    readonly property bool tileLabels: Theme.options.quickLabels !== false
    readonly property var mixerRows: ["brightness","volume"].filter(item => item === "brightness" ? Theme.options.quickBrightness !== false : Theme.options.quickVolume !== false)
    readonly property var monitorNames: Array.from(Qt.application.screens).map(s => s.name).filter(Boolean)
    readonly property bool selectMonitor: monitorNames.length > 1 && mixerRows.includes("brightness")
    property string brightnessTarget: ""
    readonly property string activeMonitor: monitorNames.includes(brightnessTarget) ? brightnessTarget
            : monitorNames.includes(Screen.name) ? Screen.name : monitorNames[0] || ""
    readonly property var monitor: activeMonitor && typeof controls.energy.forOutput === "function"
            ? controls.energy.forOutput(activeMonitor) : controls.energy
    function readMonitor() {
        if (monitor) monitor.refreshDisplay()
    }
    onMonitorChanged: readMonitor()
    implicitWidth: (tileColumns === 4 ? 489 : 404) + Math.max(0, Theme.px(200) - 200)
    readonly property int homeHeight: 174 + (selectMonitor ? 43 : 0) - 41*(2-mixerRows.length) + Math.ceil(tiles.length / tileColumns) * ((tileLabels ? 85 : 63) + Math.max(0,Theme.px(16)-16))
    // The shell clamps this to the current work area. Keep room for at least
    // one complete mixer row and for all entries in the tile editor.
    implicitHeight: Math.max(homeHeight, page === "edit" ? 496
        : page === "sound" ? 438 : page === "access" ? 382
        : page === "wifi" || page === "bluetooth" ? 407 : page ? 344 : 0)
    radius: Theme.radius
    color: Theme.glass
    GlassPane {}
    border.color: Theme.rim
    readonly property bool compact: width < 365 || height < 327
    readonly property int pad: compact ? 13 : 22
    readonly property int foot: compact ? 44 : 52
    readonly property var tiles: (Theme.options.quickTiles || "wifi,bluetooth,airplane,saver,focus,access").split(",")
    readonly property var catalogue: ({
        wifi: ["Wi-Fi", "wifi", "Network", "network"],
        bluetooth: ["Bluetooth", "bluetooth", "Bluetooth", "bluetooth"],
        airplane: ["Airplane mode", "airplane", "Network", ""],
        saver: ["Energy saver", "saver", "System", ""],
        game: ["Game Mode", "gamepad", "System", ""],
        focus: ["Do not disturb", "moon", "Notifications", ""],
        access: ["Accessibility", "access", "Personalization", ""],
        mic: ["Microphone", "mic", "Sound", "audio"],
        sound: ["Sound output", "headphones", "Sound", "audio"],
        display: ["Display", "monitor", "Displays", ""]
    })
    readonly property bool contextOpen: menu.visible
    property string page: ""
    property var origin
    property string note
    readonly property bool canSavePower: controls.energy.profiles.includes("power-saver")
    readonly property bool battery: controls.energy.battery >= 0
    readonly property string status: battery ? controls.energy.battery + "%" + (controls.energy.charging ? " · Charging" : "")
        : controls.wired ? "Ethernet" : controls.ssid || "Offline"
    readonly property string networkIcon: controls.wired ? "ethernet" : controls.ssid ? "wifi" : "globe"

    function go(target, source) {
        origin = source;
        page = target;
        if (target === "wifi" && controls.wifi) controls.wireless.scan();
        if (target === "sound") controls.audio.refresh();
        if (details.item) details.item.focusBack();
    }
    function back() {
        if (dragging) {
            drag = null;
            return true;
        }
        if (!page) return false;
        if (details.item && details.item.cancelSelection()) return true;
        if (page === "bluetooth") controls.blue.stopScan();
        page = "";
        if (origin && origin.visible) origin.forceActiveFocus(Qt.BacktabFocusReason);
        return true;
    }
    function explain(text) {
        note = text;
        clearNote.restart();
    }
    // Keep the repeater and its pointer grab alive. Move only the visuals until
    // release, with the same insertion order in the grid and the editor.
    property var drag: null
    property bool tilePressed: false
    readonly property bool dragging: !!drag
    property point dragPoint
    readonly property int dropIndex: {
        if (!dragging) return -1;
        const box = drag.box;
        const p = dragPoint;
        if (p.x < 0 || p.x >= box.width || p.y < 0 || p.y >= box.height) return -1;
        const col = Math.min(drag.cols-1, Math.floor((p.x + drag.gapX/2) / drag.dx));
        const row = Math.floor((p.y + box.contentY + drag.gapY/2) / drag.dy);
        return Math.max(0, Math.min(drag.keys.length-1, row*drag.cols + col));
    }
    function tileGrab(transition, point, index, box, layout, keys, cell) {
        // Keep a short, scrollable panel from treating a vertical reorder
        // as a flick. Wheel scrolling remains available outside a press.
        if (transition === PointerDevice.GrabPassive) tilePressed = true;
        if (transition === PointerDevice.UngrabPassive || transition === PointerDevice.CancelGrabPassive ||
            transition === PointerDevice.UngrabExclusive || transition === PointerDevice.CancelGrabExclusive) tilePressed = false;
        if (transition === PointerDevice.GrabExclusive && !dragging) {
            const gridMode = box === gridScroll;
            const gx = gridMode ? layout.columnSpacing : 0;
            const gy = gridMode ? layout.rowSpacing : layout.spacing;
            box.cancelFlick();
            dragPoint = box.mapFromItem(null, point.scenePosition);
            drag = {box, keys, index, cols: gridMode ? layout.columns : 1,
                dx: cell.width+gx, dy: cell.height+gy, gapX:gx, gapY:gy};
        } else if (dragging && drag.box === box && drag.index === index) {
            if (transition === PointerDevice.CancelGrabExclusive) drag = null;
            if (transition !== PointerDevice.UngrabExclusive) return;
            dragPoint = box.mapFromItem(null, point.scenePosition);
            const to = dropIndex;
            drag = null;
            if (to < 0 || to === index) return;
            if (box !== gridScroll) {
                details.item.reorder(index, to);
                return;
            }
            const next = tiles.slice();
            next.splice(to,0,next.splice(index,1)[0]);
            if (!Theme.store?.apply({"quickTiles":next.join(",")}))
                explain(Theme.store?.error || "Could not save quick settings");
        }
    }
    function previewShift(index) {
        const to = dropIndex;
        if (to < 0) return Qt.point(0,0);
        const from = drag.index, cols = drag.cols;
        const slot = index > from && index <= to ? index-1
                   : index < from && index >= to ? index+1 : index;
        return Qt.point((slot%cols - index%cols)*drag.dx,
                        (Math.floor(slot/cols)-Math.floor(index/cols))*drag.dy);
    }
    function resetDrag() {
        drag = null;
        tilePressed = false;
    }
    onPageChanged: resetDrag()
    onVisibleChanged: if (!visible) resetDrag()
    onTilesChanged: resetDrag()
    Timer {
        interval: 32
        repeat: true
        running: root.dragging && root.dropIndex >= 0
        onTriggered: {
            const box = root.drag.box;
            const y = root.dragPoint.y;
            const edge = Math.min(22,box.height/4);
            const speed = y < edge ? -6 : y > box.height-edge ? 6 : 0;
            if (speed) box.contentY = Math.max(0,Math.min(box.contentHeight-box.height,box.contentY+speed));
        }
    }
    function powered(key) {
        switch (key) {
        case "wifi": return controls.wifi;
        case "bluetooth": return controls.bluetooth;
        case "airplane": return controls.airplane;
        case "game": return Theme.gaming;
        case "focus": return controls.focus;
        case "mic": return controls.audio.micAvailable && !controls.audio.micMuted;
        case "saver": return controls.energy.profile === "power-saver";
        default: return false;
        }
    }
    function available(key) {
        switch (key) {
        case "wifi": return controls.wifiAvailable;
        case "bluetooth": return controls.bluetoothAvailable;
        case "airplane": return controls.airplaneAvailable;
        case "focus": return controls.focusAvailable;
        case "saver": return canSavePower;
        case "mic": return controls.audio.micAvailable;
        default: return true;
        }
    }
    function activate(key, source) {
        switch (key) {
        case "sound": case "access": go(key, source); return;
        case "game":
            if (Theme.store?.apply({gameMode:Theme.gaming ? 0 : 2}))
                explain(Theme.options.gameMode === 2 ? "Game Mode on" : "Game Mode off");
            return;
        case "display": desk.openSettings("Displays"); return;
        case "mic":
            if (available(key)) controls.audio.toggleMic();
            else explain("No microphone detected");
            return;
        }
        if (!available(key)) {
            if (["wifi","bluetooth","saver"].includes(key)) go(key, source);
            else explain(catalogue[key][0] + " is unavailable");
        } else if (!controls.busy) controls.toggle(key);
    }
    function openTool(tool) {
        if (controls.hasTool(tool)) {
            controls.openTool(tool);
            desk.toggle("quick");
        } else explain("No compatible utility is installed");
    }
    function context(anchor, x, y, key, ssid) {
        const entry = catalogue[key] || ["","","",""];
        const rows = [];
        if (key === "game" && !page)
            rows.push(["gamepad", "Auto on fullscreen", () => Theme.store?.apply({gameMode:1})]);
        if (key === "saver" && !page)
            rows.push(["saver", "Power mode", () => go("saver",editButton)]);
        if (ssid) rows.push(["copy", "Copy network name", () => appActions.copyText(ssid)]);
        if (entry[3] && controls.hasTool(entry[3]))
            rows.push(["arrow-right", entry[3] === "audio" ? "Sound devices" : entry[3] === "bluetooth" ? "Manage devices" : "Manage connections", () => openTool(entry[3])]);
        rows.push(["settings", entry[2] ? entry[2] + " settings" : "All settings", () => desk.openSettings(entry[2] || "Personalization")]);
        if (!page) rows.push(["edit", "Edit quick settings", () => go("edit", editButton)]);
        rows.push(["refresh-cw", "Refresh", () => {
            controls.refresh();
            if (key === "wifi" && controls.wifi) controls.wireless.scan();
            if (key === "display") root.readMonitor();
        }]);
        menu.showAt(anchor, x, y, rows);
    }
    Component.onCompleted: root.readMonitor()
    Component.onDestruction: if (page === "bluetooth" && controls && controls.blue) controls.blue.stopScan()
    Timer { id: clearNote; interval: 3200; onTriggered: root.note = "" }
    Timer {
        interval: 10000
        running: root.visible
        repeat: true
        onTriggered: controls.refresh()
    }
    readonly property bool wifiOn: controls.wifi
    onWifiOnChanged: if (page === "wifi" && wifiOn) controls.wireless.scan()
    Shortcut {
        sequence: "Alt+Left"
        enabled: !!root.page && !root.contextOpen
        onActivated: root.back()
    }
    AppMenu { id: menu }

    // A single material and a recessed footer follow the user's accent and radius.
    Rectangle {
        anchors.fill: parent
        anchors.margins: 1
        radius: Math.max(0,root.radius-1)
        gradient: Gradient {
            GradientStop { position: 0; color: "#0dffffff" }
            GradientStop { position: 1; color: "#07000000" }
        }
    }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: mouse => {
            if (mouse.button === Qt.RightButton) root.context(root,mouse.x,mouse.y,root.page,"");
        }
    }

    Item {
        id: home
        anchors.fill: parent
        visible: !root.page
        readonly property int rows: Math.ceil(root.tiles.length / 3)
        readonly property int gap: root.compact ? 8 : 12
        readonly property int levels: (root.mixerRows.length + (root.selectMonitor ? 1 : 0)) * (root.compact ? 37 : 43) + 5
        Flickable {
            id: gridScroll
            interactive: !root.tilePressed
            x: root.pad
            y: root.compact ? 12 : 21
            width: parent.width - x*2
            height: Math.max(0, parent.height - y - root.foot - home.levels - 6)
            contentHeight: grid.height
            contentWidth: width
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            ScrollBar.vertical: ScrollBar {}
            Grid {
                id: grid
                columns: Math.min(root.tileColumns,Math.max(2,Math.floor((gridScroll.width+columnSpacing)/80)))
                columnSpacing: home.gap
                rowSpacing: root.compact ? 8 : 13
                Repeater {
                    model: root.tiles
                    delegate: Item {
                        id: tile
                        required property int index
                        required property string modelData
                        readonly property string field: modelData
                        readonly property var entry: root.catalogue[field]
                        readonly property bool active: root.powered(field)
                        readonly property bool available: root.available(field)
                        readonly property bool split: field === "wifi" || field === "bluetooth" || field === "saver"
                        readonly property string title: field === "wifi" && controls.ssid ? controls.ssid
                            : field === "bluetooth" && controls.blue.connectedName ? controls.blue.connectedName : entry[0]
                        readonly property int tileHeight: root.compact ? 43 : 50
                        readonly property int moreWidth: split ? Math.min(39, Math.round(width*.39)) : 0
                        readonly property color foreground: active ? Theme.tintInk : Theme.panelText
                        width: Math.floor((gridScroll.width - (grid.columns-1)*grid.columnSpacing)/grid.columns)
                        height: tileHeight + (root.tileLabels ? (root.compact ? 22 : 24) + Math.max(0,Theme.px(14)-14) : 0)
                        readonly property point shift: root.previewShift(index)
                        transform: Translate { x: tile.shift.x; y: tile.shift.y }
                        opacity: root.dragging && root.drag.index === index ? 0 : 1
                        DragHandler {
                            target: null
                            dragThreshold: 7
                            cursorShape: Qt.ClosedHandCursor
                            grabPermissions: PointerHandler.CanTakeOverFromAnything | PointerHandler.ApprovesCancellation
                            acceptedButtons: Qt.LeftButton
                            onGrabChanged: (transition, point) =>
                                root.tileGrab(transition, point, tile.index, gridScroll, grid, root.tiles, tile)
                            onCentroidChanged: if (active) root.dragPoint = gridScroll.mapFromItem(null,centroid.scenePosition)
                        }
                        Rectangle {
                            width: parent.width
                            height: tile.tileHeight
                            radius: Theme.options.quickRadius ?? 6
                            color: tile.active ? Theme.tint : Qt.alpha(Theme.panelText, Theme.contrast ? .13 : .06)
                            border.color: tile.active ? Qt.lighter(Theme.tint,1.12) : Theme.line
                            Behavior on color { ColorAnimation { duration: Theme.ms(115) } }
                            QuickButton {
                                id: action
                                width: parent.width - tile.moreWidth
                                height: parent.height
                                text: tile.entry[0]
                                objectName: "quick-tile-" + tile.field
                                glyph: tile.field === "mic" && !tile.active ? "mic-off" : tile.entry[1]
                                hint: root.dragging ? "" : tile.entry[0] + (tile.available ? "" : " · Unavailable") + " · Drag to rearrange"
                                iconSize: Theme.options.quickIconSize ?? 21
                                ink: tile.foreground
                                inactive: !tile.available
                                Accessible.role: ["access","sound","display"].includes(tile.field) ? Accessible.Button : Accessible.CheckBox
                                Accessible.checked: tile.active
                                onClicked: root.activate(tile.field, action)
                                onActiveFocusChanged: if (activeFocus) {
                                    gridScroll.contentY = Math.max(0,Math.min(tile.y,Math.max(gridScroll.contentY,tile.y+tile.height-gridScroll.height)));
                                }
                            }
                            Rectangle {
                                visible: tile.split
                                anchors.verticalCenter: parent.verticalCenter
                                x: action.width
                                height: parent.height * .54
                                width: 1
                                color: tile.active ? Qt.alpha(Theme.tintInk,.29) : Theme.line
                            }
                            QuickButton {
                                id: more
                                objectName: "quick-more-" + tile.field
                                visible: tile.split
                                x: action.width
                                width: tile.moreWidth
                                height: parent.height
                                glyph: "chevron-right"
                                hint: root.dragging ? "" : text
                                ink: tile.foreground
                                iconSize: 17
                                text: tile.field === "wifi" ? "Manage Wi-Fi connections" : tile.field === "saver" ? "Power mode" : "Manage Bluetooth devices"
                                onClicked: root.go(tile.field,more)
                            }
                        }
                        QuickLabel {
                            width: parent.width
                            height: parent.height - y
                            y: tile.tileHeight + 3
                            visible: root.tileLabels
                            text: tile.title
                            horizontalAlignment: Text.AlignHCenter
                            font.pixelSize: Theme.px(root.compact ? 12 : 13)
                            color: tile.available ? Theme.panelText : Theme.panelMuted
                            ToolTip.visible: !root.dragging && truncated && labelHover.hovered
                            ToolTip.text: text
                            HoverHandler { id: labelHover }
                        }
                        MouseArea {
                            anchors.fill: parent
                            acceptedButtons: Qt.RightButton
                            onClicked: mouse => root.context(tile,mouse.x,mouse.y,tile.field,"")
                        }
                    }
                }
            }
        }

        Column {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: root.pad-5
            anchors.rightMargin: root.pad-6
            anchors.bottom: footer.top
            anchors.bottomMargin: root.compact ? 6 : 15
            spacing: root.compact ? 2 : 9
            RowLayout {
                visible: root.selectMonitor
                width: parent.width
                height: 34
                QuickLabel {
                    Layout.fillWidth: true
                    text: "Brightness display"
                    color: Theme.muted
                    font.pixelSize: Theme.px(13)
                }
                PreferenceSelect {
                    objectName: "quick-brightness-output"
                    Accessible.name: "Brightness display"
                    model: root.monitorNames
                    currentIndex: root.monitorNames.indexOf(root.activeMonitor)
                    Layout.preferredWidth: Math.min(parent.width * .54, 215)
                    onActivated: index => root.brightnessTarget = root.monitorNames[index]
                }
            }
            Repeater {
                model: root.mixerRows
                delegate: RowLayout {
                    id: row
                    required property string modelData
                    readonly property bool audio: modelData === "volume"
                    readonly property int reading: audio ? controls.volume : root.monitor === controls.energy ? controls.brightness : (root.monitor?.brightness ?? -1)
                    width: parent.width
                    height: 34
                    spacing: 9
                    QuickButton {
                        text: row.audio ? (controls.muted ? "Unmute" : "Mute") : "Display settings"
                        glyph: row.audio ? (controls.muted || controls.volume <= 0 ? "volume-x" : "volume-2") : "sun"
                        iconSize: 20
                        onClicked: row.audio ? controls.toggle("muted") : desk.openSettings("Displays")
                        enabled: !row.audio || (controls.volume >= 0 && !controls.busy)
                    }
                    QuickSlider {
                        objectName: "quick-slider-" + row.modelData
                        Layout.fillWidth: true
                        visible: row.reading >= 0
                        Accessible.name: row.audio ? "Volume" : "Brightness"
                        reading: row.reading
                        liveInterval: row.audio ? 40 : 80
                        quiet: row.audio && controls.muted
                        from: row.audio ? 0 : 1
                        onCommit: percent => {
                            if (row.audio || root.monitor === controls.energy) controls.setLevel(row.modelData, percent)
                            else root.monitor?.setBrightness(percent)
                        }
                    }
                    QuickLabel {
                        Layout.fillWidth: true
                        visible: row.reading < 0
                        text: row.audio ? "No audio output" : root.monitor?.readingDisplay ? "Reading display…" : "Brightness unavailable"
                        font.pixelSize: Theme.px(13)
                        color: Theme.muted
                    }
                    QuickButton {
                        id: chooseOutput
                        objectName: row.audio ? "quick-more-sound" : "quick-more-display"
                        glyph: row.audio ? "mixer" : "refresh-cw"
                        text: row.audio ? "Select a sound output" : "Refresh brightness"
                        hint: row.audio && controls.audio.outputName ? controls.audio.outputName + " · Sound output" : text
                        opacity: !row.audio && row.reading >= 0 ? 0 : 1
                        enabled: row.audio || (row.reading < 0 && !root.monitor?.readingDisplay)
                        onClicked: row.audio ? root.go("sound",chooseOutput) : root.readMonitor()
                    }
                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        onTapped: event => root.context(row,event.position.x,event.position.y,row.audio ? "sound" : "display","")
                    }
                }
            }
        }
        Rectangle {
            id: footer
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.margins: 1
            height: root.foot
            radius: Math.max(0,root.radius-1)
            color: Qt.rgba(Theme.base.r,Theme.base.g,Theme.base.b,.61)
            Rectangle { width: parent.width; height: 1; color: "#33000000" }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: root.pad-6
                anchors.rightMargin: root.pad-6
                spacing: 5
                AbstractButton {
                    id: status
                    Layout.maximumWidth: parent.width-92
                    implicitWidth: statusLabel.implicitWidth + 45
                    implicitHeight: 34
                    hoverEnabled: true
                    Accessible.name: root.status
                    onClicked: root.go(root.battery ? "saver" : "wifi",status)
                    background: Rectangle { radius: 5; color: status.hovered || status.visualFocus ? Theme.hover : "transparent" }
                    contentItem: RowLayout {
                        spacing: 7
                        Icon { Layout.leftMargin: 7; size: 18; name: root.battery ? "battery" : root.networkIcon }
                        QuickLabel {
                            id: statusLabel
                            Layout.fillWidth: true
                            Layout.rightMargin: 5
                            text: root.status
                            font.pixelSize: Theme.px(13)
                        }
                    }
                }
                Item { Layout.fillWidth: true }
                QuickButton {
                    id: editButton
                    objectName: "quick-edit"
                    glyph: "edit"
                    text: "Edit quick settings"
                    onClicked: root.go("edit",editButton)
                }
                QuickButton {
                    objectName: "quick-settings"
                    glyph: "settings"
                    iconSize: 20
                    text: "All settings"
                    onClicked: desk.openSettings("Personalization")
                }
            }
        }
    }
    Loader {
        id: details
        anchors.fill: parent
        active: !!root.page
        sourceComponent: QuickDetails { panel: root }
    }
    Rectangle {
        id: dragPreview
        visible: root.dragging
        z: 10
        readonly property var entry: visible ? root.catalogue[root.drag.keys[root.drag.index]] : ["",""]
        readonly property point pos: visible ? root.mapFromItem(root.drag.box,root.dragPoint) : Qt.point(0,0)
        width: Math.min(162, root.width)
        height: 42
        x: Math.max(0,Math.min(root.width-width,pos.x-width/2))
        y: Math.max(0,Math.min(root.height-height,pos.y-height/2))
        radius: Math.min(9,Theme.radius)
        color: Theme.panel
        border.color: Theme.tint
        opacity: root.dropIndex < 0 ? .45 : .94
        Icon { x: 11; anchors.verticalCenter: parent.verticalCenter; name: dragPreview.entry[1]; size: 19; color: Theme.tint }
        QuickLabel { x: 40; width: parent.width-47; anchors.verticalCenter: parent.verticalCenter; text: dragPreview.entry[0] }
    }
    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: root.foot + 6
        width: parent.width-28
        height: message.implicitHeight + 20
        radius: 6
        visible: !!message.text
        color: Theme.base
        border.color: Theme.rim
        QuickLabel {
            id: message
            width: parent.width-20
            anchors.centerIn: parent
            text: root.note || controls.message
            font.pixelSize: Theme.px(13)
            wrapMode: Text.Wrap
        }
        TapHandler { onTapped: root.note = "" }
    }
}
