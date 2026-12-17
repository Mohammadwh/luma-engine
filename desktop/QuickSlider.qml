pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

Slider {
    id: level
    required property int reading
    property bool quiet: false
    property string unit: "%"
    signal commit(int percent)
    from: 0
    to: 100
    stepSize: 1
    snapMode: Slider.SnapAlways
    padding: 0
    implicitHeight: 34
    hoverEnabled: true
    wheelEnabled: true
    enabled: reading >= 0
    activeFocusOnTab: true
    // Avoid fighting the pointer while a device reports the previous value.
    property bool dirty: false
    function sync() { if (!pressed && !dirty) value = Math.max(from, reading) }
    function submit() {
        if (!dirty) return;
        delayed.stop();
        dirty = false;
        commit(Math.round(value));
        reconcile.restart();
    }
    Component.onCompleted: sync()
    onReadingChanged: sync()
    onMoved: {
        dirty = true;
        if (!pressed) delayed.restart();
    }
    onPressedChanged: if (!pressed) submit()
    Timer { id: delayed; interval: 90; onTriggered: level.submit() }
    Timer { id: reconcile; interval: 4200; onTriggered: level.sync() }
    ToolTip.visible: enabled && (pressed || hovered || visualFocus)
    ToolTip.text: Math.round(value) + unit
    ToolTip.delay: pressed || visualFocus ? 0 : 300
    opacity: enabled ? 1 : .4
    background: Rectangle {
        x: 10
        y: (level.height - height) / 2
        width: Math.max(1, level.width - 20)
        height: 4
        radius: 2
        color: "#88c8c7cc"
        Rectangle {
            width: parent.width * level.visualPosition
            height: 4
            radius: 2
            color: level.quiet ? Theme.muted : Theme.tint
        }
    }
    handle: Rectangle {
        x: Math.round(level.visualPosition * (level.width - width))
        y: Math.round((level.height - height) / 2)
        width: 20
        height: width
        radius: 10
        color: Qt.lighter(Theme.panel, 1.35)
        border.color: level.visualFocus ? Theme.text : "#60d1d1dd"
        Rectangle {
            anchors.centerIn: parent
            width: level.pressed ? 9 : level.hovered ? 15 : 12
            height: width
            radius: 8
            color: level.quiet ? Theme.muted : Theme.tint
            Behavior on width { NumberAnimation { duration: Theme.ms(95) } }
        }
    }
}
