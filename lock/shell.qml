import QtQuick
import QtQuick.Controls.Basic
import Quickshell
import Quickshell.Wayland
import Quickshell.Services.Pam

ShellRoot {
    id: shell
    Component.onCompleted: Quickshell.watchFiles = false
    // Load the same installed face used by the greeter. No theme code or
    // input callbacks from a user's home directory are executed here.
    readonly property string desktop: "file://" + Quickshell.shellDir + "/../desktop/"
    function faceProperties() {
        const values = {}
        try {
            const data = JSON.parse(decodeURIComponent(Quickshell.env("LUMA_LOCK_PROFILE") || "{}"))
            if (!data || Array.isArray(data) || typeof data !== "object") return values
            const colors = {Accent: "accent", Surface: "surface", Text: "ink"}
            for (const key in colors) {
                if (typeof data[key] === "string" && /^#[a-fA-F0-9]{6}$/.test(data[key]))
                    values[colors[key]] = data[key]
            }
            const numbers = {Layout: "placement", Style: "style", Dimming: "dimming"}
            for (const key in numbers) {
                if (Number.isInteger(data[key]) && data[key] >= 0 && data[key] <= (key === "Dimming" ? 80 : 2))
                    values[numbers[key]] = data[key]
            }
            const flags = {ShowClock: "showClock", ShowAvatar: "showAvatar", Clock12: "clock12"}
            for (const key in flags) {
                if (typeof data[key] === "boolean") values[flags[key]] = data[key]
            }
            const poster = Quickshell.env("LUMA_LOCK_POSTER")
            if (data.Wallpaper === true && poster) values.wallpaper = poster
        } catch (_) { /* The bundled face supplies readable defaults. */ }
        return values
    }
    readonly property string account: Quickshell.env("USER")
    property bool checking: false
    property string notice: ""
    property var field: null

    function submit(input) {
        if (!session.secure || checking || !input.length) return
        field = input
        checking = true
        notice = "Checking…"
        if (!auth.start()) fail()
    }
    function clearInput() {
        if (field) field.clear()
        field = null
    }
    function fail() {
        clearInput()
        checking = false
        notice = "Unlock failed. Please try again."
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
    WlSessionLock {
        id: session
        locked: true
        surface: WlSessionLockSurface {
            id: output
            color: "#101425"
            Loader {
                id: scene
                anchors.fill: parent
                focus: true
                Component.onCompleted: {
                    const opts = shell.faceProperties()
                    opts.signIn = unlock
                    opts.footer = hint
                    setSource(shell.desktop + "LoginFace.qml", opts)
                }
                // Exit while still locked so the compositor starts swaylock.
                onStatusChanged: if (status === Loader.Error) Qt.quit()
            }
            Component {
                id: unlock
                Item {
                    id: form
                    readonly property var face: scene.item
                    Text {
                        text: shell.account
                        width: parent.width; height: 44
                        textFormat: Text.PlainText
                        font.pixelSize: 28
                        font.weight: Font.DemiBold
                        color: form.face?.ink ?? "#f4f2ff"
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                    }
                    TextField {
                        id: password
                        y: 66; width: parent.width; height: 49
                        leftPadding: 16; rightPadding: 52
                        placeholderText: "Password"
                        placeholderTextColor: form.face?.soft ?? "#bcbdce"
                        Accessible.name: placeholderText
                        echoMode: TextInput.Password
                        passwordMaskDelay: 0
                        inputMethodHints: Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                        readOnly: shell.checking || !session.secure
                        focus: true
                        clip: true
                        font.pixelSize: 16
                        color: form.face?.ink ?? "#f4f2ff"
                        Component.onCompleted: forceActiveFocus()
                        onAccepted: shell.submit(password)
                        onTextEdited: { shell.notice = ""; expire.restart() }
                        Keys.onEscapePressed: if (!shell.checking) { clear(); shell.notice = "" }
                        Timer { id: expire; interval: 30000; onTriggered: if (!shell.checking) password.clear() }
                        background: Rectangle {
                            radius: 12
                            color: form.face?.field ?? "#111024"
                            border.color: password.activeFocus ? (form.face?.tint ?? "#c8bafa") : (form.face?.line ?? "#38ffffff")
                            border.width: password.activeFocus ? 2 : 1
                        }
                    }
                    AbstractButton {
                        id: enter
                        x: parent.width-width-6; y: password.y+6
                        width: 37; height: 37
                        Accessible.name: "Unlock"
                        enabled: session.secure && !shell.checking
                        hoverEnabled: true
                        onClicked: { password.forceActiveFocus(); shell.submit(password) }
                        background: Rectangle {
                            color: enter.hovered ? Qt.lighter(form.face?.solid ?? "#733ed0", 1.18) : (form.face?.solid ?? "#733ed0")
                            border.color: enter.visualFocus ? "white" : "transparent"
                            radius: 9
                        }
                        contentItem: Text {
                            text: shell.checking ? "…" : "→"
                            color: "white"; font.pixelSize: 23
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                    Text {
                        y: 122; width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        textFormat: Text.PlainText
                        text: shell.notice || "Unlock session"
                        color: shell.notice && !shell.checking ? "#ffbec5" : (form.face?.soft ?? "#bcbdce")
                        font.pixelSize: 14
                    }
                }
            }
            Component {
                id: hint
                Text {
                    text: "Win + Space   ·   Keyboard layout"
                    verticalAlignment: Text.AlignVCenter
                    color: scene.item?.ink ?? "#f4f2ff"
                    font.pixelSize: 15
                }
            }
        }
    }
}
