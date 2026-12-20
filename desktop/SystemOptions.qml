pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Column {
    id: options
    required property var spec
    signal patch(var changes)
    spacing: 6
    readonly property string kind: spec?.kind || ""
    readonly property var quick: typeof controls !== "undefined" ? controls : null
    readonly property var provider: typeof widgetData !== "undefined" ? widgetData : null
    readonly property bool anonymous: typeof lumaSession !== "undefined" && lumaSession.anonymous
    RowLayout {
        width: parent.width
        visible: options.kind === "world"
        QuickLabel { text: "Time zone"; Layout.preferredWidth: 80 }
        PreferenceSelect {
            objectName: "widget-world-zone"
            Accessible.name: "World clock time zone"
            Layout.fillWidth: true
            Layout.minimumWidth: 50
            model: options.provider?.zones || ["UTC","Asia/Tehran"]
            currentIndex: Math.max(0,model.indexOf(options.spec?.text || "Asia/Tehran"))
            onActivated: index => options.patch({text:model[index]})
        }
    }
    TextField {
        id: nickname
        visible: options.kind === "user"
        objectName: "widget-user-label"
        Accessible.name: "Name on the user card"
        width: parent.width; height: 38
        placeholderText: options.anonymous ? "Name hidden in Privacy" : "Optional nickname on this widget"
        text: visible && !options.anonymous ? options.spec?.text || "" : ""
        enabled: !options.anonymous
        maximumLength: 64
        selectByMouse: true
        color: Theme.text
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        placeholderTextColor: Theme.muted
        background: Rectangle {
            radius: 7
            color: Theme.panel
            border.color: nickname.activeFocus ? Theme.tint : Theme.line
        }
        onEditingFinished: if (visible && enabled && options.spec && text !== options.spec.text)
            options.patch({text:text.trim()})
    }
    RowLayout {
        width: parent.width
        visible: options.kind === "controls"
        QuickButton {
            objectName: "widget-toggle-mute"
            glyph: options.quick?.muted ? "volume-x" : "volume-2"
            text: options.quick?.muted ? "Unmute" : "Mute"
            enabled: options.quick?.volume >= 0 && !options.quick?.busy
            onClicked: options.quick.toggle("muted")
        }
        QuickSlider {
            objectName: "widget-volume"
            liveInterval: 40
            Accessible.name: "Volume"
            Layout.fillWidth: true
            Layout.minimumWidth: 80
            reading: options.quick?.volume ?? -1
            enabled: reading >= 0 && !options.quick?.busy
            quiet: !!options.quick?.muted
            onCommit: percent => options.quick.setLevel("volume",percent)
        }
        QuickLabel {
            text: options.quick?.volume >= 0 ? options.quick.volume+"%" : "No audio output"
        }
    }
    GridLayout {
        visible: options.kind === "controls" && options.spec?.design !== "nothing"
        columns: width < Theme.px(500) ? 2 : 3
        width: parent.width
        Repeater {
            model: [
                ["wifi","Wi-Fi",options.quick?.wifi,options.quick?.wifiAvailable],
                ["bluetooth","Bluetooth",options.quick?.bluetooth,options.quick?.bluetoothAvailable],
                ["focus","Focus",options.quick?.focus,options.quick?.focusAvailable]
            ]
            QuickButton {
                required property var modelData
                objectName: "widget-control-" + modelData[0]
                text: modelData[1]
                Layout.fillWidth: true
                Layout.preferredWidth: 110
                Layout.minimumWidth: 55
                primary: !!modelData[2] && !!modelData[3]
                framed: true
                Accessible.checkable: true
                Accessible.checked: primary
                enabled: !!modelData[3] && !options.quick?.busy
                onClicked: options.quick.toggle(modelData[0])
            }
        }
    }
    QuickLabel {
        visible: options.kind === "controls"
        width: parent.width
        color: Theme.muted
        wrapMode: Text.Wrap
        text: options.quick?.message || "Change system controls here. The desktop card shows their status."
    }
    QuickLabel {
        visible: options.kind === "screen"
        width: parent.width
        color: Theme.muted
        wrapMode: Text.Wrap
        text: "Counts time with this widget on the desktop since sign-in. Sleep and reported idle or locked periods are excluded."
    }
}
