pragma ComponentBehavior: Bound
import QtQuick

// Shared workspace geometry for the desktop and the scaled settings preview.
// Coordinates express a fraction of the travel left after subtracting the
// widget size. Positions against an edge stay there after a resize.
Item {
    id: canvasLayer
    property bool editing: false
    // The wallpaper layer is display-only. Only the Settings canvas can
    // receive pointer or keyboard input. Live data follows visibility, not enabled.
    enabled: editing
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
    Repeater {
        model: canvasLayer.visible ? canvasLayer.items : []
        delegate: Item {
            id: tile
            readonly property var resolved: WidgetCatalog.resolved(modelData)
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
            Loader {
                // Drop polling, decoder and animation subscriptions when the
                // desktop is hidden. Reminders and usage tracking stay active.
                enabled: false
                active: !canvasLayer.suspended || tile.resolved.faceId === "water_reminder" || tile.resolved.kind === "screen"
                width: WidgetCatalog.faceWidth(tile.modelData.kind)
                height: canvasLayer.faceHeight(tile.modelData)
                transformOrigin: Item.TopLeft
                scale: canvasLayer.factor(tile.modelData)
                sourceComponent: WidgetFace {
                    spec: tile.modelData
                    preview: canvasLayer.editing
                }
            }
            Rectangle {
                id: outline
                objectName: (canvasLayer.editing ? "widget-selection-" : "widget-desktop-outline-") + tile.index
                anchors.fill: parent
                anchors.margins: -5
                radius: 24
                color: "transparent"
                border.width: tile.highlighted ? 5 : 2
                border.color: tile.highlighted ? Theme.tint : "#bbffffff"
                visible: canvasLayer.editing && (tile.highlighted || touch.containsMouse)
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
                hoverEnabled: enabled
                cursorShape: !enabled ? Qt.ArrowCursor : pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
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
