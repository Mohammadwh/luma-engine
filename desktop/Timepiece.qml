pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: dial
    required property string design
    required property color ink
    required property bool preview
    property date now: new Date()
    readonly property int hour: now.getHours()
    readonly property int minute: now.getMinutes()
    readonly property int second: now.getSeconds()
    readonly property bool grid: ["clock_flex","grid_card_clock"].includes(design)
    readonly property bool words: ["clock_word","nagasaki_text"].includes(design)
    readonly property bool digital: grid || words || ["clock_digital","clock_hori","clock_ios","clock_nothing",
        "clock_expressive_card","nothing_wheel_clock","clock_wearos","wearos_arc_clock","triple_ring_clock"].includes(design)
    readonly property bool flower: design.startsWith("scallop") || design === "clock_cookie"
    readonly property bool rings: ["clock_wearos","wearos_arc_clock","triple_ring_clock","concentric_clock","nothing_wheel_clock"].includes(design)
    readonly property bool dots: design.includes("nothing") || design==="scallop_dot_clock"
    readonly property color heading: dots ? ink : WidgetCatalog.heading(ink)
    readonly property color foreground: dots ? "#fffafa" : Theme.text
    readonly property string digits: Qt.formatTime(now,Theme.options.clock12 ? "hhmm AP" : "hhmm").slice(0,4)
    function word(n) {
        const small=["zero","one","two","three","four","five","six","seven","eight","nine","ten","eleven","twelve","thirteen","fourteen","fifteen","sixteen","seventeen","eighteen","nineteen"]
        if (n<20) return small[n]
        return ["","","twenty","thirty","forty","fifty"][Math.floor(n/10)] + (n%10 ? " "+small[n%10] : "")
    }
    Timer {
        running: dial.visible && !dial.preview
        interval: 1000; repeat: true
        onTriggered: dial.now=new Date()
    }
    Canvas {
        id: clock
        anchors.fill: parent
        Connections {
            target: dial
            function onNowChanged() { clock.requestPaint() }
            function onInkChanged() { clock.requestPaint() }
            function onDesignChanged() { clock.requestPaint() }
        }
        onPaint: {
            const c=getContext("2d"), pi=Math.PI, name=dial.design
            c.reset(); c.clearRect(0,0,width,height)
            c.translate(width/2,height/2)
            function polar(t,r) { return [r*Math.sin(t*2*pi),-r*Math.cos(t*2*pi)] }
            function segment(t,a,b,w,col) {
                const p=polar(t,a),q=polar(t,b)
                c.beginPath(); c.moveTo(p[0],p[1]); c.lineTo(q[0],q[1])
                c.strokeStyle=col; c.lineWidth=w; c.lineCap="round"; c.stroke()
            }
            c.beginPath()
            for(let i=0;i<360;i++) {
                const r=112+(dial.flower ? 6*Math.cos((name==="clock_cookie"?12:18)*i*pi/180) : 0)
                const p=polar(i/360,r)
                if(i===0)c.moveTo(p[0],p[1]);else c.lineTo(p[0],p[1])
            }
            c.closePath()
            c.fillStyle=dial.dots?"#101012":Qt.tint(Theme.base,Qt.alpha(dial.ink,dial.flower ? .34 : .13))
            if(!dial.grid && name!=="clock_hori" && name!=="clock_ios") c.fill()
            if(dial.rings) {
                const parts=[(dial.hour%12+dial.minute/60)/12,dial.minute/60,dial.second/60]
                const colors=[dial.ink,"#ffe398","#9bead4"]
                for(let j=0;j<(name==="wearos_arc_clock"?2:3);j++) {
                    const r=104-j*(name==="triple_ring_clock"?12:9)
                    c.beginPath(); c.arc(0,0,r,0,2*pi); c.strokeStyle="#2affffff";c.lineWidth=6;c.stroke()
                    c.beginPath();c.arc(0,0,r,-pi/2,parts[j]*2*pi-pi/2)
                    c.strokeStyle=colors[j]; c.lineCap="round"; c.stroke()
                }
            }
            if(dial.digital && !dial.dots) return
            const count=name==="month_clock"?new Date(dial.now.getFullYear(),dial.now.getMonth()+1,0).getDate():60
            for(let i=0;i<count;i++) {
                const major=i%5===0, tick=dial.rings?77:96
                if(name==="month_clock") segment(i/count,89,99,5,i===dial.now.getDate()-1?"#ff945c":dial.ink)
                else if(name==="scallop_number_clock" || name==="clock_nagasaki") {
                    if(!major) continue
                    const p=polar(i/60,88)
                    c.fillStyle=dial.foreground; c.font=name==="clock_nagasaki"?"19px serif":"bold 15px sans-serif"
                    c.textAlign="center"; c.textBaseline="middle";c.fillText(String(i/5||12),p[0],p[1])
                } else segment(i/60,tick-(dial.dots?0.1:major?9:2),tick,major?4:2,major?dial.ink:"#75ffffff")
            }
            if(dial.digital)return
            segment((dial.hour+dial.minute/60)/12,-5,51,name==="clock_dial"?7:12,dial.ink)
            segment((dial.minute+dial.second/60)/60,-8,73,6,dial.foreground)
            segment(dial.second/60,-14,83,2,"#ff795f")
            segment(0,0,.1,10,"#ff795f")
            if(name==="circle_pointer_clock")segment(dial.minute/60,74,75,18,dial.ink)
        }
    }
    Grid {
        visible: dial.grid
        anchors.centerIn: parent
        columns: 2; spacing: 5
        Repeater {
            model: dial.grid ? 4 : 0
            Rectangle {
                required property int index
                width: 111; height: 111
                radius: dial.design==="clock_flex" ? (index===1||index===2 ? 55:22) : 14
                color: index===1||index===2 ? dial.ink : Theme.panel
                Text {
                    anchors.centerIn: parent
                    text: dial.digits[parent.index]
                    color: parent.index===1||parent.index===2 ? Theme.inkFor(dial.ink) : Theme.text
                    font.pixelSize: 77; font.bold: true
                }
            }
        }
    }
    Column {
        visible: dial.digital && !dial.grid
        anchors.centerIn: parent
        width: dial.rings?148:201
        spacing: 6
        Text {
            width: parent.width; horizontalAlignment: Text.AlignHCenter
            text: Qt.formatDate(dial.now,dial.design==="clock_ios"?"dddd, d MMMM":"ddd · dd MMM").toUpperCase()
            font.pixelSize: 13; font.letterSpacing: 1.4; color: dial.heading
        }
        Text {
            width: parent.width; height: dial.words || dial.design==="clock_expressive_card" ? 112:68
            font.pixelSize: dial.words ? 29 : dial.design==="clock_ios"?76:60
            font.family: dial.dots ? "monospace" : dial.design==="nagasaki_text"?"serif":Theme.fontFamily
            font.weight: dial.design==="clock_hori"?Font.Light:Font.Bold
            fontSizeMode: Text.Fit; minimumPixelSize: 13; wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
            color: dial.foreground
            text: dial.words ? dial.word(dial.hour%12||12)+"\n"+(dial.minute?dial.word(dial.minute):"o’clock")
                : dial.digits.slice(0,2)+(dial.design==="clock_expressive_card"?"\n":":")+dial.digits.slice(2)
        }
        Text {
            width: parent.width; horizontalAlignment: Text.AlignHCenter
            color: dial.heading; font.pixelSize: 13
            text: Qt.formatTime(dial.now,Theme.options.clock12?"ss AP":"ss")+" s"
        }
    }
}
