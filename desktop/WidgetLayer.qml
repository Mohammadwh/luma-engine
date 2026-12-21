pragma ComponentBehavior: Bound
import QtQuick

// Shared workspace geometry for the desktop and the scaled settings preview.
// Coordinates express a fraction of the travel left after subtracting the
// widget size. Positions against an edge stay there after a resize.
Item {
    id: canvasLayer
    property bool editing: false
    property bool suspended: false
    property int selected: -1
    property var items: Theme.options.desktopWidgets || []
    readonly property int edge: Theme.barEdge
    readonly property int bar: Theme.options.barHeight ?? 48
    signal picked(int slot)
    signal moved(int slot, real u, real v)
    anchors.fill: parent
    anchors.leftMargin: 12 + (edge === 2 ? bar : 0)
    anchors.rightMargin: 12 + (edge === 3 ? bar : 0)
    anchors.topMargin: 12 + (edge === 1 ? bar : 0)
    anchors.bottomMargin: 12 + (edge === 0 ? bar : 0)
    function factor(spec) {
        return Math.max(0, Math.min((spec.scale || 100) / 100, width / WidgetCatalog.faceWidth(spec.kind), height / faceHeight(spec)));
    }
    function faceHeight(spec) { return WidgetCatalog.faceHeight(spec.kind) }
    function position(spec) {
        const w = WidgetCatalog.faceWidth(spec.kind) * factor(spec), h = faceHeight(spec) * factor(spec);
        return Qt.rect((width-w)*spec.x, (height-h)*spec.y, w, h);
    }
    // Keep editor windows separate from the delegates. Updating widget
    // preferences can cause the entire repeater to rebuild synchronously.
    property var windows: ({})
    function edit(slot) {
        if (editing || !items[slot]) return
        const existing = windows[slot]
        if (existing) {
            if (existing.visibility === Window.Minimized) existing.showNormal()
            existing.requestActivate()
            return
        }
        const win = actions.createObject(canvasLayer, {slot:slot,original:items[slot]})
        if (!win) return
        windows[slot] = win
        win.closing.connect(function() {
            delete windows[slot]
            win.destroy()
        })
        win.show()
        win.requestActivate()
    }
    function toggleTask(slot, row) {
        if (editing || suspended || !items[slot]) return
        const entries = Array.from(Theme.options.desktopWidgets || [])
        const current = entries[slot]
        if (JSON.stringify(current) !== JSON.stringify(items[slot])) return
        const list = Array.from(current.tasks || [])
        if (!list[row]) return
        list[row] = Object.assign({},list[row],{done:!list[row].done})
        if (windows[slot]) {
            windows[slot].patch({tasks:list})
            return
        }
        entries[slot] = Object.assign({},current,{tasks:list})
        Theme.store?.apply({desktopWidgets:entries})
    }
    Component { id: actions; WidgetActions {} }
    Repeater {
        model: canvasLayer.visible ? canvasLayer.items : []
        delegate: Item {
            id: tile
            readonly property var resolved: WidgetCatalog.resolved(modelData)
            readonly property bool dedicated: resolved.faceId === "water_reminder" ||
                                              resolved.kind === "action" ||
                                              (resolved.kind === "media" && !!resolved.faceId)
            readonly property bool editable: !dedicated && ["text","todo","events","calendar","timer","world","user",
                "controls","media","weather","news","github","image","converter","captures",
                "shape","date","editorial","japanese","day"].includes(resolved.kind)
            enabled: canvasLayer.editing || dedicated || editable
            required property int index
            required property var modelData
            objectName: (canvasLayer.editing ? "widget-preview-" : "widget-desktop-") + index
            readonly property bool highlighted: canvasLayer.editing && canvasLayer.selected === index
            readonly property rect saved: canvasLayer.position(modelData)
            x: touch.dragging ? touch.pos.x : saved.x
            y: touch.dragging ? touch.pos.y : saved.y
            z: highlighted ? 1 : 0
            width: saved.width
            height: saved.height
            MouseArea {
                id: open
                objectName: "widget-open-" + tile.index
                anchors.fill: parent
                enabled: tile.editable && !canvasLayer.editing && !canvasLayer.suspended
                hoverEnabled: enabled
                cursorShape: Qt.PointingHandCursor
                acceptedButtons: Qt.LeftButton
                Accessible.role: Accessible.Button
                Accessible.name: "Open " + (WidgetCatalog.byKey[tile.modelData.kind]?.name || tile.resolved.kind)
                Accessible.onPressAction: if (enabled) canvasLayer.edit(tile.index)
                onClicked: canvasLayer.edit(tile.index)
            }
            Loader {
                // Drop polling, decoder and animation subscriptions when the
                // desktop is hidden. Reminders and usage tracking stay active.
                active: !canvasLayer.suspended || tile.resolved.faceId === "water_reminder" || tile.resolved.kind === "screen"
                width: WidgetCatalog.faceWidth(tile.modelData.kind)
                height: canvasLayer.faceHeight(tile.modelData)
                transformOrigin: Item.TopLeft
                scale: canvasLayer.factor(tile.modelData)
                sourceComponent: WidgetFace {
                    spec: tile.modelData
                    preview: canvasLayer.editing
                    onTaskToggled: row => canvasLayer.toggleTask(tile.index,row)
                }
            }
            Rectangle {
                id: outline
                objectName: canvasLayer.editing ? "widget-selection-" + tile.index : ""
                anchors.fill: parent
                anchors.margins: -5
                radius: 24
                color: "transparent"
                border.width: tile.highlighted ? 5 : 2
                border.color: tile.highlighted ? Theme.tint : "#bbffffff"
                visible: tile.highlighted || touch.containsMouse || (open.enabled && open.containsMouse)
                Repeater {
                    model: tile.highlighted ? 4 : 0
                    Rectangle {
                        required property int index
                        width: 13; height: 13; radius: 6.5
                        x: index % 2 ? outline.width-15 : 2
                        y: index > 1 ? outline.height-15 : 2
                        color: Theme.text
                        border.color: Theme.accent
                        border.width: 2
                    }
                }
            }
            MouseArea {
                id: touch
                property bool dragging: false
                property point offset
                property point pos
                visible: canvasLayer.editing
                enabled: canvasLayer.editing
                anchors.fill: parent
                preventStealing: true
                hoverEnabled: true
                cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                onPressed: m => {
                    offset = Qt.point(m.x,m.y);
                    canvasLayer.picked(tile.index);
                }
                onPositionChanged: m => {
                    if (!pressed) return;
                    const p = mapToItem(canvasLayer,m.x-offset.x,m.y-offset.y);
                    pos = Qt.point(Math.max(0,Math.min(canvasLayer.width-width,p.x)),
                                   Math.max(0,Math.min(canvasLayer.height-height,p.y)));
                    dragging = true;
                }
                onReleased: {
                    if (!dragging) return;
                    dragging = false;
                    canvasLayer.moved(tile.index,canvasLayer.width > width ? pos.x/(canvasLayer.width-width) : tile.modelData.x,
                                canvasLayer.height > height ? pos.y/(canvasLayer.height-height) : tile.modelData.y);
                }
                onCanceled: dragging = false
            }
        }
    }
}
