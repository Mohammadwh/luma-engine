pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

AbstractButton {
    id: button
    property string glyph
    property string hint: text
    property int iconSize: 18
    property bool primary: false
    property bool framed: false
    property bool showLabel: !glyph
    property color ink: primary ? Theme.tintInk : Theme.text
    property bool inactive: false
    implicitWidth: showLabel ? Math.max(46, label.implicitWidth + 28) : 34
    implicitHeight: 34
    activeFocusOnTab: true
    hoverEnabled: true
    Accessible.name: text
    ToolTip.visible: hovered && !!hint && (!showLabel || label.truncated)
    ToolTip.text: hint
    ToolTip.delay: 650
    Keys.onReturnPressed: event => clicked()
    Keys.onEnterPressed: event => clicked()
    opacity: !enabled || inactive ? .52 : 1
    background: Rectangle {
        radius: 5
        color: button.primary ? button.down ? Qt.darker(Theme.tint,1.25) : button.hovered ? Qt.lighter(Theme.tint,1.07) : Theme.tint
              : button.down ? Theme.line : button.hovered ? Theme.hover : button.framed ? (Theme.light ? "#aaffffff" : "#0fffffff") : "transparent"
        border.color: button.visualFocus ? Theme.text : button.framed && !button.primary ? Theme.line : "transparent"
    }
    contentItem: Item {
        Icon {
            visible: !!button.glyph
            name: button.glyph
            size: button.iconSize
            color: button.ink
            anchors.centerIn: parent
        }
        QuickLabel {
            id: label
            visible: button.showLabel
            anchors.centerIn: parent
            width: Math.max(0, parent.width - 10)
            horizontalAlignment: Text.AlignHCenter
            text: button.text
            color: button.ink
        }
    }
}
