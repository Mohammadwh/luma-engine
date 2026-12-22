pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

// Shared sign-in and unlock presentation. Authentication is provided only by
// the respective SDDM/PAM hosts. Previews have no credentials or system actions.
Rectangle {
    id: face
    implicitWidth: 1600
    implicitHeight: 900
    property color accent: "#2aabee"
    property color surface: "#172533"
    property color ink: "#f4f2ff"
    property bool enfield: false
    property url wallpaper: Qt.resolvedUrl("wallpaper.png")
    readonly property url fallbackWallpaper: Qt.resolvedUrl("wallpaper.png")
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
    property bool powerEnabled: true
    property string powerNotice: ""
    property var powerActions: [
        {id:"suspend",label:"Sleep",icon:"moon"},
        {id:"poweroff",label:"Shut down",icon:"power"},
        {id:"reboot",label:"Restart",icon:"restart"}
    ]
    signal powerRequested(string action)
    readonly property bool preview: !signIn
    readonly property color soft: Qt.alpha(ink,.78)
    readonly property color line: Qt.alpha(ink,.18)
    readonly property color base: Qt.hsla(Math.max(0,surface.hslHue),surface.hslSaturation,
                                         Math.min(.22,surface.hslLightness),1)
    readonly property color tint: Qt.hsla(Math.max(0,accent.hslHue),accent.hslSaturation,.79,1)
    readonly property color solid: Qt.hsla(Math.max(0,accent.hslHue),accent.hslSaturation,
                                          Math.min(.45,Math.max(.33,accent.hslLightness)),1)
    readonly property color field: Qt.tint(base,"#75030913")
    readonly property real magnification: Math.max(.01,Math.min(preview ? width / 1440 : 1,
                                                       width / 450,height / (preview ? 810 : 610)))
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

    // A reduced-resolution backdrop produces a soft-focus wallpaper without
    // a GPU-dependent blur shader, including in SDDM software rendering.
    Image {
        id: backdrop
        property bool usingFallback: false
        anchors.fill: parent
        source: usingFallback ? face.fallbackWallpaper : face.wallpaper
        onStatusChanged: if (status === Image.Error && source.toString() !== face.fallbackWallpaper.toString()) usingFallback = true
        Connections {
            target: face
            function onWallpaperChanged() { backdrop.usingFallback = false }
        }
        asynchronous: true
        autoTransform: true
        smooth: true
        fillMode: Image.PreserveAspectCrop
        sourceSize.width: face.style === 1 ? (face.preview ? 720 : 1920) : 180
    }
    // Keep the static image mounted under optional media. Neither a missing
    // multimedia plugin nor a bad frame can disrupt the credential form.
    Loader {
        id: motion
        objectName: "login-motion"
        anchors.fill: parent
        enabled: false
        focus: false
        asynchronous: true
        active: face.enfield && !face.preview && face.visible
        source: "file:///usr/local/lib/luma-0.14.0/share/luma/desktop/Enfield.qml"
    }
    Rectangle {
        anchors.fill: parent
        color: "#090d19"
        opacity: Math.max(0,Math.min(80,face.dimming)) / 100
    }
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0; color: "#78040a16" }
            GradientStop { position: .44; color: "#29040a16" }
            GradientStop { position: 1; color: "#a6070b15" }
        }
    }
    component Label: Text {
        color: face.ink
        font.pixelSize: 15
        textFormat: Text.PlainText
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
    component Glyph: Canvas {
        id: glyph
        property string symbol: "power"
        property color inkColor: face.ink
        implicitWidth: 22
        implicitHeight: 22
        onSymbolChanged: requestPaint()
        onInkColorChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.scale(width / 24,height / 24)
            ctx.strokeStyle = inkColor
            ctx.lineWidth = 1.6
            ctx.lineCap = "round"
            ctx.lineJoin = "round"
            ctx.beginPath()
            if (symbol === "moon") {
                ctx.moveTo(15.5,3.1)
                ctx.bezierCurveTo(8.1,2.1,3.5,7.5,4.5,13.6)
                ctx.bezierCurveTo(5.4,19.9,12.9,22.5,18.1,17.2)
                ctx.bezierCurveTo(10.7,18.2,8.1,8.6,15.5,3.1)
            } else if (symbol === "restart") {
                ctx.arc(12,12,8,4.35,10.2,false)
                ctx.moveTo(5,3.5); ctx.lineTo(5,9); ctx.lineTo(10.5,9)
            } else if (symbol === "hibernate") {
                ctx.roundedRect(4,5,16,13,2,2)
                ctx.moveTo(8,21); ctx.lineTo(16,21)
                ctx.moveTo(9,10); ctx.lineTo(15,10); ctx.lineTo(9,15); ctx.lineTo(15,15)
            } else {
                ctx.arc(12,12,8,5.2,10.51,false)
                ctx.moveTo(12,2); ctx.lineTo(12,12)
            }
            ctx.stroke()
        }
    }
    Item {
        id: plane
        width: face.width / face.magnification
        height: face.height / face.magnification
        scale: face.magnification
        transformOrigin: Item.TopLeft
        readonly property int margin: Math.min(48,Math.round(width*.032))
        readonly property int shift: (face.placement === 1 ? -1 : face.placement === 2 ? 1 : 0)
                                     * Math.max(0,Math.min(width*.23,(width-form.width)/2-margin))
        Column {
            id: clock
            visible: face.showClock
            spacing: 3
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.horizontalCenterOffset: plane.shift
            y: Math.max(14,Math.min(parent.height*.115,(form.y-height)*.68))
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                text: Qt.formatTime(face.now, face.clock12 ? "h:mm AP" : "HH:mm")
                font.family: motion.item?.clockFamily || Qt.application.font.family
                font.pixelSize: Math.max(42,Math.min(84,Math.round(plane.height*.083)))
                font.weight: Font.Light
                font.letterSpacing: -2
                style: Text.Raised
                styleColor: "#50000000"
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                text: Qt.formatDate(face.now,"dddd, MMMM d")
                font.pixelSize: 18
                font.weight: Font.Medium
                style: Text.Raised
                styleColor: "#88000000"
            }
        }
        Item {
            id: form
            objectName: "login-shared-form"
            width: 360
            height: face.showAvatar ? 337 : 202
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: plane.shift
            anchors.verticalCenterOffset: face.showClock ? 44 : -8
            Rectangle {
                anchors.fill: parent
                anchors.margins: -12
                radius: 25
                visible: face.style !== 1
                color: face.style === 2 ? Qt.alpha(face.base,.93) : Qt.alpha(face.base,.15)
                border.color: face.style === 2 ? face.line : Qt.alpha(face.ink,.075)
            }
            Rectangle {
                id: avatar
                objectName: "login-shared-avatar"
                visible: face.showAvatar
                anchors.horizontalCenter: parent.horizontalCenter
                y: 13; width: 116; height: 116
                radius: width / 2
                border.color: Qt.alpha(face.ink,.36)
                gradient: Gradient {
                    GradientStop { position: 0; color: Qt.tint(face.solid,"#73ffffff") }
                    GradientStop { position: .55; color: face.solid }
                    GradientStop { position: 1; color: Qt.darker(face.solid,1.5) }
                }
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 4
                    radius: width / 2
                    color: "transparent"
                    border.color: Qt.alpha(face.ink,.13)
                }
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 25; width: 35; height: width; radius: width / 2
                    color: "#e9ffffff"
                }
                Item {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 66; width: 64; height: 27; clip: true
                    Rectangle {
                        width: parent.width; height: 48; radius: 25
                        color: "#d9ffffff"
                    }
                }
            }
            Loader {
                objectName: "login-shared-credentials"
                width: 320; height: 195
                anchors.horizontalCenter: parent.horizontalCenter
                y: face.showAvatar ? 139 : 3
                sourceComponent: face.preview ? sample : face.signIn
                focus: true
            }
        }

        Loader {
            id: footerLoader
            x: plane.margin
            width: Math.max(1,plane.width - 2*plane.margin - (powerButton.visible ? powerButton.width + 12 : 0))
            height: 44
            y: plane.height - height - Math.min(36,plane.height*.037)
            sourceComponent: face.preview ? sampleFooter : face.footer
        }
        AbstractButton {
            id: powerButton
            objectName: "login-shared-power"
            x: plane.width - plane.margin - width
            y: footerLoader.y
            width: 48; height: 44
            visible: face.showPower && face.powerActions.length > 0
            enabled: face.powerEnabled && !face.preview
            hoverEnabled: true
            Accessible.name: "Power"
            contentItem: Glyph { symbol: "power"; width: 22; height: 22 }
            padding: 11
            background: Rectangle {
                radius: 10
                color: powerButton.down ? Qt.alpha(face.ink,.2) : powerButton.hovered ? Qt.alpha(face.ink,.12) : Qt.alpha(face.base,.28)
                border.color: powerButton.visualFocus ? face.tint : Qt.alpha(face.ink,.12)
            }
            onClicked: powerPopup.open()
        }
        Label {
            anchors.right: powerButton.right
            anchors.bottom: powerButton.top
            anchors.bottomMargin: 10
            width: Math.min(420,plane.width - 2*plane.margin)
            horizontalAlignment: Text.AlignRight
            visible: !!face.powerNotice
            text: face.powerNotice
            wrapMode: Text.Wrap
            color: "#ffccd0"
        }
        Popup {
            id: powerPopup
            objectName: "login-power-menu"
            x: powerButton.x + powerButton.width - width
            y: powerButton.y - height - 9
            width: 236
            height: powerList.implicitHeight + 12
            padding: 6
            focus: true
            closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
            property string confirmation: ""
            onClosed: confirmation = ""
            onOpened: if (powerRows.count > 0) powerRows.itemAt(0).forceActiveFocus()
            background: Rectangle {
                radius: 12
                color: face.base
                border.color: face.line
            }
            Column {
                id: powerList
                width: parent.width
                spacing: 3
                Repeater {
                    id: powerRows
                    model: face.powerActions
                    AbstractButton {
                        id: action
                        required property var modelData
                        objectName: "login-power-" + modelData.id
                        width: powerList.width; height: 43
                        hoverEnabled: true
                        focusPolicy: Qt.StrongFocus
                        readonly property bool armed: powerPopup.confirmation === modelData.id
                        text: (armed ? "Confirm " : "") + (armed ? modelData.label.toLowerCase() : modelData.label)
                        Accessible.name: text
                        background: Rectangle {
                            radius: 7
                            color: action.down ? Qt.alpha(face.ink,.20) : action.armed || action.hovered || action.visualFocus ? Qt.alpha(face.ink,.10) : "transparent"
                            border.color: action.visualFocus ? face.tint : "transparent"
                            Rectangle {
                                width: 3; height: 18; radius: 1.5
                                anchors.left: parent.left; anchors.leftMargin: 3
                                anchors.verticalCenter: parent.verticalCenter
                                visible: action.armed
                                color: face.tint
                            }
                        }
                        contentItem: Item {
                            Glyph {
                                x: 12; anchors.verticalCenter: parent.verticalCenter
                                width: 19; height: 19
                                symbol: action.modelData.icon
                            }
                            Label {
                                x: 45; width: parent.width-x-7
                                height: parent.height; text: action.text
                                font.pixelSize: 14
                            }
                        }
                        onClicked: {
                            if (!face.powerEnabled || face.preview) return
                            const id = modelData.id
                            if ((id === "reboot" || id === "poweroff") && !armed) {
                                powerPopup.confirmation = id
                                return
                            }
                            powerPopup.close()
                            face.powerRequested(id)
                        }
                        Keys.onReturnPressed: clicked()
                        Keys.onEnterPressed: clicked()
                    }
                }
            }
        }
    }
    Component {
        id: sample
        Item {
            Label {
                text: face.previewName || "Luma"
                width: parent.width; height: 44
                horizontalAlignment: Text.AlignHCenter
                font.pixelSize: 27
                font.weight: Font.DemiBold
            }
            Rectangle {
                y: 62; width: parent.width; height: 48; radius: 8
                color: face.field
                border.color: face.line
                Rectangle { anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter; width: parent.width-16; height: 2; radius:1; color: face.tint }
                Label { anchors.verticalCenter: parent.verticalCenter; x: 14; color: face.soft; text: "Password" }
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.right: parent.right; anchors.rightMargin: 5
                    height: 38; width: height; radius: 6
                    color: face.solid
                    Label { anchors.centerIn: parent; font.pixelSize: 23; text: "→"; color: "white" }
                }
            }
            Label { anchors.horizontalCenter: parent.horizontalCenter; y: 143; text: "Other user"; color: face.soft }
        }
    }
    Component {
        id: sampleFooter
        Item {
            Label {
                anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter
                text: "Luma Eclipse   ▾"; font.pixelSize: 14
            }
            Label { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: "EN" }
        }
    }
}
