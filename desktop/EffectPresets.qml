pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

DesktopWindow {
    id: panel
    required property var provider
    required property var quick
    title: "Luma · EasyEffects"
    iconName: "mixer"
    visible: false
    width: Math.min(440,Screen.width-32)
    height: Math.min(475,Screen.height-48)
    minimumHeight: 330
    property var presets: []
    readonly property bool available: !!quick?.hasTool("effects")
    onVisibleChanged: if (visible) presets=provider?.effectPresets() || []
    ColumnLayout {
        anchors.fill: parent; anchors.margins: 16; spacing: 10
        QuickLabel {
            text: panel.available ? "Local input and output presets" : "Install easyeffects and reopen this window."
            color: Theme.tint; wrapMode: Text.Wrap; Layout.fillWidth: true
        }
        RowLayout {
            QuickButton { enabled: panel.available; text: "Manage"; framed: true; onClicked: panel.quick.openTool("effects") }
            QuickButton { enabled: panel.available; text: "Bypass"; framed: true; onClicked: panel.quick.openTool("effects-toggle") }
            QuickButton { text: "Refresh"; onClicked: panel.presets=panel.provider.effectPresets() }
        }
        QuickLabel {
            visible: panel.available && !panel.presets.length
            Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.muted
            text: "Create or import a preset in EasyEffects, then refresh this list."
        }
        ListView {
            id: list
            Layout.fillWidth: true; Layout.fillHeight: true
            clip: true; spacing: 6
            ScrollBar.vertical: ScrollBar {}
            model: panel.presets
            delegate: RowLayout {
                id: entry
                required property string modelData
                width: list.width-12
                QuickLabel { Layout.fillWidth: true; text: entry.modelData }
                QuickButton { text: "Apply"; primary: true; enabled: panel.available; onClicked: panel.quick.loadEffect(entry.modelData) }
            }
        }
    }
}
