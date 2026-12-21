pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

Item {
    id: card
    required property var spec
    required property var info
    required property bool preview
    required property color ink
    required property var dataSource
    readonly property string typeId: info?.id || ""
    readonly property string kind: spec?.kind || ""
    readonly property var quick: typeof controls !== "undefined" ? controls : null
    readonly property var shell: typeof desk !== "undefined" ? desk : null
    readonly property var feeds: typeof widgetFeeds !== "undefined" ? widgetFeeds : null
    readonly property string endpoint: kind==="github" ? "github" : "weather"
    readonly property string query: (kind==="image" ? spec.city : spec.text) || ""
    readonly property bool live: visible && !preview
    readonly property bool online: live && !!feeds && !!query && ["github","image","weather"].includes(kind)
    readonly property var report: {
        if (!online) return {}
        const revision=feeds.revision
        return feeds.snapshot(endpoint,query)
    }
    readonly property bool combined: typeId==="aio"
    readonly property bool listen: live && combined && !!dataSource
    property bool listening: false
    function sync(on) {
        if (listening===on) return
        listening=on
        dataSource?.watch("spectrum",on)
    }
    onListenChanged: sync(listen)
    Component.onCompleted: sync(listen)
    Component.onDestruction: sync(false)
    property date now: new Date()
    property int mail: -1
    property var popup: null
    function openPanel(factory) {
        if (!live || !dataSource) return
        if (!popup) {
            const opts={provider:dataSource,transientParent:null}
            if (factory===effectWindow) opts.quick=quick
            const win=factory.createObject(card,opts)
            if (!win) return
            popup=win
            win.closing.connect(function() { card.popup=null; win.destroy() })
            win.show()
            if (factory===mailWindow) win.refresh()
        }
        if (popup.visibility===Window.Minimized) popup.showNormal()
        popup.requestActivate()
    }
    Component { id: chatWindow; ChatSidebar {} }
    Component { id: mailWindow; WidgetInbox {} }
    Component { id: lyricWindow; MusicLyrics {} }
    Component { id: effectWindow; EffectPresets {} }
    Timer {
        repeat: true; triggeredOnStart: true; interval: 15000
        running: card.live && (card.online || ["action","devices"].includes(card.kind) || card.combined || card.typeId==="at_a_glance")
        onTriggered: {
            card.now=new Date()
            if (card.online) card.feeds.refresh(card.endpoint,card.query)
            if (card.typeId==="dark_mode_pill") card.quick?.readScheme()
            if (card.typeId.startsWith("email_")) card.mail=card.dataSource?.localMailCount() ?? -1
            if (["action","devices"].includes(card.kind) && card.dataSource?.refreshDue()) card.quick?.refresh()
        }
    }
    component Label: Text {
        textFormat: Text.PlainText
        color: Theme.text
        font.family: Theme.fontFamily
        font.pixelSize: 16
        font.weight: Font.DemiBold
        fontSizeMode: Text.HorizontalFit
        minimumPixelSize: 11
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        style: card.spec?.style===2 ? Text.Outline : Text.Normal
        styleColor: "#990c0e18"
    }
    component Tag: Label {
        color: card.ink
        font.pixelSize: 12
        font.letterSpacing: 1.3
        font.capitalization: Font.AllUppercase
    }
    Loader {
        anchors.fill: parent
        sourceComponent: ({metric: metrics, action: action, media: music, github: github,
                           devices: devices, weather: weather, image: weather})[card.kind] || null
    }
    Component {
        id: metrics
        Row {
            id: gauges
            readonly property var series: card.typeId==="resource_fill_cards" ? ["cpu","ram","disk"]
                : [card.typeId.includes("disk")?"disk":card.typeId.includes("ram")?"ram":card.typeId==="temp"?"temp":"cpu"]
            Repeater {
                model: gauges.series
                Item {
                    id: meter
                    required property string modelData
                    width: gauges.width/gauges.series.length; height: gauges.height
                    readonly property bool pill: card.height<100
                    readonly property int value: card.preview ? 47 :
                        (({cpu:card.dataSource?.cpu,ram:card.dataSource?.memory,
                           disk:card.dataSource?.storage,temp:card.dataSource?.temperature})[modelData] ?? -1)
                    Canvas {
                        id: track
                        anchors.fill: parent
                        readonly property int reading: meter.value
                        readonly property color stroke: card.ink
                        onReadingChanged: requestPaint()
                        onStrokeChanged: requestPaint()
                        onPaint: {
                            const c=getContext("2d"); c.reset(); c.clearRect(0,0,width,height)
                            const r=Math.min(width,height)*.39
                            c.translate(meter.pill?width-50:width/2,height/2)
                            const dotted=card.typeId.includes("nothing")
                            for(let i=0;i<60;i++) {
                                c.rotate(Math.PI/30)
                                c.fillStyle=i*100<reading*60?stroke:"#38ffffff"
                                if(dotted) { c.beginPath();c.arc(0,-r,2.4,0,Math.PI*2);c.fill() }
                                else c.fillRect(-1,-r,2,7)
                            }
                        }
                    }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        x: meter.pill?25:0
                        width: meter.pill?150:parent.width
                        Tag { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: meter.modelData }
                        Label {
                            width: parent.width; horizontalAlignment: Text.AlignHCenter
                            font.pixelSize: gauges.series.length>1?24:32
                            text: meter.value<0?"—":meter.value+(meter.modelData==="temp"?"°C":"%")
                        }
                    }
                }
            }
        }
    }
    Component {
        id: devices
        Column {
            id: batteryList
            topPadding: 15; leftPadding: 17; spacing: 6
            readonly property var connected: Array.from(card.quick?.blue?.devices || []).filter(d =>
                d.connected && (card.typeId==="mobile_battery" ? d.phone :
                    /headphone|earbuds/.test(card.typeId) ? ["speaker","headphones"].includes(d.icon) : true))
            Tag { width: parent.width-34; text: card.info?.name || "Devices" }
            Label { visible: !batteryList.connected.length; text: "No matching device"; color: Theme.muted }
            Repeater {
                model: batteryList.connected.slice(0,3)
                Item {
                    id: device
                    required property var modelData
                    height: 25; width: batteryList.width-34
                    Label { width: parent.width-55; text: device.modelData.name }
                    Label { anchors.right: parent.right; text: device.modelData.battery<0?"—":device.modelData.battery+"%" }
                    Rectangle {
                        anchors.bottom: parent.bottom; height: 3; radius: 2; color: card.ink
                        width: parent.width*Math.max(0,device.modelData.battery)/100
                    }
                }
            }
        }
    }
    Component {
        id: music
        Item {
            id: record
            readonly property bool round: width===height
            readonly property real diameter: round?134:92
            Rectangle {
                width: record.diameter; height: width; radius: width/2
                x: record.round?(parent.width-width)/2:14; y: record.round?12:(parent.height-height)/2
                color: "#171721"; border.color: card.ink; border.width: card.typeId.includes("ring")?5:1
                Repeater {
                    model: 6
                    Rectangle {
                        required property int index
                        anchors.centerIn: parent
                        width: parent.width*(.9-index*.09); height: width; radius: width/2
                        border.color: "#35ffffff"; color: "transparent"
                    }
                }
                Rectangle { anchors.centerIn: parent; width: parent.width*.4; height: width; radius: width/2; color: card.ink }
                Rectangle { anchors.centerIn: parent; width: 10; height: 10; radius: 5; color: Theme.base }
                Rectangle { x: parent.width*.45; y: 7; width: 9; height: 5; radius: 2; color: card.ink }
                RotationAnimation on rotation {
                    running: card.live && Theme.animations && !!card.dataSource?.playing
                    from: 0; to: 360; duration: 9200; loops: Animation.Infinite
                }
            }
            Column {
                x: record.round?18:119; width: parent.width-x-14; spacing: 3
                y: record.round?150:(parent.height-height)/2
                Tag { width: parent.width; text: card.dataSource?.playing?"Now playing":"Music" }
                Label { width: parent.width; text: card.preview?"Your music":card.dataSource?.title || "Nothing playing" }
                Label { width: parent.width; color: Theme.muted; text: card.dataSource?.artist || "Play / Pause"; font.pixelSize: 13 }
            }
            MouseArea {
                anchors.fill: parent; enabled: card.live
                cursorShape: Qt.PointingHandCursor
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                hoverEnabled: true
                onClicked: mouse => mouse.button===Qt.RightButton ? card.openPanel(lyricWindow) : card.dataSource?.mediaCommand("PlayPause")
                onPressAndHold: card.openPanel(lyricWindow)
                ToolTip.visible: containsMouse
                ToolTip.delay: 600
                ToolTip.text: "Play / pause  ·  Right-click for lyrics"
            }
        }
    }
    Component {
        id: weather
        Item {
            id: sky
            readonly property bool picture: card.kind==="image"
            readonly property bool round: width===height
            readonly property bool compact: height<100
            readonly property bool forecast: ["weather_hourly","weather_forecast"].includes(card.typeId)
            readonly property bool time: card.combined || card.typeId==="at_a_glance"
            Loader {
                active: sky.picture; width: 169; height: parent.height
                sourceComponent: PhotoFace { spec:card.spec; preview:card.preview; accent:card.ink; bright:card.ink }
            }
            Rectangle {
                visible: sky.round; anchors.centerIn: parent
                width: parent.width-12; height: width; radius: width/2
                color: Qt.alpha(card.ink,.12); border.color: card.ink
            }
            Column {
                x: sky.picture?176:sky.round?35:18; width: parent.width-x-(sky.round?35:15)
                y: sky.round?(parent.height-height)/2:sky.compact?10:17; spacing: 3
                Tag {
                    width: parent.width
                    text: sky.time?Qt.formatDateTime(card.now,"ddd dd MMM  ·  hh:mm"):card.report.place || card.query || "Weather"
                }
                Label {
                    width: parent.width
                    font.pixelSize: card.report.temperature===undefined?16:sky.compact?27:card.combined?52:39
                    text: card.report.temperature===undefined ? card.report.message || "Set city in widgets" : card.report.temperature+"°C"
                }
                Label {
                    width: parent.width; color: Theme.muted; font.pixelSize: 14
                    text: card.report.condition || "Open-Meteo"
                }
            }
            Row {
                visible: sky.forecast; x: 15; y: 108; spacing: 6
                Repeater {
                    model: (card.typeId==="weather_hourly" ? card.report.hours : card.report.days) || []
                    Label { required property string modelData; width: 78; font.pixelSize: 13; text: modelData; color: card.ink }
                }
            }
            Loader {
                active: card.combined; x: 4; y: 119; width: parent.width-8; height: 115
                sourceComponent: Equalizer { mode:"split"; ink:card.ink; levels:card.dataSource?.levels || []; sample:card.preview }
            }
        }
    }
    Component {
        id: github
        Column {
            leftPadding: 19; topPadding: 17; spacing: 7
            Tag { width: parent.width-38; text: "GitHub  /  "+(card.query || "Public activity") }
            Grid {
                columns: 14; spacing: 4
                Repeater {
                    model: 28
                    Rectangle {
                        required property int index
                        width: 14; height: 20; radius: 3
                        color: Qt.alpha(card.ink,Math.min(1,.12+.22*(card.report.activity?.[index] || 0)))
                    }
                }
            }
            Label {
                width: parent.width-38; font.pixelSize: 13
                text: card.report.activity?"28 days · Latest 50 public events":card.report.message || "Set a username in widgets"
            }
        }
    }
    Component {
        id: action
        Item {
            id: shortcut
            readonly property string key: card.typeId
            readonly property string caption: {
                const q=card.quick
                switch(key) {
                case "wifi_pill": return q?.wifi ? q.ssid || "On" : "Off"
                case "bluetooth_pill": return q?.bluetooth ? q.blue?.connectedName || "On" : "Off"
                case "mic_pill": return q?.audio?.micMuted?"Muted":"Microphone"
                case "volume_mute_pill": return q?.muted?"Muted":q?.volume>=0?q.volume+"%":"Sound"
                case "dark_mode_pill": return !q?.appScheme?"Scheme unavailable":q.appScheme==="prefer-dark"?"Dark apps":"Default apps"
                case "screen_record_pill": return card.shell?.recordingState===1?"Stop · "+card.shell.recordingSeconds+" s":card.shell?.recordingState===3?"Stop sharing":card.shell?.recordingState===2?"Saving…":"Open capture tools"
                case "search_pill": case "android_search_bar": return "Search apps…"
                case "ai_chat": return "Ask a question…"
                case "quick_actions": return "Open quick settings"
                case "email_inbox": case "email_inbox_2x1": return card.mail<0?"Read inbox":card.mail+" new · Maildir"
                case "easy_effects_pill": return q?.hasTool("effects")?"Toggle bypass":"EasyEffects unavailable"
                default: return q?.hasTool("effects")?(card.spec.text || "Choose a preset"):"EasyEffects unavailable"
                }
            }
            Column {
                anchors.centerIn: parent; width: parent.width-36; spacing: 6
                Tag { width: parent.width; text: (card.info?.name || "").replace(/ (Pill|\().*/,"") }
                Label { width: parent.width; font.pixelSize: 22; text: shortcut.caption }
            }
            MouseArea {
                anchors.fill: parent; enabled: card.live
                cursorShape: Qt.PointingHandCursor
                readonly property bool effect: shortcut.key.startsWith("easyeffects_") || shortcut.key==="easy_effects_pill"
                acceptedButtons: effect ? Qt.LeftButton | Qt.RightButton : Qt.LeftButton
                hoverEnabled: effect
                ToolTip.visible: effect && containsMouse
                ToolTip.delay: 600
                ToolTip.text: "Right-click to manage presets"
                onClicked: mouse => {
                    if (mouse.button===Qt.RightButton && effect) { card.openPanel(effectWindow); return }
                    switch(shortcut.key) {
                    case "wifi_pill": card.quick?.toggle("wifi"); break
                    case "bluetooth_pill": card.quick?.toggle("bluetooth"); break
                    case "mic_pill": card.quick?.audio?.toggleMic(); break
                    case "volume_mute_pill": card.quick?.toggle("muted"); break
                    case "dark_mode_pill": card.quick?.toggle("app-scheme"); break
                    case "screen_record_pill": if (card.shell?.recordingState) card.shell.stopRecording(); else card.shell?.openCapture(); break
                    case "search_pill": case "android_search_bar": card.shell?.toggle("launcher"); break
                    case "ai_chat": card.openPanel(chatWindow); break
                    case "email_inbox": case "email_inbox_2x1": card.openPanel(mailWindow); break
                    case "quick_actions": card.shell?.toggle("quick"); break
                    case "easy_effects_pill": card.quick?.openTool("effects-toggle"); break
                    default: if (card.spec.text) card.quick?.loadEffect(card.spec.text); else card.openPanel(effectWindow)
                    }
                }
            }
        }
    }
}
