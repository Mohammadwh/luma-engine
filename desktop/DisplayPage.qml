pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Column {
    id: page
    spacing: 9
    readonly property var service: typeof lumaDisplays === "undefined" ? null : lumaDisplays
    readonly property var screens: service ? Array.from(service.outputs) : []
    readonly property bool hasOutputs: screens.length > 0
    readonly property bool available: hasOutputs && !service.busy && !service.previewing
    readonly property var power: typeof controls !== "undefined" && controls.energy ? controls.energy : null
    readonly property var energy: display && typeof power?.forOutput === "function"
            ? power.forOutput(display.name) : power
    onEnergyChanged: if (energy) energy.refreshDisplay()
    property string selectedName: ""
    readonly property var display: screens.find(d => d.name === selectedName) || screens[0] || null
    property string mode: ""
    property int selectedScale: 100
    readonly property bool dirty: !!display && (mode !== display.active || selectedScale !== display.scale)
    readonly property var modes: display ? Array.from(display.modes) : []
    readonly property var resolutions: modes.map(resolution).filter((v, i, a) => a.indexOf(v) === i)
    readonly property var timings: modes.filter(m => resolution(m) === resolution(mode))
    readonly property var scales: [100,125,150,175,200,225,250,275,300].filter(n => {
        const parts = mode.split(",")
        return Number(parts[0]) * 100 >= n * 640 && Number(parts[1]) * 100 >= n * 480
    })
    readonly property bool valid: modes.includes(mode) && scales.includes(selectedScale)
    readonly property string screenSize: Math.round(Screen.width * Screen.devicePixelRatio) + " × "
                                         + Math.round(Screen.height * Screen.devicePixelRatio)
    readonly property var screenInfo: Window.window ? Window.window.screen : null
    function resolution(m) { return m.split(",").slice(0, 2).join(" × ") }
    function rate(m) { return Math.round(Number(m.split(",")[2]) / 10) / 100 + " Hz" }
    function restore() {
        mode = display ? display.active : ""
        selectedScale = display ? display.scale : 100
    }
    function chooseResolution(index) {
        const candidates = modes.filter(m => resolution(m) === resolutions[index])
        const currentRate = mode.split(",")[2]
        mode = candidates.find(m => m.split(",")[2] === currentRate)
                || candidates.find(m => m === display.preferred) || candidates[0]
        if (!scales.includes(selectedScale)) selectedScale = 100
    }
    function reload() {
        if (service) service.refresh()
        if (energy) energy.refreshDisplay()
    }
    onDisplayChanged: restore()
    Component.onCompleted: { restore(); reload() }
    Component.onDestruction: if (service && service.previewing) service.decide(false)

    component ChoiceRow: Rectangle {
        id: row
        required property string label
        required property var values
        required property int selected
        signal choose(int i)
        implicitHeight: width < 425 ? 78 : 54
        width: page.width
        color: "#0cffffff"
        border.color: Theme.line
        radius: 8
        QuickLabel {
            x: 14
            height: row.width < 425 ? 35 : row.height
            width: (row.width < 425 ? row.width : selector.x) - 22
            text: row.label
        }
        PreferenceSelect {
            id: selector
            Accessible.name: row.label
            objectName: "display-" + row.label
            width: row.width < 425 ? row.width - 24 : Math.min(280, row.width * .55)
            x: row.width - width - 12
            y: row.width < 425 ? 35 : 10
            enabled: page.available && row.values.length > 1
            model: row.values
            currentIndex: row.selected
            onActivated: i => row.choose(i)
        }
    }

    Rectangle {
        width: page.width
        height: 160
        radius: 9
        color: "#0cffffff"
        border.color: Theme.line
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 14
            width: Math.min(parent.width - 28, 232)
            height: 104
            radius: 6
            color: Theme.base
            border.color: Theme.tint
            border.width: 2
            WallpaperView { anchors.fill: parent; anchors.margins: 4; sample: true; outputName: page.display?.name.replace(/^card\d+-/, "") || "" }
            Rectangle {
                anchors.centerIn: parent
                color: "#a5000000"
                radius: 7
                width: Math.min(parent.width - 12, connector.implicitWidth + 22)
                height: 32
                QuickLabel {
                    id: connector
                    anchors.centerIn: parent
                    width: parent.width - 14
                    horizontalAlignment: Text.AlignHCenter
                    text: page.display ? page.display.name.replace(/^card\d+-/, "") : page.screenInfo?.name || "Display"
                }
            }
        }
        QuickLabel {
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 10
            anchors.horizontalCenter: parent.horizontalCenter
            horizontalAlignment: Text.AlignHCenter
            width: parent.width - 22
            text: page.display ? page.resolution(page.display.active) + "   ·   " + page.rate(page.display.active) + "   ·   " + page.display.scale + "%"
                  : page.screenSize + (page.screenInfo?.refreshRate ? "   ·   " + Math.round(page.screenInfo.refreshRate * 100) / 100 + " Hz" : "")
                    + "   ·   " + Math.round(Screen.devicePixelRatio * 100) + "%"
        }
    }
    RowLayout {
        width: page.width
        QuickLabel {
            text: page.hasOutputs ? "Scale and layout" : "Display information"
            font.weight: Font.DemiBold
            Layout.fillWidth: true
        }
        QuickButton {
            text: "Detect displays"
            enabled: !page.service || (!page.service.busy && !page.service.previewing)
            framed: true
            onClicked: page.reload()
        }
    }
    ChoiceRow {
        visible: page.screens.length > 1
        label: "Display"
        values: page.screens.map(d => d.name)
        selected: page.screens.findIndex(d => d.name === page.display?.name)
        onChoose: i => page.selectedName = page.screens[i].name
    }
    ChoiceRow {
        visible: page.hasOutputs
        label: "Resolution"
        values: page.resolutions.map(r => r + (page.display && r === page.resolution(page.display.preferred) ? " (recommended)" : ""))
        selected: page.resolutions.indexOf(page.resolution(page.mode))
        onChoose: i => page.chooseResolution(i)
    }
    ChoiceRow {
        visible: page.hasOutputs
        label: "Refresh rate"
        values: page.timings.map(page.rate)
        selected: page.timings.indexOf(page.mode)
        onChoose: i => page.mode = page.timings[i]
    }
    ChoiceRow {
        visible: page.hasOutputs
        label: "Scale"
        values: page.scales.map(v => v + "%")
        selected: page.scales.indexOf(page.selectedScale)
        onChoose: i => page.selectedScale = page.scales[i]
    }
    QuickLabel {
        width: page.width
        color: Theme.muted
        font.pixelSize: Theme.px(13)
        wrapMode: Text.Wrap
        text: page.service?.message || (page.hasOutputs ? "Unconfirmed changes revert after 15 seconds. Kept settings can be loaded at your next login."
                : page.service?.busy ? "Detecting displays…" : "Resolution, refresh rate and scale are controlled by the host. Open Settings from a native Luma session to change them.")
    }
    Flow {
        visible: page.hasOutputs
        width: page.width
        spacing: 8
        QuickButton {
            text: "Apply"
            objectName: "display-apply"
            primary: true
            enabled: page.available && page.valid && page.dirty
            onClicked: page.service.preview(page.display.name, page.mode, page.selectedScale)
        }
        QuickButton {
            text: "Reset"
            framed: true
            enabled: page.available && page.dirty
            onClicked: page.restore()
        }
        QuickButton {
            text: "Load saved preset"
            framed: true
            visible: !!page.display?.preset
            enabled: page.available && (page.mode !== page.display.preset || page.selectedScale !== page.display.presetScale)
            onClicked: { page.mode = page.display.preset; page.selectedScale = page.display.presetScale }
        }
    }
    QuickLabel {
        text: page.display ? "Brightness · " + page.display.name.replace(/^card\d+-/, "") : "Brightness"
        font.weight: Font.DemiBold
        topPadding: 5
    }
    Rectangle {
        width: page.width
        height: brightness.visible ? 54 : Math.max(54, unavailable.implicitHeight + 24)
        radius: 8
        color: "#0cffffff"
        border.color: Theme.line
        QuickLabel {
            id: unavailable
            anchors.centerIn: parent
            visible: !brightness.visible
            width: parent.width - 26
            color: Theme.muted
            wrapMode: Text.Wrap
            text: page.energy?.readingDisplay ? "Checking brightness…" : "Brightness unavailable. For external monitors, enable DDC/CI and check ddcutil permissions."
        }
        RowLayout {
            id: brightness
            visible: !!page.energy && page.energy.brightness >= 0
            anchors.fill: parent
            anchors.margins: 12
            spacing: 12
            Icon { name: "sun"; size: 18; color: Theme.text }
            QuickSlider {
                id: level
                Layout.fillWidth: true
                Accessible.name: "Brightness"
                liveInterval: 80
                reading: page.energy?.brightness ?? -1
                from: 1
                onCommit: percent => page.energy?.setBrightness(percent)
            }
            QuickLabel { text: Math.round(level.value) + "%" }
        }
    }

    Popup {
        id: confirm
        objectName: "display-confirm"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(380, (parent?.width || 380) - 24)
        modal: true
        focus: true
        padding: 18
        visible: !!page.service?.previewing
        closePolicy: Popup.NoAutoClose
        property int seconds: 15
        onOpened: seconds = 15
        background: Rectangle { color: Theme.panel; radius: 10; border.color: Theme.rim }
        Timer {
            interval: 1000
            running: confirm.visible
            repeat: true
            onTriggered: {
                if (--confirm.seconds <= 0 && !page.service.busy)
                    page.service.decide(false)
            }
        }
        contentItem: Column {
            spacing: 12
            Keys.onEscapePressed: page.service.decide(false)
            QuickLabel {
                text: "Keep these display settings?"
                font.weight: Font.DemiBold
                width: parent.width
                wrapMode: Text.Wrap
            }
            QuickLabel {
                text: "Reverting in " + Math.max(0, confirm.seconds) + " seconds"
                color: Theme.muted
            }
            Row {
                spacing: 8
                enabled: !page.service?.busy
                QuickButton { objectName: "display-revert"; text: "Revert"; framed: true; focus: true; onClicked: page.service.decide(false) }
                QuickButton { objectName: "display-keep"; text: "Keep changes"; primary: true; onClicked: page.service.decide(true) }
            }
        }
    }
}
