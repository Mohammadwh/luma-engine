pragma ComponentBehavior: Bound
import QtQuick

// Shared workspace geometry for the desktop and the scaled settings preview.
// Coordinates express a fraction of the travel left after subtracting the
// widget size. Positions against an edge stay there after a resize.
Item {
    id: layer
    property bool editing: false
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
        model: layer.visible ? layer.items : []
        delegate: Item {
            id: tile
            enabled: layer.editing || ["action","media"].includes(WidgetCatalog.byKey[modelData.kind]?.base)
            required property int index
            required property var modelData
            objectName: (layer.editing ? "widget-preview-" : "widget-desktop-") + index
            readonly property bool highlighted: layer.editing && layer.selected === index
            readonly property rect saved: layer.position(modelData)
            x: touch.dragging ? touch.pos.x : saved.x
            y: touch.dragging ? touch.pos.y : saved.y
            z: highlighted ? 1 : 0
            width: saved.width
            height: saved.height
            WidgetFace {
                width: WidgetCatalog.faceWidth(tile.modelData.kind)
                height: layer.faceHeight(tile.modelData)
                transformOrigin: Item.TopLeft
                scale: layer.factor(tile.modelData)
                spec: tile.modelData
                preview: layer.editing
            }
            Rectangle {
                id: outline
                objectName: layer.editing ? "widget-selection-" + tile.index : ""
                anchors.fill: parent
                anchors.margins: -5
                radius: 24
                color: "transparent"
                border.width: tile.highlighted ? 5 : 2
                border.color: tile.highlighted ? Theme.tint : "#bbffffff"
                visible: tile.highlighted || touch.containsMouse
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
                visible: layer.editing
                enabled: layer.editing
                anchors.fill: parent
                preventStealing: true
                hoverEnabled: true
                cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                onPressed: m => {
                    offset = Qt.point(m.x,m.y);
                    layer.picked(tile.index);
                }
                onPositionChanged: m => {
                    if (!pressed) return;
                    const p = mapToItem(layer,m.x-offset.x,m.y-offset.y);
                    pos = Qt.point(Math.max(0,Math.min(layer.width-width,p.x)),
                                   Math.max(0,Math.min(layer.height-height,p.y)));
                    dragging = true;
                }
                onReleased: {
                    if (!dragging) return;
                    dragging = false;
                    layer.moved(tile.index,layer.width > width ? pos.x/(layer.width-width) : tile.modelData.x,
                                layer.height > height ? pos.y/(layer.height-height) : tile.modelData.y);
                }
                onCanceled: dragging = false
            }
        }
    }
}
