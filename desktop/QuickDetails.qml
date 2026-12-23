pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: view
    required property var panel
    readonly property string page: panel.page
    readonly property bool wifi: page === "wifi"
    readonly property bool blue: page === "bluetooth"
    readonly property bool editing: page === "edit"
    readonly property bool radioOn: wifi ? controls.wifi : controls.bluetooth
    readonly property bool working: wifi ? controls.wireless.busy : controls.blue.busy
    readonly property bool scanning: wifi ? controls.wireless.scanning : controls.blue.scanning
    readonly property string heading: ({"wifi":"Wi-Fi","bluetooth":"Bluetooth","saver":"Power mode","access":"Accessibility","sound":"Sound output","edit":"Edit quick settings"})[page] || ""
    readonly property string section: panel.catalogue[page]?.[2] || "Personalization"
    readonly property string tool: panel.catalogue[page]?.[3] || ""
    property var draft: panel.tiles.slice()
    onDraftChanged: panel.resetDrag()
    property var network: null
    readonly property var adapters: wifi ? controls.wireless.adapters ?? [] : []
    readonly property string adapterId: wifi ? controls.wireless.adapterId ?? "" : ""
    readonly property string scanIssue: wifi ? controls.wireless.scanIssue ?? "" : ""
    readonly property bool canScan: wifi && radioOn && (controls.wireless.canScan ?? true)
    onAdapterIdChanged: if (network) network = null
    function focusBack() { goBack.forceActiveFocus(Qt.OtherFocusReason) }
    function cancelSelection() {
        if (!network) return false;
        network = null;
        focusBack();
        return true;
    }
    function reorder(from, to) {
        const next = draft.slice();
        next.splice(to,0,next.splice(from,1)[0]);
        draft = next;
    }
    function pin(key) {
        const next = draft.slice();
        const i = next.indexOf(key);
        if (i < 0) next.push(key);
        else if (next.length > 1) next.splice(i,1);
        else return panel.explain("Keep at least one quick setting");
        draft = next;
    }
    function reveal(item) {
        const top = item.mapToItem(scroll.contentItem,0,0).y;
        scroll.contentY = Math.max(0, Math.min(top,Math.max(scroll.contentY, top+item.height-scroll.height)));
    }
    onRadioOnChanged: if (!radioOn && network) network = null
    onNetworkChanged: scroll.contentY = 0
    Component.onCompleted: if (Theme.animations) appear.start()
    ParallelAnimation {
        id: appear
        NumberAnimation { target: view; property: "opacity"; from: .55; to: 1; duration: Theme.ms(110) }
        NumberAnimation { target: offset; property: "x"; from: 22; to: 0; duration: Theme.ms(145); easing.type: Easing.OutCubic }
    }
    transform: Translate { id: offset }

    component Entry: AbstractButton {
        id: row
        property string glyph
        property string caption
        property bool selected: false
        property string tail
        width: parent.width
        implicitHeight: caption ? 59 : 45
        hoverEnabled: true
        Accessible.name: text + (caption ? " " + caption : "")
        Accessible.checked: selected
        onActiveFocusChanged: if (activeFocus) view.reveal(row)
        Keys.onReturnPressed: clicked()
        background: Rectangle {
            radius: 5
            color: row.down ? Theme.line : row.hovered ? Theme.hover : row.selected ? "#11ffffff" : "transparent"
            border.color: row.visualFocus ? Theme.text : "transparent"
            Rectangle { visible: row.selected; radius: 2; width: 3; height: 19; color: Theme.tint; anchors.verticalCenter: parent.verticalCenter }
        }
        contentItem: RowLayout {
            spacing: 13
            Icon { Layout.leftMargin: 13; size: 21; name: row.glyph; color: row.selected ? Theme.tint : Theme.panelText }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 1
                QuickLabel { Layout.fillWidth: true; text: row.text }
                QuickLabel { Layout.fillWidth: true; visible: !!text; text: row.caption; font.pixelSize: Theme.px(12); color: Theme.panelMuted }
            }
            Icon {
                Layout.rightMargin: 12
                size: 17
                visible: !!row.tail || row.selected
                name: row.tail || "check"
                color: row.selected ? Theme.tint : Theme.panelText
            }
        }
    }
    component Subhead: QuickLabel {
        width: parent.width
        height: 34
        leftPadding: 12
        font.weight: Font.DemiBold
        font.pixelSize: Theme.px(13)
        color: Theme.muted
    }
    component Hint: QuickLabel {
        width: parent.width
        padding: 15
        color: Theme.muted
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
    }
    component Flip: QuickButton {
        id: toggle
        required property bool switched
        implicitWidth: 44
        showLabel: false
        Accessible.role: Accessible.CheckBox
        Accessible.checked: switched
        background: Rectangle {
            width: 41
            radius: 10
            height: 20
            anchors.centerIn: parent
            color: toggle.switched ? Theme.tint : toggle.hovered ? Theme.hover : "transparent"
            border.color: toggle.visualFocus ? Theme.text : toggle.switched ? Theme.tint : Theme.muted
            Rectangle {
                x: toggle.switched ? 25 : 4
                width: 12
                height: 12
                radius: 6
                y: 4
                color: toggle.switched ? Theme.tintInk : Theme.panelMuted
                Behavior on x { NumberAnimation { duration: Theme.ms(110) } }
            }
        }
    }
    RowLayout {
        id: header
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 13
        height: panel.compact ? 46 : 54
        spacing: 7
        QuickButton {
            id: goBack
            objectName: "quick-back"
            glyph: "arrow-left"
            text: "Back"
            onClicked: if (!view.cancelSelection()) panel.back()
        }
        QuickLabel {
            Layout.fillWidth: true
            text: view.heading
            font.weight: Font.DemiBold
            font.pixelSize: Theme.px(16)
        }
        QuickButton {
            visible: (view.blue || view.wifi) && !view.network
            objectName: "quick-rescan"
            enabled: !view.working && (view.wifi ? view.canScan && !view.scanning : view.radioOn)
            glyph: view.blue && view.scanning ? "x" : "refresh-cw"
            text: view.wifi ? "Refresh networks" : view.scanning ? "Stop discovery" : "Find Bluetooth devices"
            onClicked: {
                if (view.wifi) controls.wireless.scan();
                else if (view.scanning) controls.blue.stopScan();
                else controls.blue.scan();
            }
        }
        Flip {
            visible: view.blue || view.wifi
            enabled: (view.wifi ? controls.wifiAvailable : controls.bluetoothAvailable) && !view.working
            text: view.heading
            switched: view.radioOn
            onClicked: controls.toggle(view.page)
        }
    }
    Rectangle {
        y: header.height
        width: parent.width-2
        x: 1
        height: 1
        color: Theme.line
        clip: true
        Rectangle {
            visible: (view.blue || view.wifi) && (view.scanning || view.working)
            width: parent.width*.4
            height: 1
            color: Theme.tint
            NumberAnimation on x {
                running: parent.visible && Theme.animations
                loops: Animation.Infinite
                from: -view.width*.4
                to: view.width
                duration: Theme.ms(1050)
            }
        }
    }
    Flickable {
        id: scroll
        SmoothWheel { view: scroll }
        interactive: !panel.tilePressed
        anchors.top: header.bottom
        anchors.bottom: footer.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: 9
        anchors.rightMargin: 9
        anchors.topMargin: 5
        anchors.bottomMargin: 5
        clip: true
        contentHeight: body.implicitHeight
        contentWidth: width
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        Loader {
            id: body
            width: parent.width
            sourceComponent: view.wifi ? (view.network ? connection : wifiPage) : view.blue ? bluetoothPage
                : view.page === "sound" ? soundPage : view.page === "saver" ? powerPage : view.editing ? editorPage : accessPage
        }
    }
    Item {
        id: footer
        height: panel.foot
        anchors.bottom: parent.bottom
        width: parent.width
        Rectangle { x: 1; width: parent.width-2; height: 1; color: Theme.line }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 14
            QuickButton {
                Layout.maximumWidth: footer.width - 100
                ink: Theme.tint
                text: view.editing ? "Reset" : view.wifi ? "Network settings" : view.blue ? "Bluetooth settings" : view.section + " settings"
                onClicked: {
                    if (view.editing) view.draft = ["wifi","bluetooth","airplane","saver","focus","access"];
                    else desk.openSettings(view.section);
                }
            }
            Item { Layout.fillWidth: true }
            QuickButton {
                visible: !!view.tool && controls.hasTool(view.tool)
                text: view.wifi ? "Manage connections" : view.blue ? "Manage devices" : "More audio controls"
                glyph: "link"
                onClicked: panel.openTool(view.tool)
            }
            QuickButton {
                visible: view.editing
                objectName: "quick-edit-apply"
                primary: true
                text: "Done"
                onClicked: {
                    if (Theme.store && Theme.store.apply({"quickTiles":view.draft.join(",")})) panel.back();
                    else panel.explain(Theme.store?.error || "Could not save quick settings");
                }
            }
        }
    }

    Component {
        id: wifiPage
        Column {
            spacing: 2
            Entry {
                visible: controls.wired
                text: "Ethernet"
                glyph: "ethernet"
                caption: "Connected"
                tail: "chevron-right"
                onClicked: desk.openSettings("Network")
            }
            Subhead {
                visible: view.adapters.length > 1
                text: "Wi-Fi adapter"
            }
            Repeater {
                model: view.adapters.length > 1 ? view.adapters : []
                delegate: Entry {
                    required property var modelData
                    objectName: "quick-adapter-" + modelData.id
                    text: modelData.name
                    glyph: "wifi"
                    selected: view.adapterId === modelData.id
                    caption: modelData.connected ? "Connected" : ""
                    enabled: !view.working && (modelData.enabled ?? true)
                    onClicked: if (!selected) controls.wireless.selectAdapter(modelData.id)
                }
            }
            Hint {
                visible: !!view.scanIssue
                text: view.scanIssue
            }
            Subhead {
                text: view.working ? "Updating connection…" : !controls.wifiAvailable ? "Wi-Fi adapter unavailable" : !controls.wifi ? "Wi-Fi is off" : view.scanning ? "Looking for networks…" : "Available networks"
            }
            Repeater {
                model: controls.networks
                delegate: Entry {
                    id: networkItem
                    required property var modelData
                    objectName: "quick-network-" + modelData.name
                    text: modelData.name
                    caption: (modelData.connected ? "Connected · " : modelData.saved ? "Saved · " : "") + modelData.security
                    glyph: modelData.signal > 65 ? "wifi" : modelData.signal > 32 ? "wifi-mid" : "wifi-low"
                    tail: modelData.connected ? "check" : modelData.secure ? "lock" : ""
                    selected: modelData.connected
                    enabled: !view.working
                    onClicked: view.network = modelData
                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.RightButton
                        onClicked: mouse => panel.context(networkItem,mouse.x,mouse.y,"wifi",networkItem.text)
                    }
                }
            }
            Hint {
                visible: !view.scanIssue && !view.working && (!controls.wifi || (view.canScan && !controls.networks.length && !view.scanning))
                text: !controls.wifiAvailable ? "Connect a Wi-Fi adapter to see wireless networks."
                    : !controls.wifi ? "Turn on Wi-Fi to see available networks." : "No networks found. Try refreshing."
            }
        }
    }
    Component {
        id: connection
        Column {
            id: join
            readonly property var target: view.network || ({})
            readonly property bool advanced: !!target.enterprise && !target.saved
            readonly property bool password: !!target.secure && !advanced && !target.saved && !target.connected
            readonly property bool pending: controls.wireless.busy
            spacing: 8
            function submit() {
                if (pending) return;
                if (target.connected) controls.wireless.disconnectWifi();
                else if (advanced) panel.openTool("network");
                else controls.wireless.join(target.name, secret.text, remember.checked);
                secret.clear();
                if (controls.wireless.busy || target.saved || target.connected) view.cancelSelection();
            }
            Entry {
                text: join.target.name || ""
                caption: (join.target.security || "") + " · " + (join.target.signal || 0) + "%"
                glyph: "wifi"
                selected: true
                onClicked: view.cancelSelection()
            }
            TextField {
                id: secret
                objectName: "quick-password"
                width: parent.width-26
                x: 13
                height: 37
                visible: join.password
                placeholderText: "Enter the network security key"
                placeholderTextColor: Theme.muted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.px(14)
                color: Theme.text
                selectionColor: Theme.selection
                selectedTextColor: Theme.text
                echoMode: TextInput.Password
                maximumLength: 64
                inputMethodHints: Qt.ImhHiddenText | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                background: Rectangle {
                    radius: 5
                    color: Theme.base
                    border.color: secret.activeFocus ? Theme.tint : Theme.line
                }
                onAccepted: if (text.length) join.submit()
                onActiveFocusChanged: if (activeFocus) view.reveal(secret)
                Component.onCompleted: if (visible) forceActiveFocus()
            }
            CheckBox {
                id: remember
                x: 10
                visible: !join.target.connected && !join.target.saved && !join.advanced
                text: "Connect automatically"
                checked: true
                indicator: Rectangle {
                    width: 18; height: 18; y: (parent.height-height)/2
                    radius: 4
                    color: remember.checked ? Theme.tint : "transparent"
                    border.color: remember.visualFocus ? Theme.text : Theme.muted
                    Icon { anchors.centerIn: parent; size: 14; visible: remember.checked; name: "check"; color: Theme.tintInk }
                }
                contentItem: QuickLabel { leftPadding: 26; text: remember.text }
            }
            Row {
                anchors.right: parent.right
                anchors.rightMargin: 13
                spacing: 8
                QuickButton { text: "Cancel"; framed: true; onClicked: view.cancelSelection() }
                QuickButton {
                    objectName: "quick-connect"
                    text: join.target.connected ? "Disconnect" : join.advanced ? "Set up" : "Connect"
                    primary: true
                    enabled: !join.pending && (!join.password || !!secret.text)
                    onClicked: join.submit()
                    onActiveFocusChanged: if (activeFocus) view.reveal(this)
                }
            }
        }
    }
    Component {
        id: bluetoothPage
        Column {
            spacing: 3
            Subhead { text: view.working ? "Updating device…" : view.scanning ? "Looking for nearby devices…" : "Bluetooth devices" }
            Hint {
                visible: !controls.bluetooth || !controls.blue.devices.length
                text: !controls.bluetoothAvailable ? "No Bluetooth adapter detected." : !controls.bluetooth ? "Turn on Bluetooth to see devices."
                    : view.scanning ? "Make sure your device is discoverable." : "Use the refresh button to discover devices."
            }
            Repeater {
                model: controls.blue.devices
                delegate: RowLayout {
                    id: device
                    required property var modelData
                    width: parent.width
                    height: 58
                    spacing: 10
                    Icon { Layout.leftMargin: 11; name: device.modelData.icon; size: 20 }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 1
                        QuickLabel { Layout.fillWidth: true; text: device.modelData.name }
                        QuickLabel {
                            Layout.fillWidth: true
                            color: Theme.muted
                            font.pixelSize: Theme.px(12)
                            text: (device.modelData.connected ? "Connected" : device.modelData.paired ? "Paired" : "Nearby")
                                  + (device.modelData.battery >= 0 ? " · " + device.modelData.battery + "%" : "")
                        }
                    }
                    QuickButton {
                        objectName: "quick-device-" + device.modelData.id
                        Layout.rightMargin: 7
                        framed: true
                        enabled: !controls.blue.busy && controls.bluetooth
                        text: device.modelData.connected ? "Disconnect" : device.modelData.paired ? "Connect" : "Pair and connect"
                        onClicked: device.modelData.connected ? controls.blue.disconnectDevice(device.modelData.id) : controls.blue.connectDevice(device.modelData.id)
                        onActiveFocusChanged: if (activeFocus) view.reveal(device)
                    }
                }
            }
        }
    }
    Component {
        id: soundPage
        Column {
            spacing: 1
            Subhead { text: "Output device" }
            Hint { visible: !controls.audio.outputs.length; text: "No output devices found" }
            Repeater {
                model: controls.audio.outputs
                delegate: Entry {
                    required property var modelData
                    objectName: "quick-output-" + modelData.id
                    glyph: modelData.icon
                    selected: modelData.active
                    text: modelData.name
                    enabled: !controls.audio.busy
                    onClicked: controls.audio.selectOutput(modelData.id)
                }
            }
            Subhead { text: "Input and volume mixer" }
            Entry {
                visible: controls.audio.micAvailable
                objectName: "quick-mic"
                text: "Microphone"
                glyph: controls.audio.micMuted ? "mic-off" : "mic"
                caption: controls.audio.micMuted ? "Muted" : "On"
                enabled: !controls.audio.busy
                onClicked: controls.audio.toggleMic()
            }
            Hint { visible: !controls.audio.streams.length; text: "No apps are playing audio" }
            Repeater {
                model: controls.audio.streams
                delegate: Column {
                    id: stream
                    required property var modelData
                    width: parent.width
                    QuickLabel { text: stream.modelData.name; x: 13; width: parent.width-26; height: 24; font.pixelSize: Theme.px(13) }
                    RowLayout {
                        width: parent.width-18
                        x: 6
                        spacing: 8
                        QuickButton {
                            text: stream.modelData.muted ? "Unmute" : "Mute"
                            glyph: stream.modelData.muted ? "volume-x" : "volume-2"
                            onClicked: controls.audio.toggleStreamMute(stream.modelData.id)
                            onActiveFocusChanged: if (activeFocus) view.reveal(stream)
                        }
                        QuickSlider {
                            id: scale
                            Layout.fillWidth: true
                            Accessible.name: stream.modelData.name
                            reading: stream.modelData.volume
                            quiet: stream.modelData.muted
                            onCommit: percent => controls.audio.setStreamVolume(stream.modelData.id,percent)
                            onActiveFocusChanged: if (activeFocus) view.reveal(stream)
                        }
                        QuickLabel { Layout.preferredWidth: 36; text: Math.round(scale.value); horizontalAlignment: Text.AlignRight }
                    }
                }
            }
        }
    }
    Timer {
        interval: 3500
        running: view.page === "sound" && view.visible
        repeat: true
        onTriggered: controls.audio.refresh()
    }
    Component {
        id: powerPage
        Column {
            spacing: 3
            Subhead { text: panel.battery ? panel.status : "Power profiles" }
            Hint { visible: !controls.energy.profiles.length; text: "Power profiles are unavailable on this system." }
            Repeater {
                model: controls.energy.profiles
                delegate: Entry {
                    required property string modelData
                    objectName: "quick-power-" + modelData
                    glyph: modelData === "performance" ? "power" : modelData === "balanced" ? "sun" : "saver"
                    selected: modelData === controls.energy.profile
                    text: modelData === "performance" ? "Best performance" : modelData === "balanced" ? "Balanced" : "Best power efficiency"
                    enabled: !controls.energy.busy
                    onClicked: controls.energy.setProfile(modelData)
                }
            }
        }
    }
    Component {
        id: accessPage
        Column {
            spacing: 4
            Subhead { text: "Visual effects" }
            Repeater {
                model: [["highContrast","Increase contrast",false],["animations","Animation effects",true],["material","Shaded backgrounds",true]]
                delegate: RowLayout {
                    id: change
                    required property var modelData
                    width: parent.width-22
                    x: 11
                    height: 42
                    QuickLabel { Layout.fillWidth: true; text: change.modelData[1] }
                    Flip {
                        text: change.modelData[1]
                        switched: Theme.options[change.modelData[0]] ?? change.modelData[2]
                        onClicked: if (!Theme.store.apply({[change.modelData[0]]:!switched})) panel.explain(Theme.store.error)
                    }
                }
            }
            Subhead { text: "Text size" }
            RowLayout {
                x: 10
                width: parent.width-20
                spacing: 7
                QuickSlider {
                    id: size
                    from: 90
                    to: 120
                    Layout.fillWidth: true
                    reading: Theme.options.textScale ?? 100
                    Accessible.name: "Text size"
                    onCommit: percent => { if (!Theme.store.apply({"textScale":percent})) panel.explain(Theme.store.error) }
                }
                QuickLabel { text: Math.round(size.value)+"%"; Layout.preferredWidth: 48 }
            }
        }
    }
    Component {
        id: editorPage
        Column {
            id: editorRows
            spacing: 1
            Repeater {
                model: view.draft.concat(Object.keys(panel.catalogue).filter(key => !view.draft.includes(key)))
                delegate: RowLayout {
                    id: item
                    required property string modelData
                    required property int index
                    readonly property var entry: panel.catalogue[modelData]
                    readonly property bool pinned: index < view.draft.length
                    width: parent.width-10
                    x: 5
                    height: 41
                    spacing: 4
                    readonly property point shift: panel.previewShift(index)
                    transform: Translate { y: item.shift.y }
                    opacity: panel.dragging && panel.drag.index === index ? 0 : 1
                    DragHandler {
                        target: null
                        enabled: item.pinned
                        dragThreshold: 7
                        cursorShape: Qt.ClosedHandCursor
                        grabPermissions: PointerHandler.CanTakeOverFromAnything | PointerHandler.ApprovesCancellation
                        acceptedButtons: Qt.LeftButton
                        onGrabChanged: (transition, point) =>
                            panel.tileGrab(transition, point, item.index, scroll, editorRows, view.draft, item)
                        onCentroidChanged: if (active) panel.dragPoint = scroll.mapFromItem(null,centroid.scenePosition)
                    }
                    Grid {
                        Layout.leftMargin: 6
                        columns: 2
                        spacing: 3
                        opacity: item.pinned ? .85 : 0
                        Repeater {
                            model: 6
                            Rectangle { width: 2; height: 2; radius: 1; color: Theme.muted }
                        }
                        HoverHandler { enabled: item.pinned; cursorShape: Qt.OpenHandCursor }
                    }
                    Icon { Layout.leftMargin: 8; Layout.rightMargin: 8; size: 18; name: item.entry[1]; color: item.pinned ? Theme.tint : Theme.muted }
                    QuickLabel { Layout.fillWidth: true; text: item.entry[0] }
                    QuickButton {
                        objectName: "quick-earlier-" + item.modelData
                        text: "Move up"
                        hint: panel.dragging ? "" : text
                        glyph: "arrow-up"
                        visible: item.pinned
                        enabled: item.index > 0
                        onClicked: view.reorder(item.index,item.index-1)
                        onActiveFocusChanged: if (activeFocus) view.reveal(item)
                    }
                    QuickButton {
                        text: "Move down"
                        hint: panel.dragging ? "" : text
                        glyph: "arrow-down"
                        visible: item.pinned
                        enabled: item.index+1 < view.draft.length
                        onClicked: view.reorder(item.index,item.index+1)
                        onActiveFocusChanged: if (activeFocus) view.reveal(item)
                    }
                    QuickButton {
                        objectName: "quick-edit-toggle-" + item.modelData
                        text: (item.pinned ? "Remove " : "Add ") + item.entry[0]
                        hint: panel.dragging ? "" : text
                        glyph: item.pinned ? "minus" : "plus"
                        framed: !item.pinned
                        onClicked: view.pin(item.modelData)
                        onActiveFocusChanged: if (activeFocus) view.reveal(item)
                    }
                }
            }
        }
    }
}
