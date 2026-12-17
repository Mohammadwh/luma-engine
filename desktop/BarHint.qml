pragma ComponentBehavior: Bound
import QtQuick

Rectangle {
    id: hint
    required property string label
    implicitWidth: Math.min(400, Math.ceil(text.implicitWidth) + 24)
    implicitHeight: Math.ceil(text.implicitHeight) + 15
    radius: Math.min(9, Theme.radius)
    color: Theme.panel
    border.color: Theme.rim
    Text {
        id: text
        anchors.centerIn: parent
        width: Math.max(0, parent.width - 24)
        text: hint.label
        textFormat: Text.PlainText
        elide: Text.ElideRight
        maximumLineCount: 1
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        color: Theme.text
    }
}
