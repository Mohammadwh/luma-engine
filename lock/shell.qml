import QtQuick
import QtMultimedia
import Quickshell
import Quickshell.Wayland
import Quickshell.Services.Pam

ShellRoot {
    id: shell
    Component.onCompleted: Quickshell.watchFiles = false
    readonly property string movie: Quickshell.env("LUMA_LOCK_VIDEO")
    readonly property string account: Quickshell.env("USER")
    property bool checking: false
    property string notice: ""
    property var field: null

    function submit(input) {
        if (!session.secure || checking || !input.length) return
        field = input
        checking = true
        notice = "CHECKING…"
        if (!auth.start()) fail()
    }
    function clearInput() {
        if (field) field.clear()
        field = null
    }
    function fail() {
        clearInput()
        checking = false
        notice = "TRY AGAIN"
    }
    PamContext {
        id: auth
        config: "swaylock"
        onResponseRequiredChanged: {
            if (!responseRequired) return
            if (!session.secure || !shell.field || responseVisible) {
                abort()
                shell.fail()
                return
            }
            respond(shell.field.text)
            shell.clearInput()
        }
        onError: shell.fail()
        onCompleted: result => {
            if (result === PamResult.Success && shell.checking && session.secure) {
                shell.clearInput()
                session.locked = false
                quitTimer.start()
            } else shell.fail()
        }
    }
    Timer { id: quitTimer; interval: 200; onTriggered: Qt.quit() }
    FontLoader { id: winter; source: Quickshell.env("LUMA_LOCK_FONT") }
    WlSessionLock {
        id: session
        locked: true
        surface: WlSessionLockSurface {
            id: output
            color: "#05080c"
            Rectangle {
                id: scene
                anchors.fill: parent
                color: "#05080c"
                property date now: new Date()
                readonly property real scaleUnit: Math.max(.52, Math.min(width/1920,height/1080))
                Timer { interval: 1000; repeat: true; running: true; onTriggered: scene.now = new Date() }
                Image {
                    anchors.fill: parent
                    source: "file://" + Quickshell.shellDir + "/../desktop/wallpaper.png"
                    fillMode: Image.PreserveAspectCrop
                    visible: !video.hasVideo || video.error !== MediaPlayer.NoError
                }
                VideoOutput {
                    id: film
                    anchors.fill: parent
                    fillMode: VideoOutput.PreserveAspectCrop
                }
                MediaPlayer {
                    id: video
                    source: shell.movie
                    loops: MediaPlayer.Infinite
                    videoOutput: film
                    autoPlay: !!shell.movie
                }
                Rectangle {
                    anchors.fill: parent
                    gradient: Gradient {
                        GradientStop { position: 0; color: "#0005080c" }
                        GradientStop { position: .5; color: "#0005080c" }
                        GradientStop { position: 1; color: "#aa05080c" }
                    }
                }
                component Caption: Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    textFormat: Text.PlainText
                    font.family: winter.name || "Sans Serif"
                    color: "white"
                }
                Column {
                    y: 120 * scene.scaleUnit
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 15 * scene.scaleUnit
                    Caption {
                        text: Qt.formatTime(scene.now, "HH:mm")
                        font.pixelSize: 180 * scene.scaleUnit
                        font.weight: Font.Thin
                        style: Text.Raised
                        styleColor: "#49000000"
                    }
                    Caption {
                        text: Qt.formatDate(scene.now, "dddd, MMMM d").toUpperCase()
                        font.pixelSize: 18 * scene.scaleUnit
                        font.letterSpacing: 12 * scene.scaleUnit
                        font.weight: Font.DemiBold
                        color: shell.movie ? "#1a252c" : "#cde4ef"
                        style: Text.Outline
                        styleColor: shell.movie ? "#30ffffff" : "#50000000"
                    }
                }
                Column {
                    anchors.centerIn: parent
                    anchors.verticalCenterOffset: 160 * scene.scaleUnit
                    spacing: 22 * scene.scaleUnit
                    Column {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 2 * scene.scaleUnit
                        Caption {
                            text: "USER"
                            font.pixelSize: Math.max(10,10 * scene.scaleUnit)
                            font.letterSpacing: 4 * scene.scaleUnit
                            color: "#aabbc8"
                        }
                        Caption {
                            text: shell.account.toUpperCase()
                            font.bold: true
                            font.pixelSize: Math.max(14,18 * scene.scaleUnit)
                            font.letterSpacing: 3 * scene.scaleUnit
                        }
                    }
                    TextInput {
                        id: password
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: Math.max(228,320 * scene.scaleUnit)
                        height: Math.max(40,50 * scene.scaleUnit)
                        echoMode: TextInput.Password
                        passwordMaskDelay: 0
                        passwordCharacter: "·"
                        inputMethodHints: Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
                        readOnly: shell.checking
                        focus: true
                        clip: true
                        cursorVisible: false
                        horizontalAlignment: TextInput.AlignHCenter
                        verticalAlignment: TextInput.AlignVCenter
                        font.pixelSize: 32 * scene.scaleUnit
                        font.letterSpacing: 10 * scene.scaleUnit
                        color: "white"
                        Component.onCompleted: forceActiveFocus()
                        onAccepted: shell.submit(password)
                        onTextEdited: { shell.notice = ""; expire.restart() }
                        Keys.onEscapePressed: { clear(); shell.notice = "" }
                        Timer { id: expire; interval: 30000; onTriggered: if (!shell.checking) password.clear() }
                        Caption {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: !password.length
                            text: "PASSWORD"
                            color: "#aabac7"
                            font.pixelSize: Math.max(12,14 * scene.scaleUnit)
                            font.letterSpacing: 6 * scene.scaleUnit
                        }
                        Rectangle {
                            anchors.bottom: parent.bottom
                            width: parent.width
                            height: 1
                            color: shell.notice && !shell.checking ? "#ff7575" : "#ccffffff"
                        }
                    }
                    Caption {
                        text: shell.notice
                        color: shell.checking ? "#cde4ef" : "#ff7575"
                        font.pixelSize: Math.max(11,12 * scene.scaleUnit)
                        font.letterSpacing: 2 * scene.scaleUnit
                    }
                }
                Text {
                    anchors.left: parent.left
                    anchors.bottom: parent.bottom
                    anchors.margins: 32 * scene.scaleUnit
                    text: "Win + Space   ·   Keyboard layout"
                    color: "#d8e6f4"
                    font.pixelSize: Math.max(12,15 * scene.scaleUnit)
                }
            }
        }
    }
}
