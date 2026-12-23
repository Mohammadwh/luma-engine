pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A window owns one of these menus. Snapshot the selected item's actions on
// opening so scrolling a list cannot redirect a command to a different row.
Menu {
    id: menu
    objectName: "app-context-menu"
    property var commands: []
    padding: 5
    margins: 6
    width: 246
    height: Math.min(implicitHeight, parent ? parent.height - 12 : implicitHeight)
    background: Rectangle {
        radius: 9
        color: Theme.liquid ? Theme.glass : Theme.panel
        GlassPane {}
        border.color: Theme.rim
    }

    // Rows are [icon, label, callback, optional key hint, optional enabled].
    function showAt(anchor, x, y, rows) {
        const surface = anchor.Window.window.contentItem;
        const point = anchor.mapToItem(surface, x, y);
        commands = rows;
        popup(surface, Math.round(point.x), Math.round(point.y));
    }

    Instantiator {
        model: menu.commands
        onObjectAdded: (index, item) => menu.insertItem(index, item)
        onObjectRemoved: (index, item) => menu.removeItem(item)
        delegate: MenuItem {
            id: command
            required property var modelData
            text: modelData[1]
            enabled: modelData[4] !== false
            opacity: enabled ? 1 : .45
            height: 34
            hoverEnabled: true
            Accessible.name: text
            objectName: "app-menu-" + text
            onTriggered: modelData[2]()
            background: Rectangle {
                radius: 5
                color: command.highlighted ? Theme.hover : "transparent"
            }
            contentItem: RowLayout {
                spacing: 9
                Icon {
                    name: command.modelData[0]
                    color: Theme.panelText
                    size: 17
                    Layout.leftMargin: 5
                }
                Text {
                    text: command.text
                    textFormat: Text.PlainText
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.px(14)
                    color: Theme.panelText
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                Text {
                    visible: !!text
                    text: command.modelData[3] || ""
                    textFormat: Text.PlainText
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.px(12)
                    color: Theme.panelMuted
                    Layout.rightMargin: 6
                }
            }
        }
    }
}
