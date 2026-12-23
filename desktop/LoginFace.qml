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
    // Only these packaged assets can be selected by a numeric profile value.
    // A custom poster from the host takes precedence, including for Enfield.
    property int templateId: 0
    property bool customWallpaper: false
    property bool animated: true
    property url motionComponent: Qt.resolvedUrl("LoginMotion.qml")
    property url spotlightWallpaper: ""
    // A single dependency keeps the player mounted during a 1 ↔ 2 switch.
    readonly property bool playTemplate: animated && !customWallpaper && (templateId === 1 || templateId === 2)
    readonly property bool eclipseLayout: templateId === 1
    readonly property bool bloomLayout: templateId === 2
    readonly property bool sunriseLayout: templateId === 3
    readonly property bool fluent: eclipseLayout || bloomLayout || sunriseLayout
    readonly property real nameInset: eclipseLayout && showAvatar ? 91 : 0
    readonly property url selectedWallpaper: {
        if (customWallpaper || enfield) return wallpaper
        if (eclipseLayout) return Qt.resolvedUrl("login-eclipse.jpg")
        if (bloomLayout) return Qt.resolvedUrl("login-bloom.jpg")
        if (sunriseLayout) return Qt.resolvedUrl("login-sunrise.jpg")
        return wallpaper
    }
    property int placement: eclipseLayout ? 1 : sunriseLayout ? 2 : 0
    property int style: eclipseLayout || bloomLayout ? 1 : 0
    property int dimming: fluent ? 4 : 24
    property bool showClock: !bloomLayout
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
    readonly property color tint: fluent ? Qt.lighter(accent,1.18)
                                       : Qt.hsla(Math.max(0,accent.hslHue),accent.hslSaturation,.79,1)
    readonly property color solid: Qt.hsla(Math.max(0,accent.hslHue),accent.hslSaturation,
                                          Math.min(.45,Math.max(.33,accent.hslLightness)),1)
    readonly property color field: fluent ? Qt.alpha(base,.73) : Qt.tint(base,"#75030913")
    // QML dimensions are logical pixels. Qt already handles display scaling.
    // Keep controls compact on large monitors and fit short/portrait screens.
    readonly property real magnification: Math.max(.01, preview
        ? Math.min(width / 1760, height / 990)
        : Math.min(.92, width / 450, height / 670))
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
        objectName: "login-backdrop"
        property bool usingFallback: false
        anchors.fill: parent
        source: usingFallback ? face.fallbackWallpaper : face.selectedWallpaper
        onStatusChanged: if (status === Image.Error && source.toString() !== face.fallbackWallpaper.toString()) usingFallback = true
        Connections {
            target: face
            function onSelectedWallpaperChanged() { backdrop.usingFallback = false }
        }
        asynchronous: true
        autoTransform: true
        smooth: true
        fillMode: Image.PreserveAspectCrop
        sourceSize.width: face.fluent ? (face.preview ? 720 : 2560)
                         : face.style === 1 ? (face.preview ? 720 : 1920) : 180
    }
    // The session refreshes a fixed, sanitized local JPEG. No network or
    // untrusted URLs in either the greeter or the locked process.
    Image {
        id: daily
        objectName: "login-daily"
        anchors.fill: parent
        asynchronous: true
        cache: false
        fillMode: Image.PreserveAspectCrop
        sourceSize.width: face.preview ? 720 : 2560
        property int generation: 0
        source: face.sunriseLayout && !face.customWallpaper && !face.enfield && face.spotlightWallpaper.toString()
                ? face.spotlightWallpaper.toString() + "?v=" + generation : ""
        visible: status === Image.Ready
        Timer {
            running: face.visible && daily.source.toString() !== ""
            interval: 15 * 60 * 1000
            repeat: true
            onTriggered: daily.generation++
        }
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: "#69040a16" }
                GradientStop { position: .6; color: "#12040a16" }
            }
        }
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
        active: (face.enfield || face.playTemplate) && !face.preview && face.visible
        source: face.enfield ? "file:///usr/local/lib/luma-0.15.0/share/luma/desktop/Enfield.qml"
                            : face.motionComponent
        onLoaded: if (!face.enfield) item.templateId = Qt.binding(() => face.templateId)
    }
    Rectangle {
        anchors.fill: parent
        color: "#090d19"
        opacity: Math.max(0,Math.min(80,face.dimming)) / 100
    }
    Rectangle {
        anchors.fill: parent
        opacity: face.fluent ? .24 : 1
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
                                     * Math.max(0,Math.min(width * (face.eclipseLayout ? .5 : face.sunriseLayout ? .285 : .23),
                                                           (width-form.width)/2-margin))
        Row {
            id: brand
            visible: face.fluent
            spacing: 8
            x: face.eclipseLayout ? plane.margin : Math.round(plane.margin * .7)
            y: face.eclipseLayout ? footerLoader.y + 10 : Math.round(plane.margin * .6)
            Item {
                visible: !face.eclipseLayout
                width: 26; height: 28
                Repeater {
                    model: face.sunriseLayout ? 3 : 4
                    Rectangle {
                        required property int index
                        width: face.sunriseLayout ? 8 : 12
                        height: face.sunriseLayout ? 15 : 12
                        x: face.sunriseLayout ? 9 + (index-1)*8 : (index%2)*14
                        y: face.sunriseLayout ? (index === 1 ? 2 : 11) : 1 + Math.floor(index/2)*14
                        radius: width/2
                        rotation: face.sunriseLayout ? (index-1)*47 : 0
                        color: face.sunriseLayout ? "white" : "#15a7ff"
                    }
                }
            }
            Label {
                text: "Luma"; font.pixelSize: face.eclipseLayout ? 19 : 23
                height: 28; font.weight: Font.DemiBold
                style: Text.Raised; styleColor: "#55000000"
            }
        }
        Column {
            id: clock
            objectName: "login-clock"
            readonly property bool split: face.sunriseLayout && face.placement === 2 && form.x > 470
            readonly property bool flushLeft: face.eclipseLayout || split
            visible: face.showClock
            spacing: 3
            width: split ? form.x - 2 * plane.margin : Math.min(425,plane.width-2*plane.margin)
            x: flushLeft ? plane.margin : Math.max(plane.margin,Math.min(plane.width-width-plane.margin,form.x+(form.width-width)/2))
            y: split ? plane.height * .34 : face.eclipseLayout ? plane.height * .07
               : Math.max(14,Math.min(parent.height*.115,(form.y-height)*.68))
            Label {
                width: parent.width
                horizontalAlignment: clock.flushLeft ? Text.AlignLeft : Text.AlignHCenter
                text: Qt.formatTime(face.now, face.clock12 ? "h:mm AP" : "HH:mm")
                font.family: motion.item?.clockFamily || Qt.application.font.family
                font.pixelSize: clock.split ? 76 : face.eclipseLayout ? 60
                                : Math.max(42,Math.min(66,Math.round(plane.height*.083)))
                font.weight: Font.Light
                font.letterSpacing: -2
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 34
                style: Text.Raised
                styleColor: "#50000000"
            }
            Label {
                width: parent.width
                horizontalAlignment: clock.flushLeft ? Text.AlignLeft : Text.AlignHCenter
                text: Qt.formatDate(face.now,"dddd, MMMM d")
                font.pixelSize: clock.split ? 23 : face.eclipseLayout ? 19 : 17
                font.weight: face.fluent ? Font.Normal : Font.Medium
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 14
                style: Text.Raised
                styleColor: "#88000000"
            }
        }
        Item {
            id: form
            objectName: "login-shared-form"
            width: face.eclipseLayout || face.bloomLayout ? 380 : 360
            height: face.eclipseLayout || !face.showAvatar ? 202 : face.bloomLayout ? 342 : 320
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: plane.shift
            anchors.verticalCenterOffset: face.eclipseLayout || clock.split ? 0 : face.showClock ? 44 : -8
            Rectangle {
                anchors.fill: parent
                anchors.margins: -12
                radius: face.fluent ? 16 : 25
                visible: face.style !== 1
                color: face.style === 2 ? Qt.alpha(face.base,.93) : Qt.alpha(face.base,face.fluent ? .51 : .15)
                border.color: face.style === 2 ? face.line : Qt.alpha(face.ink,face.fluent ? .4 : .075)
            }
            Rectangle {
                id: avatar
                objectName: "login-shared-avatar"
                visible: face.showAvatar
                x: face.eclipseLayout ? 20 : (form.width-width)/2
                y: face.eclipseLayout ? -17 : face.bloomLayout ? 0 : 13
                width: face.eclipseLayout ? 74 : face.bloomLayout ? 128 : 100
                height: width
                radius: width / 2
                border.color: Qt.alpha(face.ink,face.bloomLayout ? .9 : .36)
                border.width: face.bloomLayout ? 1.5 : 1
                gradient: Gradient {
                    GradientStop { position: 0; color: face.fluent ? "#4dffffff" : Qt.tint(face.solid,"#73ffffff") }
                    GradientStop { position: .55; color: face.fluent ? "#374576ba" : face.solid }
                    GradientStop { position: 1; color: face.fluent ? "#552c3d6b" : Qt.darker(face.solid,1.5) }
                }
                Rectangle {
                    visible: !face.fluent
                    anchors.fill: parent
                    anchors.margins: 4
                    radius: width / 2
                    color: "transparent"
                    border.color: Qt.alpha(face.ink,.13)
                }
                Rectangle {
                    visible: !face.fluent
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 25; width: 35; height: width; radius: width / 2
                    color: "#e9ffffff"
                }
                Item {
                    visible: !face.fluent
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 66; width: 64; height: 27; clip: true
                    Rectangle {
                        width: parent.width; height: 48; radius: 25
                        color: "#d9ffffff"
                    }
                }
                Canvas {
                    anchors.fill: parent
                    visible: face.fluent
                    readonly property url landscape: Qt.resolvedUrl("login-sunrise.jpg")
                    readonly property int design: face.templateId
                    function refresh() {
                        if (!visible) return
                        if (face.sunriseLayout && !isImageLoaded(landscape) && !isImageLoading(landscape))
                            loadImage(landscape)
                        requestPaint()
                    }
                    onVisibleChanged: if (available) refresh()
                    onDesignChanged: if (available) refresh()
                    onAvailableChanged: if (available) refresh()
                    onImageLoaded: requestPaint()
                    onPaint: {
                        const ctx = getContext("2d")
                        ctx.reset()
                        ctx.scale(width/100,height/100)
                        if (face.sunriseLayout && isImageLoaded(landscape)) {
                            ctx.beginPath()
                            ctx.arc(50,50,49,0,Math.PI*2)
                            ctx.clip()
                            ctx.drawImage(landscape,-60,-58,340,191)
                        } else if (face.eclipseLayout) {
                            for (const angle of [-66,66,-36,36,0]) {
                                ctx.save()
                                ctx.translate(50,70)
                                ctx.rotate(angle*Math.PI/180)
                                const petal = ctx.createLinearGradient(0,0,0,-52)
                                petal.addColorStop(0,"#9d27ecff")
                                petal.addColorStop(.5,"#bd346efa")
                                petal.addColorStop(1,"#d1906bff")
                                ctx.fillStyle = petal
                                ctx.strokeStyle = "#90bcefff"
                                ctx.lineWidth = .85
                                ctx.beginPath()
                                ctx.moveTo(0,0)
                                const top = -52 + Math.abs(angle)*.26
                                ctx.bezierCurveTo(-17,-8,-15,top+7,0,top)
                                ctx.bezierCurveTo(15,top+7,17,-8,0,0)
                                ctx.fill(); ctx.stroke()
                                ctx.restore()
                            }
                        } else {
                            ctx.beginPath()
                            ctx.arc(50,38,12.5,0,Math.PI*2)
                            ctx.moveTo(27,75)
                            ctx.bezierCurveTo(29,48,71,48,73,75)
                            ctx.strokeStyle = "#ffffff"
                            ctx.lineWidth = 2.2
                            ctx.lineCap = "round"
                            ctx.stroke()
                        }
                    }
                }
            }
            Loader {
                objectName: "login-shared-credentials"
                width: form.width - 40; height: 195
                anchors.horizontalCenter: parent.horizontalCenter
                y: face.eclipseLayout || !face.showAvatar ? 3 : face.bloomLayout ? 144 : 122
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
                color: powerButton.down ? Qt.alpha(face.ink,.2) : powerButton.hovered ? Qt.alpha(face.ink,.12)
                       : face.fluent ? "transparent" : Qt.alpha(face.base,.28)
                border.color: powerButton.visualFocus ? face.tint : face.fluent ? "transparent" : Qt.alpha(face.ink,.12)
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
                x: face.nameInset
                width: parent.width - x; height: face.eclipseLayout ? 34 : 44
                horizontalAlignment: face.eclipseLayout ? Text.AlignLeft : Text.AlignHCenter
                font.pixelSize: 27
                font.weight: face.eclipseLayout || face.sunriseLayout ? Font.Normal : Font.DemiBold
            }
            Label {
                visible: face.eclipseLayout
                x: face.nameInset; y: 35; height: 19
                text: "Local account"; color: face.soft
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
                    color: face.fluent ? "transparent" : face.solid
                    Label { anchors.centerIn: parent; font.pixelSize: 23; text: "→"; color: "white" }
                }
            }
            Label {
                x: face.eclipseLayout ? 0 : (parent.width-width)/2
                y: 143; text: face.fluent ? "Sign-in options" : "Other user"
                color: face.fluent ? face.ink : face.soft
            }
        }
    }
    Component {
        id: sampleFooter
        Item {
            Label {
                visible: !face.fluent
                anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter
                text: "Luma Eclipse   ▾"; font.pixelSize: 14
            }
            Label { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: "EN" }
        }
    }
}
