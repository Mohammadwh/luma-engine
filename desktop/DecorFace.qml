pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: face
    required property var spec
    required property color accent
    required property color bright
    property bool preview: false
    implicitWidth: 288
    implicitHeight: 150
    readonly property string kind: spec?.kind || ""
    readonly property int variant: spec?.variant ?? 0
    readonly property bool minimal: spec?.style === 2 && !Theme.contrast
    property date now: new Date()
    Timer {
        running: face.visible && !face.preview && ["day","date","editorial"].includes(face.kind)
        interval: 15000
        repeat: true
        onTriggered: face.now = new Date()
    }

    component Ink: Text {
        font.family: Theme.fontFamily
        font.pixelSize: 14
        textFormat: Text.PlainText
        color: Theme.text
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
        style: face.minimal ? Text.Outline : Text.Normal
        styleColor: "#99090a13"
    }
    component Caption: Ink {
        color: face.bright
        font.pixelSize: 11
        font.weight: Font.DemiBold
        font.letterSpacing: 1.4
    }

    Loader {
        anchors.fill: parent
        sourceComponent: {
            switch (face.kind) {
            case "day": return progress
            case "date": return dateCard
            case "shape": return ornament
            case "editorial": return editorial
            case "japanese": return landscape
            default: return null
            }
        }
    }

    Component {
        id: dateCard
        Item {
            id: badge
            readonly property bool stamp: face.variant % 2 !== 0
            readonly property int mondayIndex: (face.now.getDay()+6)%7
            Rectangle {
                x: 17; y: 17; width: 87; height: badge.stamp ? 116 : 72
                radius: 16
                color: Qt.alpha(face.bright,.15)
                Ink {
                    anchors.fill: parent
                    horizontalAlignment: Text.AlignHCenter
                    color: face.bright
                    font.pixelSize: badge.stamp ? 62 : 54
                    font.weight: Font.DemiBold
                    text: Qt.formatDate(face.now,"dd")
                }
            }
            Caption {
                x: 120; y: badge.stamp ? 43 : 30; width: 152
                text: Qt.formatDate(face.now,"MMMM yyyy").toUpperCase()
            }
            Ink {
                x: 119; y: badge.stamp ? 61 : 47; width: 152; height: 35
                text: Qt.formatDate(face.now,"dddd")
                font.pixelSize: 25; font.weight: Font.Medium
                fontSizeMode: Text.Fit
                minimumPixelSize: 14
            }
            Row {
                visible: !badge.stamp
                x: 19; y: 101
                spacing: 6
                Repeater {
                    model: 7
                    Rectangle {
                        id: weekday
                        required property int index
                        readonly property bool today: index === badge.mondayIndex
                        height: 30; width: 30; radius: 15
                        color: today ? face.bright : Qt.alpha(Theme.text,.06)
                        Ink {
                            anchors.centerIn: parent
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            color: weekday.today ? Theme.base : Theme.text
                            style: Text.Normal
                            text: Qt.locale().dayName(weekday.index === 6 ? 0 : weekday.index+1,
                                                      Locale.ShortFormat).slice(0,2)
                        }
                    }
                }
            }
        }
    }

    Component {
        id: progress
        Item {
            id: day
            readonly property bool remaining: face.variant % 2 !== 0
            // Use local midnights so a daylight-saving transition can change the day length.
            readonly property double startMs: new Date(face.now.getFullYear(),face.now.getMonth(),face.now.getDate()).getTime()
            readonly property double endMs: new Date(face.now.getFullYear(),face.now.getMonth(),face.now.getDate()+1).getTime()
            readonly property double duration: remaining ? endMs-face.now.getTime() : face.now.getTime()-startMs
            readonly property real fraction: duration/(endMs-startMs)
            readonly property int minutes: remaining ? Math.ceil(duration/60000) : Math.floor(duration/60000)
            Caption { x: 20; y: 17; text: day.remaining ? "DAY REMAINING" : "DAY ELAPSED" }
            Icon {
                x: 248; y: 16; size: 19; color: face.bright
                name: face.now.getHours() < 6 || face.now.getHours() >= 19 ? "moon" : "sun"
            }
            Ink {
                x: 18; y: 34; height: 57
                text: Math.floor(day.fraction*100)+"%"
                font.pixelSize: 48; font.weight: Font.Medium; font.letterSpacing: -1
            }
            Ink {
                anchors.right: parent.right; anchors.rightMargin: 20
                y: 58
                text: Math.floor(day.minutes/60)+"h "+day.minutes%60+"m"
                color: Theme.muted
            }
            Row {
                x: 20; y: 95
                spacing: 3
                Repeater {
                    model: 36
                    Rectangle {
                        required property int index
                        width: 4; height: 32; radius: 2
                        color: index < Math.round(36*day.fraction) ? face.bright : Qt.alpha(Theme.text,.16)
                    }
                }
            }
        }
    }

    Component {
        id: editorial
        Item {
            id: printCard
            readonly property int layoutIndex: face.variant % 3
            Caption { x: 18; y: 16; text: Qt.formatDate(face.now,"dd MMMM").toUpperCase() }
            Caption {
                anchors.right: parent.right; anchors.rightMargin: 18
                y: 16; text: Qt.formatDate(face.now,"yyyy")
            }
            Rectangle { x: 18; y: 37; width: 252; height: 1; color: Qt.alpha(face.bright,.65) }
            Ink {
                x: 17; y: 42; width: 254; height: 82
                font.family: printCard.layoutIndex === 2 ? Theme.fontFamily : "serif"
                font.weight: printCard.layoutIndex === 2 ? Font.DemiBold : Font.Normal
                font.italic: printCard.layoutIndex === 1
                font.pixelSize: 49
                fontSizeMode: Text.Fit
                minimumPixelSize: 12
                wrapMode: Text.Wrap
                maximumLineCount: 4
                text: face.spec?.text || Qt.formatDate(face.now,"dddd")
            }
            Rectangle { x: 18; y: 130; width: 46; height: 3; color: face.bright }
            Rectangle { x: 69; y: 131; width: 201; height: 1; color: Theme.line }
        }
    }

    Component {
        id: landscape
        Item {
            id: scene
            readonly property int motif: face.variant%3
            readonly property string cjk: Qt.fontFamilies().find(f =>
                /Noto (Sans|Serif) (CJK JP|JP)|IPAex|Yu Mincho|Gothic|Hiragino|Source Han Serif JP/i.test(f)) || ""
            readonly property string latin: ["Dawn","Dusk","Moonlight"][motif]
            readonly property string lettering: ["朝焼け","夕暮れ","月光"][motif]
            Rectangle {
                x: 163; y: 15; width: 106; height: 106; radius: 53
                gradient: Gradient {
                    GradientStop { position: 0; color: ["#ffe4ae","#ffad86","#edf0ff"][scene.motif] }
                    GradientStop { position: 1; color: scene.motif === 1 ? "#e9535d" : face.bright }
                }
            }
            Canvas {
                id: mountain
                x: 107; y: 54; width: 170; height: 81
                readonly property color ink: face.bright
                onInkChanged: requestPaint()
                onPaint: {
                    const p = getContext("2d");
                    p.reset();
                    p.beginPath();
                    p.moveTo(0,75);
                    p.bezierCurveTo(41,63,69,44,91,5);
                    p.lineTo(108,5);
                    p.bezierCurveTo(127,41,141,54,170,70);
                    p.lineTo(170,81);
                    p.lineTo(0,81);
                    p.closePath();
                    const wash = p.createLinearGradient(0,0,0,83);
                    wash.addColorStop(0,"#101021");
                    wash.addColorStop(.64,"#22203c");
                    wash.addColorStop(1,"#0022203c");
                    p.fillStyle = wash; p.fill();
                    p.beginPath();
                    p.moveTo(76,28); p.lineTo(91,5); p.lineTo(108,5);
                    p.lineTo(119,24); p.lineTo(106,16); p.lineTo(96,36);
                    p.lineTo(95,21); p.lineTo(90,23); p.lineTo(89,17);
                    p.closePath(); p.fillStyle = "#fcfaff"; p.fill();
                    p.strokeStyle = ink; p.lineWidth = 1.3;
                    for (let i=0; i<4; i++) {
                        p.beginPath();
                        p.moveTo(46+i*10,66+i*4);
                        p.lineTo(150-i*13,66+i*4);
                        p.stroke();
                    }
                }
            }
            Ink {
                x: 16; y: 17; width: 138; height: 83
                font.family: scene.cjk || "serif"
                font.pixelSize: 40
                fontSizeMode: Text.Fit; minimumPixelSize: 11
                maximumLineCount: 4; wrapMode: Text.Wrap
                text: face.spec?.text || (scene.cjk ? scene.lettering : scene.latin)
            }
            Rectangle {
                x: 19; y: 108; width: 10; height: 10; radius: 2; color: "#ff725d"
            }
            Caption {
                x: 37; y: 104; width: 93; height: 18
                text: (scene.cjk || face.spec?.text) ? scene.latin.toUpperCase() : ["ASA","YŪ","TSUKI"][scene.motif]
            }
        }
    }

    Component {
        id: ornament
        Canvas {
            id: artwork
            readonly property int pattern: face.variant%6
            readonly property color ink: face.bright
            readonly property color pigment: face.accent
            onPatternChanged: requestPaint()
            onInkChanged: requestPaint()
            onPigmentChanged: requestPaint()
            onPaint: {
                const p = getContext("2d");
                const tau = 2*Math.PI;
                p.reset(); p.translate(width/2,height/2);
                p.strokeStyle = ink; p.fillStyle = pigment;
                p.lineWidth = 1.6; p.lineCap = "round";
                if (pattern === 0 || pattern === 4) {
                    const halo = p.createRadialGradient(0,0,12,0,0,67);
                    halo.addColorStop(0,ink); halo.addColorStop(.78,pigment);
                    halo.addColorStop(1,Qt.alpha(pigment,0));
                    p.fillStyle = halo;
                    p.beginPath(); p.arc(0,0,67,0,tau); p.fill();
                    if (pattern === 4) {
                        p.fillStyle = "#11101f";
                        p.beginPath(); p.arc(6,-4,45,0,tau); p.fill();
                        p.lineWidth = 1;
                        p.stroke();
                    } else {
                        p.rotate(-.27);
                        for (let k=0;k<4;k++) {
                            p.globalAlpha = .95-k*.17;
                            p.beginPath(); p.ellipse(-103-k*6,-21-k*4,206+k*12,42+k*8); p.stroke();
                        }
                        p.fillStyle = ink; p.globalAlpha = 1;
                        p.beginPath(); p.arc(110,15,5,0,tau); p.fill();
                    }
                } else if (pattern === 1) {
                    for (let k=0;k<16;k++) {
                        p.rotate(tau/16);
                        p.beginPath(); p.ellipse(-15,-62,30,61);
                        p.globalAlpha = .35; p.fill(); p.globalAlpha = .82; p.stroke();
                    }
                } else if (pattern === 2) {
                    for (let k=0;k<18;k++) {
                        p.globalAlpha = .25+k*.04;
                        p.beginPath();
                        p.moveTo(-124,19-k*2);
                        p.bezierCurveTo(-38,-128+k*6,33,124-k*6,124,-20+k*2);
                        p.stroke();
                    }
                } else {
                    for (let k=0;k<15;k++) {
                        p.globalAlpha = .28+k*.05;
                        p.beginPath();
                        if (pattern === 3) {
                            p.moveTo(-34+k*5,-58); p.lineTo(21+k*5,42); p.lineTo(-98+k*5,42);
                        } else {
                            p.moveTo(0,55); p.lineTo((k-7)*14,-58+Math.pow(k-7,2)*.7);
                        }
                        p.closePath(); p.stroke();
                    }
                }
            }
        }
    }
}
