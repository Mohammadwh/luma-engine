pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Column {
    id: editor
    objectName: "appearance-quickTiles"
    spacing: 9
    readonly property var tiles: (Theme.options.quickTiles || "wifi,bluetooth,airplane,saver,focus,access").split(",")
    readonly property var names: ({
        wifi:["Wi-Fi","wifi"], bluetooth:["Bluetooth","bluetooth"], airplane:["Airplane mode","airplane"],
        saver:["Energy saver","saver"], focus:["Do not disturb","moon"], access:["Accessibility","access"],
        game:["Game Mode","gamepad"], mic:["Microphone","mic"], sound:["Sound output","headphones"], display:["Display","monitor"]
    })
    property string selected: "wifi"
    readonly property int index: tiles.indexOf(selected)
    function save(list) { Theme.store.apply({quickTiles:list.join(",")}) }
    function move(step) {
        const pos = index + step;
        if (index < 0 || pos < 0 || pos >= tiles.length) return;
        const next = tiles.slice();
        next.splice(pos,0,next.splice(index,1)[0]);
        save(next);
    }
    QuickLabel { text: "Quick settings"; font.weight: Font.DemiBold; font.pixelSize: Theme.px(16) }
    QuickLabel {
        width: parent.width; wrapMode: Text.Wrap; color: Theme.muted
        text: "Select a tile to move or hide it. You can also drag tiles directly in the quick settings panel."
    }
    Rectangle {
        width: parent.width; height: grid.height + 26
        radius: 11; border.color: Theme.line
        color: Qt.alpha(Theme.panel,.85)
        Grid {
            id: grid
            anchors.centerIn: parent
            width: parent.width - 26
            columns: Math.min(Math.max(2,Math.floor(width/85)),(Theme.options.quickColumns ?? 1)+2)
            spacing: 8
            Repeater {
                model: editor.tiles
                Rectangle {
                    id: tile
                    required property string modelData
                    readonly property bool chosen: editor.selected === modelData
                    width: Math.floor((grid.width - (grid.columns-1)*grid.spacing)/grid.columns)
                    height: Theme.options.quickLabels === false ? 44 : 64
                    radius: Theme.options.quickRadius ?? 6
                    color: chosen ? Qt.alpha(Theme.tint,.2) : "#0fffffff"
                    border.color: chosen ? Theme.tint : Theme.line
                    QuickButton {
                        objectName: "editor-tile-" + tile.modelData
                        anchors.fill: parent
                        text: editor.names[tile.modelData]?.[0] || ""
                        onClicked: editor.selected = tile.modelData
                        contentItem: Column {
                            spacing: 4
                            topPadding: (tile.height-childrenRect.height)/2
                            Icon {
                                anchors.horizontalCenter: parent.horizontalCenter
                                name: editor.names[tile.modelData]?.[1] || "grid"; size: Theme.options.quickIconSize ?? 21
                                color: tile.chosen ? Theme.tint : Theme.text
                            }
                            QuickLabel {
                                width: parent.width; horizontalAlignment: Text.AlignHCenter
                                visible: Theme.options.quickLabels !== false
                                text: editor.names[tile.modelData]?.[0] || ""; font.pixelSize: Theme.px(12)
                            }
                        }
                    }
                }
            }
        }
    }
    RowLayout {
        width: parent.width
        QuickLabel { Layout.fillWidth: true; Layout.minimumWidth: 0; text: editor.index < 0 ? "Choose a tile" : editor.names[editor.selected][0] }
        QuickButton { text: "Earlier"; framed: true; enabled: editor.index > 0; onClicked: editor.move(-1) }
        QuickButton { text: "Later"; framed: true; enabled: editor.index >= 0 && editor.index < editor.tiles.length-1; onClicked: editor.move(1) }
        QuickButton {
            text: "Hide"; enabled: editor.index >= 0 && editor.tiles.length > 1; framed: true
            onClicked: editor.save(editor.tiles.filter(key => key !== editor.selected))
        }
    }
    Flow {
        width: parent.width; spacing: 6
        Repeater {
            model: Object.keys(editor.names).filter(key => !editor.tiles.includes(key))
            QuickButton {
                required property string modelData
                text: "+  " + editor.names[modelData][0]; framed: true
                onClicked: { editor.selected = modelData; editor.save(editor.tiles.concat([modelData])) }
            }
        }
    }
}
