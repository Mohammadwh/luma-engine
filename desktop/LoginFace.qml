pragma ComponentBehavior: Bound
import QtQuick

// SDDM supplies live controls via Main.qml. The Settings preview contains
// no text inputs or authentication callbacks.
Rectangle {
    id: face
    implicitWidth: 1600
    implicitHeight: 900
    property color accent: "#733ed0"
    property color surface: "#1c1b31"
    property color ink: "#f4f2ff"
    property url wallpaper: Qt.resolvedUrl("wallpaper.png")
    property int placement: 0
    property int style: 0
    property int dimming: 24
    property bool showClock: true
    property bool clock12: false
    property bool showPower: true
    property bool showAvatar: true
    property string previewName: "Luma"
    property Component signIn
    property Component footer
    readonly property bool preview: !signIn
    readonly property color soft: Qt.alpha(ink,.76)
    readonly property color line: Qt.alpha(ink,.24)
    readonly property color base: Qt.hsla(Math.max(0,surface.hslHue),surface.hslSaturation,
                                         Math.min(.24,surface.hslLightness),1)
    readonly property color tint: Qt.hsla(Math.max(0,accent.hslHue),accent.hslSaturation,.78,1)
    readonly property color solid: Qt.hsla(Math.max(0,accent.hslHue),accent.hslSaturation,
                                          Math.min(.45,Math.max(.33,accent.hslLightness)),1)
    readonly property color field: Qt.tint(base,"#60030913")
    readonly property real magnification: Math.max(.01, Math.min(preview ? width / 1500 : 1,
                                                       width / 480, height / (preview ? 845 : 640)))
    property date now: new Date()
    Timer {
        running: face.visible && face.showClock
        interval: 1000 * Math.max(1,60-face.now.getSeconds())
        repeat: true
        onTriggered: face.now = new Date()
    }
    onShowClockChanged: now = new Date()
    clip: true
    color: base
    Image {
        anchors.fill: parent
        source: face.wallpaper
        asynchronous: true
        autoTransform: true
        smooth: true
        fillMode: Image.PreserveAspectCrop
        sourceSize.width: face.preview ? 1000 : Math.min(4096,Math.ceil(Screen.width * Screen.devicePixelRatio))
    }
    Rectangle {
        anchors.fill: parent
        color: "#040611"
        opacity: Math.max(0,Math.min(80,face.dimming)) / 100
    }
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0; color: "#45040a17" }
            GradientStop { position: .42; color: face.style === 1 ? "#49030917" : "transparent" }
            GradientStop { position: 1; color: "#67030712" }
        }
    }
    component Label: Text {
        color: face.ink
        font.pixelSize: 15
        textFormat: Text.PlainText
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
    Item {
        id: plane
        width: face.width / face.magnification
        height: face.height / face.magnification
        scale: face.magnification
        transformOrigin: Item.TopLeft
        readonly property int margin: Math.min(40,Math.round(width*.028))
        readonly property int shift: (face.placement === 1 ? -1 : face.placement === 2 ? 1 : 0)
                                     * Math.max(0,Math.min(width*.23,(width-form.width)/2-margin))
        Column {
            id: clock
            visible: face.showClock
            spacing: 2
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.horizontalCenterOffset: plane.shift
            y: Math.max(8, Math.min(parent.height*.145,(form.y-height)*.75))
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                text: Qt.formatTime(face.now, face.clock12 ? "h:mm AP" : "HH:mm")
                font.pixelSize: Math.max(43,Math.min(90,Math.round(plane.height*.088)))
                font.weight: Font.Light
                font.letterSpacing: -2
                style: Text.Raised
                styleColor: "#50000000"
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                text: Qt.formatDate(face.now, "dddd, MMMM d")
                font.pixelSize: plane.height < 720 ? 17 : 21
                font.weight: Font.Medium
                style: Text.Raised
                styleColor: "#88000000"
            }
        }
        Rectangle {
            id: form
            width: 416
            height: face.showAvatar ? 342 : 230
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: plane.shift
            anchors.verticalCenterOffset: face.showClock ? 28 : 0
            radius: 28
            color: face.style === 1 ? "transparent" : face.style === 2 ? face.base : Qt.alpha(face.base,.72)
            border.color: face.style === 1 ? "transparent" : face.line
            Rectangle {
                anchors.fill: parent
                anchors.margins: 1
                radius: form.radius - 1
                visible: face.style === 0
                gradient: Gradient {
                    GradientStop { position: 0; color: Qt.alpha(face.tint,.21) }
                    GradientStop { position: .5; color: Qt.alpha(face.tint,.045) }
                    GradientStop { position: 1; color: "#13000000" }
                }
            }
            Rectangle {
                visible: face.showAvatar
                anchors.horizontalCenter: parent.horizontalCenter
                y: 30
                width: 100
                height: 100
                radius: 50
                border.color: "#62ffffff"
                gradient: Gradient {
                    GradientStop { position: 0; color: Qt.tint(face.solid,"#68ffffff") }
                    GradientStop { position: 1; color: face.solid }
                }
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 22; width: 30; height: width; radius: 15
                    color: "transparent"; border.color: "white"; border.width: 3
                }
                Item {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 57; width: 56; height: 21; clip: true
                    Rectangle {
                        width: parent.width; height: 44; radius: 22
                        color: "transparent"; border.color: "white"; border.width: 3
                    }
                }
            }
            Loader {
                width: 336
                height: 195
                anchors.horizontalCenter: parent.horizontalCenter
                y: face.showAvatar ? 140 : 28
                sourceComponent: face.preview ? sample : face.signIn
                focus: true
            }
        }
        Loader {
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width-2*plane.margin
            height: 44
            y: parent.height - height - Math.min(32,plane.height*.033)
            sourceComponent: face.preview ? sampleFooter : face.footer
        }
    }
    Component {
        id: sample
        Item {
            Label {
                text: face.previewName || "Luma"
                width: parent.width; height: 45
                horizontalAlignment: Text.AlignHCenter
                font.pixelSize: 28
                font.weight: Font.DemiBold
            }
            Rectangle {
                y: 66; width: parent.width; height: 49; radius: 12
                color: face.field
                border.color: face.tint
                Label { anchors.verticalCenter: parent.verticalCenter; x: 16; color: face.soft; text: "Password" }
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    x: parent.width - width - 6
                    height: 37; width: height; radius: 9; color: face.solid
                    Label { anchors.centerIn: parent; font.pixelSize: 23; text: "→" }
                }
            }
            Label { anchors.horizontalCenter: parent.horizontalCenter; y: 148; text: "Other user" }
        }
    }
    Component {
        id: sampleFooter
        Item {
            Rectangle {
                width: 225; height: 44; radius: 12; color: Qt.alpha(face.base,.84); border.color: face.line
                Label { anchors.centerIn: parent; text: "Luma Eclipse      ▾" }
            }
            Label { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    text: face.showPower ? "EN       Power" : "EN" }
        }
    }
}
