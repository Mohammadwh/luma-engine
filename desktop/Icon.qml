pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: icon
    property string name: ""
    // Color artwork is optional. Keep the line glyph for high contrast and Luma Original.
    property string artwork: ""
    property real size: 18
    property color color: Theme.text
    property real stroke: 1.65
    property int pack: Theme.iconPack
    implicitWidth: size
    implicitHeight: size

    Image {
        id: art
        anchors.fill: parent
        source: icon.artwork && !Theme.contrast ? icon.artwork : Theme.glyph(icon.name, icon.pack, icon.color)
        sourceSize: Qt.size(Math.ceil(width * Screen.devicePixelRatio), Math.ceil(height * Screen.devicePixelRatio))
        fillMode: Image.PreserveAspectFit
    }
    Loader {
        anchors.fill: parent
        active: !art.source.toString() || art.status === Image.Error
        sourceComponent: LumaGlyph {
            name: icon.name
            size: icon.size
            color: icon.color
            stroke: icon.stroke
        }
    }
}
