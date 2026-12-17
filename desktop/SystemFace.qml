pragma ComponentBehavior: Bound
import QtQuick

// Visual-only cards. Configuration and control actions stay in Settings.
Item {
    id: card
    required property var spec
    required property bool preview
    required property color accent
    required property color bright
    readonly property string kind: spec?.kind || ""
    readonly property var dataSource: typeof widgetData !== "undefined" ? widgetData : null
    readonly property var quick: typeof controls !== "undefined" ? controls : null
    readonly property var prefs: typeof lumaSession !== "undefined" ? lumaSession : null
    readonly property bool observing: visible && !preview && kind === "screen" && !!dataSource
    readonly property string zone: spec?.text || "Asia/Tehran"
    readonly property bool twelve: !!Theme.options.clock12
    property int tick: 0
    property bool initialized: false
    property bool subscribed: false
    function sync() {
        if (subscribed === observing) return;
        subscribed = observing;
        dataSource?.watch("screen",subscribed);
    }
    onObservingChanged: if (initialized) sync()
    Component.onCompleted: { initialized = true; sync(); }
    Component.onDestruction: {
        initialized = false;
        if (subscribed) dataSource?.watch("screen",false);
    }
    Timer {
        repeat: true
        interval: card.kind === "battery" ? 30000 : 10000
        running: !card.preview && card.visible && ["world","uptime","controls","battery"].includes(card.kind)
        onTriggered: {
            if (card.kind === "battery") card.quick?.energy?.refresh();
            else if (card.kind === "controls") {
                if (card.dataSource?.refreshDue()) card.quick?.refresh();
            } else card.tick++;
        }
    }

    function duration(seconds) {
        if (seconds < 0) return "Unavailable";
        if (seconds < 60) return seconds + "s";
        const hours = Math.floor(seconds/3600);
        const minutes = Math.floor(seconds/60)%60;
        return hours >= 24 ? Math.floor(hours/24)+"d "+(hours%24)+"h "+minutes+"m"
             : hours+"h "+String(minutes).padStart(2,"0")+"m";
    }
    component Ink: QuickLabel {
        style: card.spec?.style === 2 ? Text.Outline : Text.Normal
        styleColor: "#99060b14"
        font.pixelSize: 13
    }
    component Heading: Row {
        required property string glyph
        required property string caption
        x: 18; y: 17; spacing: 8
        Icon { name: parent.glyph; size: 17; color: card.bright }
        Ink {
            text: parent.caption.toUpperCase()
            width: 220; height: 17
            font.pixelSize: 11; font.weight: Font.DemiBold
            font.letterSpacing: 1.4
            color: card.bright
        }
    }
    component NumberLine: Ink {
        x: 17; y: 42; width: parent.width-34; height: 61
        font.pixelSize: 42; minimumPixelSize: 20; fontSizeMode: Text.HorizontalFit
        font.weight: Font.DemiBold
    }
    component Caption: Ink {
        x: 19; y: 109; width: parent.width-38
        color: Theme.muted
    }
    Loader {
        anchors.fill: parent
        sourceComponent: card.kind === "user" ? profile : card.kind === "world" ? world
            : card.kind === "battery" ? battery : card.kind === "controls"
            ? (card.spec.design === "nothing" ? sound : switches) : elapsed
    }
    Component {
        id: elapsed
        Item {
            id: meter
            readonly property bool screenTime: card.kind === "screen"
            readonly property int seconds: {
                if (card.preview) return screenTime ? 8640 : 185520;
                if (screenTime) return card.dataSource?.screenSeconds ?? 0;
                const currentTick = card.tick;
                return card.dataSource?.uptimeSeconds() ?? -1;
            }
            Heading {
                glyph: meter.screenTime ? "monitor" : "power"
                caption: meter.screenTime ? "Screen time" : "System uptime"
            }
            NumberLine { text: card.duration(meter.seconds) }
            Caption {
                text: !meter.screenTime ? "Since last boot" : card.preview ? "This session"
                    : card.dataSource?.screenStatus || "This session"
            }
        }
    }
    Component {
        id: battery
        Item {
            id: power
            readonly property int level: card.preview ? 76 : card.quick?.energy?.battery ?? -1
            readonly property bool charging: !card.preview && !!card.quick?.energy?.charging
            Heading { glyph: "battery"; caption: "Battery" }
            NumberLine { text: power.level < 0 ? "—" : power.level+"%" }
            Row {
                x: 158; y: 54; spacing: 4
                Repeater {
                    model: 10
                    Rectangle {
                        required property int index
                        width: 7; height: 38; radius: 3
                        color: power.level > index*10 ? power.level <= 15 ? "#ff947b" : card.bright : "#33ffffff"
                    }
                }
            }
            Caption {
                text: power.level < 0 ? "No battery detected" : power.charging ? "Charging"
                    : power.level === 100 ? "Fully charged" : "Charge remaining"
            }
        }
    }
    Component {
        id: world
        Item {
            id: clockCard
            readonly property var stamp: {
                const currentTick = card.tick;
                return card.dataSource?.worldTime(card.zone,card.twelve) ?? {};
            }
            Heading { glyph: "globe"; caption: clockCard.stamp.city || card.zone }
            NumberLine { text: clockCard.stamp.time || "—" }
            Caption { text: [clockCard.stamp.date,clockCard.stamp.offset].filter(Boolean).join("   ·   ") }
        }
    }
    Component {
        id: profile
        Item {
            id: identity
            readonly property string user: card.prefs?.anonymous ? "User" : card.spec?.text ||
                (card.preview ? "User" : card.prefs?.displayName || card.quick?.systemInfo?.user || "User")
            Rectangle {
                x: 18; y: 39; width: 72; height: 72; radius: 36
                color: Qt.alpha(card.accent,.35)
                border.color: Qt.alpha(card.bright,.72)
                Icon { anchors.centerIn: parent; name: "user"; size: 34; color: card.bright }
            }
            Ink {
                x: 106; y: 42; width: 163; height: 40
                font.pixelSize: 24; font.weight: Font.DemiBold
                text: identity.user
            }
            Ink { x: 107; y: 85; width: 163; text: "Local account"; color: Theme.muted }
        }
    }
    Component {
        id: sound
        Item {
            id: audio
            objectName: "widget-audio-dial"
            readonly property int volume: card.preview ? 68 : (card.quick?.volume ?? -1)
            readonly property bool muted: !card.preview && !!card.quick?.muted
            Item {
                x: 17; y: 17; width: 116; height: 116
                Repeater {
                    model: 40
                    Item {
                        required property int index
                        anchors.fill: parent
                        rotation: 216 + index*288/39
                        Rectangle {
                            x: 56; y: 2; width: 4; height: index % 5 ? 7 : 12; radius: 2
                            color: !audio.muted && index*2.5 < audio.volume ? "#eeeeee" : "#444447"
                        }
                    }
                }
                Icon {
                    anchors.centerIn: parent
                    size: 31
                    name: audio.muted || audio.volume <= 0 ? "volume-x" : "volume-2"
                    color: card.spec.color || "#ff5149"
                }
            }
            Column {
                x: 146; anchors.verticalCenter: parent.verticalCenter; spacing: 6
                Ink { text: "VOLUME"; font.letterSpacing: 2; font.pixelSize: 11; color: Theme.muted }
                Ink {
                    text: audio.volume < 0 ? "—" : audio.volume+"%"
                    font.family: "monospace"; font.pixelSize: 35; font.weight: Font.DemiBold
                }
                Ink { text: audio.volume < 0 ? "Unavailable" : audio.muted ? "Muted" : "Output"; color: Theme.muted }
            }
        }
    }
    Component {
        id: switches
        Item {
            Heading { glyph: "mixer"; caption: "Controls" }
            Row {
                x: 18; y: 52; spacing: 8
                Repeater {
                    model: [
                        ["wifi","Wi-Fi",card.preview || card.quick?.wifi,card.preview || card.quick?.wifiAvailable],
                        ["bluetooth","Bluetooth",card.quick?.bluetooth,card.preview || card.quick?.bluetoothAvailable],
                        ["moon","Focus",card.quick?.focus,card.preview || card.quick?.focusAvailable],
                        ["volume-2","Sound",card.preview || !card.quick?.muted,card.preview || card.quick?.volume >= 0]
                    ]
                    Item {
                        id: cell
                        required property var modelData
                        readonly property bool enabledHere: !!modelData[3]
                        readonly property bool activeToggle: enabledHere && !!modelData[2]
                        width: 57; height: 76
                        Rectangle {
                            width: 57; height: 44; radius: 12
                            color: cell.activeToggle ? card.bright : "#19ffffff"
                            Icon {
                                anchors.centerIn: parent
                                name: cell.modelData[0]; size: 20
                                color: cell.activeToggle ? Theme.base : cell.enabledHere ? Theme.text : Theme.muted
                            }
                        }
                        Ink {
                            y: 51; width: 57; horizontalAlignment: Text.AlignHCenter
                            text: cell.modelData[1]
                            font.pixelSize: 11
                            color: cell.enabledHere ? Theme.text : Theme.muted
                        }
                    }
                }
            }
        }
    }
}
