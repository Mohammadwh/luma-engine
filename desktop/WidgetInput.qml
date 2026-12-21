import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

TextField {
    id: field
    Layout.fillWidth: true
    Layout.minimumWidth: 36
    Layout.preferredHeight: Math.max(36, contentHeight+12)
    leftPadding: 11
    rightPadding: 11
    font.family: Theme.fontFamily
    font.pixelSize: Theme.px(14)
    selectByMouse: true
    color: Theme.text
    placeholderTextColor: Theme.muted
    Accessible.name: placeholderText
    maximumLength: 4096
    passwordMaskDelay: 0
    background: Rectangle {
        radius: 7
        color: Theme.panel
        border.color: field.activeFocus ? Theme.tint : Theme.line
    }
}
