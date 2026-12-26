pragma ComponentBehavior: Bound
import QtQuick

// The settings canvas and desktop share the same visual components. Only
// live desktop faces subscribe to data. The face itself is display-only.
Item {
    id: face
    required property var spec
    property bool preview: false
    readonly property var resolved: WidgetCatalog.resolved(spec)
    readonly property var detail: WidgetCatalog.byKey[spec?.kind]
    readonly property string kind: resolved.kind || ""
    readonly property int finish: spec?.style ?? 0
    readonly property bool monochrome: spec?.design === "nothing"
    readonly property color accent: spec?.color || (monochrome ? "#f8f8f7" : Theme.accent)
    readonly property color marker: monochrome ? (spec?.color || "#ff5149") : bright
    readonly property color surface: monochrome ? "#111113" : Theme.panel
    readonly property color bright: Qt.hsla(Math.max(0,accent.hslHue),accent.hslSaturation,
                                           Math.max(monochrome ? .62 : .74,accent.hslLightness),1)
    readonly property bool clear: finish === 2 && !Theme.contrast
    readonly property bool darkCard: monochrome && !clear
    readonly property color heading: darkCard ? bright : WidgetCatalog.heading(bright)
    readonly property var provider: typeof widgetData !== "undefined" ? widgetData : null
    readonly property string subscription: !preview && visible && provider &&
        (kind.startsWith("eq_") || ["waveform","spectrum","media","system","metric"].includes(kind))
        ? (kind === "metric" ? "system" : kind === "eq_line" ? "waveform" : kind.startsWith("eq_") ? "spectrum" : kind) : ""
    property bool ready: false
    property string watching: ""
    function subscribe(next) {
        if (watching === next) return;
        if (provider && watching) provider.watch(watching,false);
        watching = next;
        if (provider && next) provider.watch(next,true);
    }
    onSubscriptionChanged: if (ready) subscribe(subscription)
    Component.onCompleted: { ready = true; subscribe(subscription); }
    Component.onDestruction: { ready = false; subscribe(""); }
    implicitWidth: WidgetCatalog.faceWidth(spec?.kind)
    implicitHeight: WidgetCatalog.faceHeight(spec?.kind)
    property date now: new Date()
    Timer {
        interval: face.kind === "calendar" ? 15000 : 1000
        running: !face.preview && face.visible && ["clock","goodnight","analog","calendar"].includes(face.kind)
        repeat: true
        onTriggered: {
            const next = new Date();
            if (face.kind === "analog" || Theme.options.clockSeconds || Math.floor(next.getTime()/60000) !== Math.floor(face.now.getTime()/60000))
                face.now = next;
        }
    }

    Rectangle {
        id: backing
        anchors.fill: parent
        visible: !face.clear
        radius: Theme.radius + 10
        color: face.finish === 0 ? Qt.alpha(face.surface,Theme.contrast ? 1 : Theme.liquid ? .47 : .77) : face.surface
        border.color: Theme.line
        GlassPane { previewBackdrop: true; visible: Theme.liquid && face.finish === 0 && !face.monochrome }
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: face.monochrome ? "#15ffffff" : Qt.alpha(face.accent,.23) }
                GradientStop { position: 1; color: Qt.alpha(face.accent,.01) }
            }
            visible: face.finish === 0
        }
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: "transparent"
            border.color: Qt.alpha(face.bright,face.finish === 0 ? .24 : .12)
        }
    }
    component Ink: Text {
        font.family: Theme.fontFamily
        font.pixelSize: 15
        textFormat: Text.PlainText
        color: face.darkCard ? "#fcfcfc" : Theme.text
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    component Kicker: Ink {
        font.pixelSize: 11
        font.letterSpacing: face.monochrome ? 2 : 1.6
        font.family: face.monochrome ? "monospace" : Theme.fontFamily
        font.weight: Font.DemiBold
        color: face.heading
    }
    Loader {
        objectName: "widget-face-" + face.spec?.kind
        anchors.fill: parent
        sourceComponent: {
            if (face.kind.startsWith("eq_")) return equalizer
            if (face.kind === "dial") return timepiece
            if (face.detail && (["metric","devices","action","github","weather","media"].includes(face.kind)
                || ["photo_weather_2x1","photo_minimal_temp_2x1"].includes(face.detail.id))) return nativeCard
            switch (face.kind) {
            case "goodnight": return greeting
            case "waveform": return scope
            case "clock": return clock
            case "analog": return analog
            case "calendar": return calendar
            case "spectrum": return spectrum
            case "system": return system
            case "media": return media
            case "text": return note
            default: return face.extra[WidgetCatalog.family(face.kind)] || null
            }
        }
    }
    Component {
        id: equalizer
        Equalizer {
            mode: face.kind.slice(3)
            ink: face.spec.color || face.bright
            sample: face.preview
            levels: face.preview ? [] : ((mode === "line" ? face.provider?.waveform : face.provider?.levels) || [])
        }
    }
    Component {
        id: timepiece
        Timepiece { design: face.detail.id; ink: face.bright; preview: face.preview }
    }
    Component {
        id: nativeCard
        NativeCard {
            spec: face.resolved
            info: face.detail
            preview: face.preview
            ink: face.bright
            dataSource: face.provider
        }
    }
    readonly property var extra: ({Capture: captureCard, Photo: photoCard, System: systemCard, Planner: plannerCard, Decor: decorCard, Feed: feedCard})
    Component {
        id: captureCard
        CaptureFace { preview: face.preview; bright: face.heading }
    }
    Component {
        id: photoCard
        PhotoFace { spec: face.resolved; preview: face.preview; bright: face.bright; accent: face.accent }
    }
    Component {
        id: systemCard
        SystemFace { spec: face.resolved; preview: face.preview; bright: face.bright; accent: face.accent }
    }
    Component {
        id: plannerCard
        PlannerFace {
            spec: face.resolved; preview: face.preview; bright: face.bright; accent: face.accent
        }
    }
    Component {
        id: decorCard
        DecorFace { spec: face.resolved; preview: face.preview; bright: face.bright; accent: face.accent }
    }
    Component {
        id: feedCard
        FeedFace { spec: face.resolved; preview: face.preview; bright: face.heading; accent: face.accent }
    }
    Component {
        id: greeting
        Item {
            id: greetingBox
            readonly property color ink: face.spec.color || (face.darkCard || !Theme.light ? "#e9eaec" : Theme.text)
            readonly property int hour: face.now.getHours()
            Column {
                anchors.centerIn: parent
                spacing: 24
                Rectangle { anchors.horizontalCenter: parent.horizontalCenter; width: 2; height: 70; color: greetingBox.ink }
                Repeater {
                    model: ["GOOD",greetingBox.hour < 5 || greetingBox.hour >= 21 ? "NIGHT" :
                        greetingBox.hour < 12 ? "MORNING" : greetingBox.hour < 17 ? "AFTERNOON" : "EVENING"]
                    Text {
                        required property string modelData
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: modelData; color: greetingBox.ink
                        font.family: Theme.fontFamily; font.pixelSize: 26; font.letterSpacing: 10; font.weight: Font.Medium
                    }
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: Qt.locale("en_US").toString(face.now,"ddd").toUpperCase()
                    color: greetingBox.ink
                    font.family: "monospace"; font.bold: true; font.pixelSize: 82; font.letterSpacing: 18
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: Qt.locale("en_US").toString(face.now,"dd MMMM").toUpperCase()
                    color: greetingBox.ink; font.pixelSize: 22; font.letterSpacing: 4; font.weight: Font.DemiBold
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: Qt.formatTime(face.now, Theme.options.clock12 ? "hh:mm AP" : "hh:mm")
                    color: greetingBox.ink; font.pixelSize: 22; font.letterSpacing: 3
                }
                Rectangle { anchors.horizontalCenter: parent.horizontalCenter; width: 2; height: 70; color: greetingBox.ink }
            }
        }
    }
    Component {
        id: scope
        Canvas {
            id: line
            readonly property var samples: face.preview ? [] : face.provider?.waveform || []
            readonly property color stroke: face.spec.color || face.bright
            property real phase: 0
            onStrokeChanged: requestPaint()
            onSamplesChanged: requestPaint()
            onVisibleChanged: if (visible) requestPaint()
            Timer {
                running: line.visible && !face.preview && Theme.animations && !line.samples.length
                repeat: true; interval: 50
                onTriggered: { line.phase += .09; line.requestPaint() }
            }
            onPaint: {
                const c = getContext("2d")
                c.reset()
                c.clearRect(0,0,width,height)
                const dx = (width-8)/63
                function y(i) {
                    const v = samples.length ? samples[i] : Math.sin(i*.48+phase)*(face.preview ? .78 : .14)
                    return height/2 - v*height*.45*Math.sin(i*Math.PI/63)
                }
                c.beginPath()
                c.moveTo(4,height/2)
                for (let i=1;i<63;i++) c.quadraticCurveTo(4+i*dx,y(i),4+(i+.5)*dx,(y(i)+y(i+1))/2)
                c.lineTo(width-4,height/2)
                c.lineCap="round"
                c.strokeStyle=stroke
                c.globalAlpha=.16; c.lineWidth=9; c.stroke()
                c.globalAlpha=1; c.lineWidth=3; c.stroke()
            }
        }
    }
    Component {
        id: clock
        Item {
            readonly property bool night: face.now.getHours() < 6 || face.now.getHours() >= 19
            Kicker {
                x: 21; y: 17
                text: Qt.formatDate(face.now,"dddd").toUpperCase()
            }
            Icon {
                name: parent.night ? "moon" : "sun"
                anchors { right: parent.right; rightMargin: 21; top: parent.top; topMargin: 16 }
                size: 18; color: face.heading
            }
            Ink {
                x: 18; y: 30; height: 78; width: parent.width - 36
                text: Qt.formatTime(face.now, (Theme.options.clock12 ? "h:mm" : "hh:mm") +
                                    (Theme.options.clockSeconds ? ":ss" : "") + (Theme.options.clock12 ? " AP" : ""))
                font.pixelSize: 65; font.weight: Font.Medium
                font.letterSpacing: -2
                minimumPixelSize: 34
                fontSizeMode: Text.Fit
            }
            Ink {
                x: 21; y: 109
                color: Theme.muted
                text: Qt.formatDate(face.now, "d MMMM yyyy")
            }
        }
    }
    Component {
        id: analog
        Item {
            // The face is cached. Only the three hands rotate as time advances.
            Item {
                id: dial
                x: 16; y: 16; width: 118; height: 118
                readonly property real second: face.now.getSeconds()
                readonly property real minute: face.now.getMinutes() + second/60
                readonly property real hour: face.now.getHours()%12 + minute/60
                Rectangle {
                    anchors.fill: parent; radius: 59
                    color: face.monochrome ? "#080808" : Qt.alpha(Theme.base,.7)
                    border.color: Qt.alpha(face.bright,.16)
                }
                Repeater {
                    model: 60
                    Item {
                        required property int index
                        anchors.fill: parent
                        rotation: index*6
                        Rectangle {
                            readonly property bool major: parent.index%5 === 0
                            y: major ? 6 : 8
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: major ? 4 : 2
                            height: face.monochrome ? width : major ? 9 : 3
                            radius: 2
                            color: major ? "#f5f5f5" : "#80ffffff"
                        }
                    }
                }
                Repeater {
                    model: 3
                    Item {
                        id: hand
                        required property int index
                        objectName: "analog-hand-" + index
                        anchors.fill: parent
                        rotation: index === 0 ? dial.hour*30 : index === 1 ? dial.minute*6 : dial.second*6
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: hand.index === 0 ? 30 : hand.index === 1 ? 17 : 10
                            height: 63-y + (hand.index === 2 ? 8 : 0)
                            width: hand.index === 0 ? 6 : hand.index === 1 ? 4 : 2
                            radius: width/2
                            color: hand.index === 2 ? face.marker : "#fafafa"
                        }
                    }
                }
                Rectangle {
                    anchors.centerIn: parent; width: 11; height: 11; radius: 6
                    color: face.marker
                    Rectangle { anchors.centerIn: parent; width: 3; height: 3; radius: 2; color: "#181818" }
                }
            }
            Column {
                x: 152; width: parent.width-x-14; spacing: 4
                anchors.verticalCenter: parent.verticalCenter
                Kicker {
                    width: parent.width
                    text: Qt.formatDate(face.now,"dddd").toUpperCase()
                }
                Ink {
                    width: parent.width
                    text: Qt.formatTime(face.now,Theme.options.clock12 ? "h:mm AP" : "hh:mm")
                    font.pixelSize: 35; font.weight: Font.Medium
                    font.letterSpacing: -1
                    minimumPixelSize: 18; fontSizeMode: Text.HorizontalFit
                }
                Ink {
                    width: parent.width
                    text: Qt.formatDate(face.now,"d MMM yyyy")
                    color: face.darkCard ? "#bcbfce" : Theme.muted; font.pixelSize: 14
                }
            }
        }
    }
    Component {
        id: calendar
        Item {
            id: month
            readonly property int year: face.now.getFullYear()
            readonly property int current: face.now.getMonth()
            readonly property int count: new Date(year,current + 1,0).getDate()
            readonly property int first: Qt.locale().firstDayOfWeek % 7
            readonly property int offset: (new Date(year,current,1).getDay() - first + 7) % 7
            readonly property var eventDays: {
                const days = {}
                const online = face.preview ? [] : Array.from(face.provider?.onlineEvents || [])
                for (const item of online.concat(Array.from(face.spec.events || []))) {
                    const date = new Date(item.at)
                    if (date.getFullYear() === year && date.getMonth() === current)
                        days[date.getDate()] = true
                }
                return days
            }
            Timer {
                running: !face.preview && face.visible && !!face.provider
                interval: 30000
                repeat: true
                triggeredOnStart: true
                onTriggered: face.provider?.refreshCalendar(false)
            }
            Ink {
                x: 20; y: 14; font.pixelSize: 19; font.weight: Font.DemiBold
                text: Qt.formatDate(face.now, "MMMM")
            }
            Kicker {
                anchors { right: parent.right; rightMargin: 21; top: parent.top; topMargin: 21 }
                text: month.year
            }
            Grid {
                x: 18; y: 46; columns: 7
                Repeater {
                    model: 49
                    Item {
                        required property int index
                        width: 36; height: 26
                        readonly property int number: index - 6 - month.offset
                        readonly property bool today: number === face.now.getDate()
                        Rectangle {
                            anchors.centerIn: parent; width: 25; height: 25; radius: 13
                            visible: parent.today; color: face.bright
                        }
                        Rectangle {
                            objectName: "calendar-dot-" + parent.number
                            visible: parent.number > 0 && !!month.eventDays[parent.number]
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 21; width: 4; height: 4; radius: 2
                            color: parent.today ? "#101427" : face.heading
                        }
                        Ink {
                            anchors.centerIn: parent
                            text: parent.index < 7 ? Qt.locale().dayName((month.first+parent.index)%7,Locale.ShortFormat).slice(0,3)
                                  : parent.number > 0 && parent.number <= month.count ? parent.number : ""
                            color: parent.today ? "#0e101a" : parent.index < 7 ? face.heading : Theme.text
                            font.pixelSize: parent.index < 7 ? 11 : 13
                            font.weight: parent.today || parent.index < 7 ? Font.Bold : Font.Normal
                        }
                    }
                }
            }
        }
    }
    Component {
        id: spectrum
        Item {
            id: analyzer
            readonly property var values: face.preview ?
                [8,12,30,49,38,70,65,44,12,29,50,77,92,68,41,17,31,54,61,50,28,23,44,39,28,22,16,21,38,26,13,8] :
                (face.provider?.levels || [])
            Kicker {
                x: 20; y: 17
                text: "SPECTRUM"
            }
            Ink {
                anchors { right: parent.right; rightMargin: 20; top: parent.top; topMargin: 16 }
                font.pixelSize: 12; color: Theme.muted
                text: face.preview ? "Preview" : (face.provider?.audioStatus ?? "Unavailable")
            }
            Loader {
                active: face.monochrome
                x: 17; y: 43; width: 253; height: 85
                sourceComponent: Component {
                    Canvas {
                        readonly property var levels: analyzer.values
                        readonly property color lit: face.bright
                        onLevelsChanged: requestPaint()
                        onLitChanged: requestPaint()
                        onPaint: {
                            const ctx = getContext("2d")
                            ctx.reset()
                            ctx.clearRect(0,0,width,height)
                            for (let i = 0; i < 32; ++i) {
                                const total = Math.round((levels[i] || 0)/10)
                                for (let j = 0; j <= 10; ++j) {
                                    const on = j <= total
                                    ctx.fillStyle = on ? (j === total ? lit : "#f3f3f3") : "#25ffffff"
                                    ctx.beginPath()
                                    ctx.arc(2.5+i*8,82.5-j*8,2.5,0,2*Math.PI,false)
                                    ctx.fill()
                                }
                            }
                        }
                    }
                }
            }
            Row {
                visible: !face.monochrome
                x: 17; y: 41; height: 93; spacing: 3
                Repeater {
                    model: 32
                    Rectangle {
                        required property int index
                        anchors.verticalCenter: parent.verticalCenter
                        readonly property bool mirror: face.spec.design === "mirrored"
                        readonly property int band: mirror ? Math.floor(Math.abs(index - 15.5))*2 : index
                        readonly property real level: face.monochrome ? 0 : mirror
                            ? Math.max(analyzer.values[band] || 0, analyzer.values[band+1] || 0)/100
                            : (analyzer.values[band] || 0)/100
                        width: 5; radius: 2.5
                        height: 5 + level*86
                        color: mirror ? Qt.tint(face.bright,Qt.alpha("#ff9064",1-band/31))
                                      : Qt.tint(face.bright,Qt.alpha(face.accent,.28*(1-level)))
                        opacity: .64 + .36*level
                        Behavior on height {
                            enabled: Theme.animations && !face.preview
                            NumberAnimation { duration: 50; easing.type: Easing.OutQuad }
                        }
                    }
                }
            }
        }
    }
    Component {
        id: system
        Row {
            Repeater {
                model: 2
                Item {
                    id: meter
                    required property int index
                    width: 144; height: 150
                    readonly property int value: face.preview ? (index ? 64 : 35) :
                        (index ? (face.provider?.memory ?? -1) : (face.provider?.cpu ?? -1))
                    readonly property color stroke: index ? Qt.tint(face.bright,"#54ffffff") : face.bright
                    onValueChanged: dial.requestPaint()
                    onStrokeChanged: dial.requestPaint()
                    Canvas {
                        id: dial
                        width: 104; height: 104
                        anchors.centerIn: parent
                        readonly property bool dotted: face.monochrome
                        onDottedChanged: requestPaint()
                        onPaint: {
                            const ctx = getContext("2d")
                            ctx.reset()
                            ctx.clearRect(0,0,width,height)
                            if (dotted) {
                                for (let i = 0; i < 40; ++i) {
                                    const angle = i*Math.PI/20 - Math.PI/2
                                    ctx.fillStyle = i < Math.round(meter.value*.4) ? meter.stroke : "#36ffffff"
                                    ctx.beginPath()
                                    ctx.arc(52+46*Math.cos(angle),52+46*Math.sin(angle),2.5,0,Math.PI*2,false)
                                    ctx.fill()
                                }
                                return
                            }
                            ctx.lineWidth = 7
                            ctx.lineCap = "round"
                            for (let part = 0; part <= 1; ++part) {
                                if (part && meter.value <= 0) continue;
                                ctx.strokeStyle = part ? meter.stroke : "#25ffffff"
                                ctx.beginPath()
                                ctx.arc(52,52,46,.5*Math.PI,(.5 + (part ? meter.value/50 : 2))*Math.PI,false)
                                ctx.stroke()
                            }
                        }
                    }
                    Ink {
                        anchors { centerIn: parent; verticalCenterOffset: -9 }
                        text: meter.value >= 0 ? meter.value + "%" : "—"
                        font.pixelSize: 22; font.weight: Font.DemiBold
                        font.family: face.monochrome ? "monospace" : Theme.fontFamily
                    }
                    Kicker {
                        anchors { centerIn: parent; verticalCenterOffset: 13 }
                        text: meter.index ? "RAM" : "CPU"
                    }
                }
            }
        }
    }
    Component {
        id: media
        Item {
            id: song
            readonly property string track: face.provider?.title || ""
            readonly property bool active: !!face.provider?.playing
            Rectangle {
                x: 18; y: 33; width: 84; height: 84; radius: 42
                gradient: Gradient {
                    GradientStop { position: 0; color: face.monochrome ? "#373739" : Qt.tint(Theme.base, Qt.alpha(face.accent,.6)) }
                    GradientStop { position: 1; color: "#0c0e14" }
                }
                Repeater {
                    model: 5
                    Rectangle {
                        required property int index
                        anchors.centerIn: parent; width: 82-index*8; height: width; radius: width/2
                        color: "transparent"
                        border.color: Qt.alpha(face.bright,index ? .14 : .4)
                    }
                }
                Rectangle {
                    anchors.centerIn: parent; width: 40; height: 40; radius: 20
                    color: face.monochrome ? "#f3f3f3" : face.bright
                    Icon { anchors.centerIn: parent; name: "music"; color: Theme.base; size: 20; stroke: 2.15; visible: !face.monochrome }
                    Rectangle { anchors.centerIn: parent; width: 9; height: 9; radius: 5; color: face.surface; visible: face.monochrome }
                }
                Rectangle {
                    visible: face.monochrome
                    width: 9; height: 9; radius: 5
                    x: 60; y: 16
                    color: face.preview || song.active ? face.marker : "#aaaaaa"
                }
            }
            Column {
                x: 119; width: parent.width - x - 15
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                Kicker {
                    text: face.preview || song.active ? "NOW PLAYING" : song.track ? "PAUSED" : "MEDIA"
                }
                Ink {
                    width: parent.width; maximumLineCount: 2; wrapMode: Text.Wrap
                    text: face.preview ? "Your music" : song.track || (song.active ? "Playing" : "Nothing playing")
                    horizontalAlignment: Text.AlignLeft
                    font.pixelSize: 15; font.weight: Font.Medium
                }
                Ink {
                    width: parent.width; color: face.darkCard ? "#bcbfce" : Theme.muted; font.pixelSize: 13
                    text: face.preview ? "Artist" : face.provider?.artist || (song.active || song.track ? "" : "Start a player")
                    visible: text.length > 0
                }
            }
        }
    }
    Component {
        id: note
        Item {
            Rectangle {
                x: 22; y: 21; width: 29; height: 4; radius: 2
                color: face.bright
            }
            Ink {
                anchors { left: parent.left; right: parent.right; top: parent.top; bottom: parent.bottom;
                          leftMargin: 21; rightMargin: 21; topMargin: 31; bottomMargin: 15 }
                text: face.spec?.text || (face.detail?.id === "quote" ? "Make each day count." : "Your note")
                wrapMode: Text.Wrap
                font.pixelSize: 24; font.weight: Font.Medium
                minimumPixelSize: 14; fontSizeMode: Text.Fit
            }
        }
    }
}
