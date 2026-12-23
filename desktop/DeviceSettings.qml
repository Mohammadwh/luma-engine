pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Column {
    id: page
    required property string section
    signal navigate(real offset)
    readonly property var wifi: controls.wireless
    readonly property var blue: controls.blue
    readonly property var sound: controls.audio
    readonly property string tool: section === "Network" ? "network" : section === "Bluetooth" ? "bluetooth" : "audio"
    spacing: 9

    component Card: Rectangle {
        default property alias contents: body.data
        width: parent.width
        implicitHeight: body.implicitHeight + 22
        radius: Math.min(Theme.radius, 8)
        color: "#0cffffff"
        border.color: Theme.line
        Column {
            id: body
            x: 13
            y: 11
            width: Math.max(1, parent.width - 26)
            spacing: 7
        }
    }
    component Heading: QuickLabel {
        width: parent.width
        topPadding: 7
        font.weight: Font.DemiBold
        font.pixelSize: Theme.px(15)
    }
    component Caption: QuickLabel {
        width: parent ? parent.width : 0
        color: Theme.muted
        wrapMode: Text.Wrap
        elide: Text.ElideNone
        font.pixelSize: Theme.px(13)
    }
    component Entry: RowLayout {
        id: row
        property string glyph
        required property string title
        property string description
        property bool highlighted: false
        width: parent.width
        spacing: 11
        Icon {
            visible: row.glyph !== "" && row.width > 275
            name: row.glyph
            color: row.highlighted ? Theme.tint : Theme.text
            size: 20
        }
        Column {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredWidth: 1
            spacing: 3
            QuickLabel {
                width: parent.width
                text: row.title
                font.weight: row.highlighted ? Font.DemiBold : Font.Normal
                wrapMode: Text.Wrap
                elide: Text.ElideNone
            }
            Caption {
                visible: !!row.description
                text: row.description
                color: row.highlighted ? Theme.tint : Theme.muted
            }
        }
    }
    component Toggle: AbstractButton {
        id: control
        required property bool active
        activeFocusOnTab: true
        implicitWidth: 48
        implicitHeight: 34
        opacity: enabled ? 1 : 0.5
        Accessible.name: text
        Accessible.role: Accessible.CheckBox
        Accessible.checked: active
        Keys.onReturnPressed: clicked()
        contentItem: Item {
            Rectangle {
                anchors.centerIn: parent
                width: 42
                height: 22
                radius: 11
                color: control.active ? Theme.tint : control.hovered ? Theme.hover : Theme.base
                border.color: control.visualFocus ? Theme.text : control.active ? Theme.tint : Theme.muted
                Rectangle {
                    x: control.active ? 24 : 4
                    anchors.verticalCenter: parent.verticalCenter
                    width: 14; height: 14; radius: 7
                    color: control.active ? Theme.tintInk : Theme.muted
                    Behavior on x { NumberAnimation { duration: Theme.ms(115) } }
                }
            }
        }
    }
    component AudioLevel: RowLayout {
        id: audioLevel
        property int liveInterval: 0
        required property string label
        required property int reading
        required property bool muted
        property bool microphone: false
        property bool canMute: reading >= 0
        signal toggle()
        signal adjust(int percent)
        width: parent.width
        spacing: 10
        QuickButton {
            text: (audioLevel.muted ? "Unmute " : "Mute ") + audioLevel.label
            glyph: audioLevel.microphone ? (audioLevel.muted ? "mic-off" : "mic")
                  : (audioLevel.muted ? "volume-x" : "volume-2")
            enabled: audioLevel.canMute
            framed: true
            onClicked: audioLevel.toggle()
        }
        QuickSlider {
            id: slider
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Accessible.name: audioLevel.label
            liveInterval: audioLevel.liveInterval
            reading: audioLevel.reading
            quiet: audioLevel.muted
            onCommit: percent => audioLevel.adjust(percent)
        }
        QuickLabel {
            Layout.minimumWidth: Theme.px(45)
            horizontalAlignment: Text.AlignRight
            text: audioLevel.reading < 0 ? "–" : (slider.pressed ? Math.round(slider.value) : audioLevel.reading) + "%"
        }
    }

    Caption {
        visible: !!text
        text: controls.message
        color: Theme.tint
        font.weight: Font.Medium
    }
    Loader {
        width: page.width
        sourceComponent: page.section === "Network" ? network : page.section === "Bluetooth" ? bluetooth :
                         page.section === "Sound" ? audio : null
    }
    RowLayout {
        width: page.width
        QuickButton {
            visible: controls.hasTool(page.tool)
            text: page.tool === "network" ? "Connection manager" : page.tool === "audio" ? "Advanced audio" : "Bluetooth manager"
            framed: true
            Layout.maximumWidth: Math.max(30, page.width - 44)
            onClicked: controls.openTool(page.tool)
        }
        Item { Layout.fillWidth: true }
        QuickButton {
            glyph: "refresh-cw"
            text: "Refresh device status"
            framed: true
            onClicked: controls.refresh()
        }
    }

    Component {
        id: network
        Column {
            id: net
            spacing: 8
            property string expanded
            property string selected
            property string adapter
            property string security
            property bool remember: false
            readonly property var choice: page.wifi.networks.find(n => n.name === selected)
            readonly property bool canScan: page.wifi.enabled && (page.wifi.canScan ?? true)
            readonly property string scanIssue: page.wifi.scanIssue ?? ""
            function closeEditor() {
                password.clear()
                selected = ""
                remember = false
            }
            function choose(item) {
                closeEditor()
                adapter = page.wifi.adapterId
                security = item.security
                selected = item.name
                if (item.secure) password.forceActiveFocus()
                else connectButton.forceActiveFocus()
                Qt.callLater(() => {
                    if (net.selected) page.navigate(editor.mapToItem(page, 0, 0).y)
                })
            }
            Connections {
                target: page.wifi
                function onChanged() {
                    if (!net.selected) return
                    const item = page.wifi.networks.find(n => n.name === net.selected)
                    if (net.adapter !== page.wifi.adapterId || !item || item.security !== net.security || item.connected || item.saved)
                        net.closeEditor()
                }
            }

            Card {
                Entry {
                    glyph: page.wifi.enabled ? "wifi" : "wifi-off"
                    title: "Wi-Fi"
                    description: page.wifi.ssid || (!page.wifi.available ? "Unavailable" : page.wifi.enabled ? "On" : "Off")
                    highlighted: page.wifi.enabled
                    Toggle {
                        text: "Wi-Fi"
                        enabled: page.wifi.available && !page.wifi.busy
                        active: page.wifi.enabled
                        onClicked: page.wifi.toggle()
                    }
                }
                Repeater {
                    model: page.wifi.adapters
                    delegate: Entry {
                        required property var modelData
                        title: modelData.name
                        highlighted: page.wifi.adapterId === modelData.id
                        description: modelData.connected ? "Connected" : ""
                        QuickButton {
                            visible: page.wifi.adapters.length > 1
                            text: parent.highlighted ? "Selected" : "Use adapter"
                            framed: true
                            enabled: !parent.highlighted && !page.wifi.busy && (parent.modelData.enabled ?? true)
                            onClicked: page.wifi.selectAdapter(parent.modelData.id)
                        }
                    }
                }
                Caption {
                    visible: !page.wifi.enabled && !!text
                    text: net.scanIssue
                    color: Theme.tint
                }
            }
            Card {
                visible: controls.airplaneAvailable
                Entry {
                    title: "Airplane mode"
                    description: "Turn off wireless radios"
                    glyph: "airplane"
                    Toggle {
                        text: "Airplane mode"
                        active: controls.airplane
                        enabled: !controls.busy
                        onClicked: controls.toggle("airplane")
                    }
                }
            }
            Heading { text: "Network adapters" }
            Caption { visible: !page.wifi.links.length; text: "No Ethernet or Wi-Fi devices reported by NetworkManager." }
            Repeater {
                model: page.wifi.links
                delegate: Card {
                    id: link
                    required property var modelData
                    readonly property bool expanded: net.expanded === modelData.id
                    readonly property bool wireless: modelData.type === "Wi-Fi"
                    Entry {
                        glyph: !link.wireless ? "ethernet" : link.modelData.enabled ? "wifi" : "wifi-off"
                        title: link.modelData.type + "  ·  " + link.modelData.id
                        description: [link.modelData.status || (link.modelData.connected ? "Connected" : "Disconnected"),
                                      link.modelData.primary ? "Primary connection" : "",
                                      link.modelData.connected && link.modelData.speed ? link.modelData.speed + " Mbps" : ""].filter(Boolean).join("  ·  ")
                        highlighted: link.modelData.connected
                        Toggle {
                            objectName: "network-toggle-" + link.modelData.id
                            text: link.modelData.type + " adapter " + link.modelData.id
                            active: !!link.modelData.enabled
                            enabled: !!link.modelData.canToggle && !page.wifi.busy
                            onClicked: page.wifi.setAdapterEnabled(link.modelData.id, !active)
                        }
                        QuickButton {
                            glyph: link.expanded ? "chevron-down" : "chevron-right"
                            text: "Properties of " + link.modelData.id
                            onClicked: net.expanded = link.expanded ? "" : link.modelData.id
                        }
                    }
                    Repeater {
                        model: link.expanded ? [["IPv4", "ipv4"], ["IPv6", "ipv6"], ["Gateway", "gateway"],
                                               ["DNS servers", "dns"], ["Driver", "driver"], ["MTU", "mtu"]] : []
                        delegate: Caption {
                            required property var modelData
                            visible: !!link.modelData[modelData[1]]
                            text: modelData[0] + "    " + (link.modelData[modelData[1]] || "")
                        }
                    }
                }
            }

            Entry {
                visible: page.wifi.enabled
                title: "Available networks"
                description: page.wifi.scanning ? "Scanning…" : page.wifi.busy ? "Updating connection…" : page.wifi.adapterId
                QuickButton {
                    objectName: "network-scan"
                    text: "Scan"
                    primary: true
                    enabled: net.canScan && !page.wifi.busy && !page.wifi.scanning
                    onClicked: page.wifi.scan()
                }
            }
            Caption {
                visible: page.wifi.enabled && !!text
                text: net.scanIssue
                color: Theme.tint
            }
            Caption {
                visible: net.canScan && !net.scanIssue && !page.wifi.networks.length && !page.wifi.scanning && !page.wifi.busy
                text: "No networks found. Make sure the hotspot is broadcasting on a band supported by this adapter, then scan again."
            }
            // Keep the editor outside the renewing device model so updates cannot interrupt typing.
            Card {
                id: editor
                visible: !!net.selected
                Heading { text: net.selected }
                TextField {
                    id: password
                    width: parent.width
                    visible: !!net.choice && net.choice.secure
                    placeholderText: "Network password"
                    Accessible.name: placeholderText
                    placeholderTextColor: Theme.muted
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.px(14)
                    echoMode: TextInput.Password
                    maximumLength: 64
                    inputMethodHints: Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
                    padding: 10
                    color: Theme.text
                    selectionColor: Theme.selection
                    selectedTextColor: Theme.text
                    background: Rectangle {
                        radius: 5
                        color: Theme.base
                        border.color: password.activeFocus ? Theme.tint : Theme.line
                    }
                    onAccepted: if (connectButton.enabled) connectButton.clicked()
                    Keys.onEscapePressed: net.closeEditor()
                }
                Entry {
                    title: "Save and connect automatically"
                    Toggle {
                        text: "Save and connect automatically"
                        active: net.remember
                        onClicked: net.remember = !net.remember
                    }
                }
                RowLayout {
                    width: parent.width
                    Item { Layout.fillWidth: true }
                    QuickButton { text: "Cancel"; framed: true; onClicked: net.closeEditor() }
                    QuickButton {
                        id: connectButton
                        text: "Connect"
                        primary: true
                        enabled: !page.wifi.busy && !!net.choice && (!net.choice.secure || password.length > 0)
                        onClicked: {
                            page.wifi.join(net.selected, password.text, net.remember)
                            net.closeEditor()
                        }
                    }
                }
            }
            Repeater {
                model: page.wifi.networks
                delegate: Card {
                    id: hotspot
                    required property var modelData
                    readonly property bool advanced: !!modelData.enterprise && !modelData.saved && !modelData.connected
                    Entry {
                        title: hotspot.modelData.name
                        glyph: hotspot.modelData.signal > 65 ? "wifi" : hotspot.modelData.signal > 35 ? "wifi-mid" : "wifi-low"
                        description: [hotspot.modelData.connected ? "Connected" : hotspot.modelData.saved ? "Saved" : "",
                                      hotspot.modelData.security, hotspot.modelData.signal + "%",
                                      hotspot.modelData.frequency ? hotspot.modelData.frequency + " MHz" : ""].filter(Boolean).join("  ·  ")
                        highlighted: hotspot.modelData.connected
                        QuickButton {
                            text: hotspot.modelData.connected ? "Disconnect" : hotspot.advanced ? "Manage" : "Connect"
                            framed: true
                            enabled: !page.wifi.busy && (!hotspot.advanced || controls.hasTool("network"))
                            onClicked: {
                                const item = hotspot.modelData
                                if (hotspot.advanced) controls.openTool("network")
                                else if (item.connected) page.wifi.disconnectWifi()
                                else if (item.saved) page.wifi.join(item.name, "", false)
                                else net.choose(item)
                            }
                        }
                    }
                }
            }
        }
    }
    Component {
        id: bluetooth
        Column {
            spacing: 8
            Component.onDestruction: if (page.blue) page.blue.stopScan()
            Card {
                Entry {
                    glyph: "bluetooth"
                    title: "Bluetooth"
                    description: !page.blue.available ? "No Bluetooth adapter available" :
                                 page.blue.enabled ? (page.blue.connectedName || "On") : "Off"
                    highlighted: page.blue.enabled
                    Toggle {
                        text: "Bluetooth"
                        active: page.blue.enabled
                        enabled: page.blue.available && !page.blue.busy && !controls.airplane
                        onClicked: page.blue.toggle()
                    }
                }
            }
            Entry {
                visible: page.blue.enabled
                title: page.blue.scanning ? "Searching for devices…" : "Devices"
                description: page.blue.busy ? "Updating Bluetooth…" : "Set your device to pairing mode to discover it."
                QuickButton {
                    text: page.blue.scanning ? "Stop" : "Add device"
                    primary: true
                    enabled: !page.blue.busy || page.blue.scanning
                    onClicked: page.blue.scanning ? page.blue.stopScan() : page.blue.scan()
                }
            }
            Caption {
                visible: page.blue.enabled && !page.blue.devices.length && !page.blue.scanning
                text: "No devices found. Select Add device to start a scan."
            }
            Repeater {
                model: page.blue.enabled ? page.blue.devices : []
                delegate: Card {
                    id: device
                    required property var modelData
                    Entry {
                        title: device.modelData.name
                        glyph: device.modelData.icon
                        highlighted: device.modelData.connected
                        description: (device.modelData.connected ? "Connected" : device.modelData.paired ? "Paired" : "Nearby")
                                     + (device.modelData.battery >= 0 ? "  ·  Battery " + device.modelData.battery + "%" : "")
                        QuickButton {
                            text: device.modelData.connected ? "Disconnect" : device.modelData.paired ? "Connect" : "Pair"
                            framed: true
                            enabled: !page.blue.busy
                            onClicked: device.modelData.connected ? page.blue.disconnectDevice(device.modelData.id)
                                                                   : page.blue.connectDevice(device.modelData.id)
                        }
                    }
                }
            }
        }
    }
    Component {
        id: audio
        Column {
            spacing: 9
            Heading { text: "Output" }
            Card {
                AudioLevel {
                    label: "Output volume"
                    reading: controls.volume
                    muted: controls.muted
                    onToggle: controls.toggle("muted")
                    liveInterval: 40
                    onAdjust: percent => controls.setLevel("volume", percent)
                }
                Caption {
                    visible: controls.volume < 0
                    text: "System volume is unavailable. Check the PipeWire session and wpctl."
                }
                AudioDevices { input: false }
            }
            Heading { text: "Input" }
            Card {
                AudioLevel {
                    label: "Microphone"
                    microphone: true
                    reading: page.sound.inputVolume
                    muted: page.sound.micMuted
                    canMute: page.sound.micAvailable
                    enabled: !page.sound.busy
                    onToggle: page.sound.toggleMic()
                    onAdjust: percent => page.sound.setInputVolume(percent)
                }
                AudioDevices { input: true }
            }
            Heading { text: "Volume mixer" }
            Caption { visible: !page.sound.streams.length; text: "Apps appear here when they play audio." }
            Repeater {
                model: page.sound.streams
                delegate: Card {
                    id: stream
                    required property var modelData
                    QuickLabel { width: parent.width; text: stream.modelData.name }
                    AudioLevel {
                        label: stream.modelData.name
                        reading: stream.modelData.volume
                        muted: stream.modelData.muted
                        enabled: !page.sound.busy
                        onToggle: page.sound.toggleStreamMute(stream.modelData.id)
                        onAdjust: percent => page.sound.setStreamVolume(stream.modelData.id, percent)
                    }
                }
            }
        }
    }
    component AudioDevices: Column {
        id: devices
        required property bool input
        width: parent.width
        spacing: 7
        Caption {
            visible: choices.count === 0
            text: "No " + (devices.input ? "input" : "output") + " devices found. Check the device and PulseAudio compatibility service."
        }
        Repeater {
            id: choices
            model: devices.input ? page.sound.inputs : page.sound.outputs
            delegate: Entry {
                id: device
                required property var modelData
                title: modelData.name
                glyph: modelData.icon
                highlighted: modelData.active
                QuickButton {
                    text: device.modelData.active ? "Default" : "Set default"
                    framed: true
                    enabled: !page.sound.busy && !device.modelData.active
                    onClicked: devices.input ? page.sound.selectInput(device.modelData.id) : page.sound.selectOutput(device.modelData.id)
                }
            }
        }
    }
}
