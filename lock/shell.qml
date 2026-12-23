import QtQuick
import QtQuick.Controls.Basic
import Quickshell
import Quickshell.Wayland
import Quickshell.Services.Pam
import Quickshell.Io

ShellRoot {
    id: shell
    Component.onCompleted: Quickshell.watchFiles = false
    // Load the same installed face used by the greeter. No theme code or
    // input callbacks from a user's home directory are executed here.
    readonly property string desktop: "file://" + Quickshell.shellDir + "/../desktop/"
    function faceProperties() {
        const values = {wallpaper: "file:///usr/share/sddm/themes/luma-eclipse/wallpaper.png"}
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
            if (Number.isInteger(data.Template) && data.Template >= 0 && data.Template <= 3)
                values.templateId = data.Template
            const flags = {ShowClock: "showClock", ShowAvatar: "showAvatar", Clock12: "clock12", ShowPower: "showPower"}
            for (const key in flags) {
                if (typeof data[key] === "boolean") values[flags[key]] = data[key]
            }
            values.animated = data.Animated !== false
            const spotlight = Quickshell.env("LUMA_LOCK_SPOTLIGHT")
            if (data.Template === 3 && !data.Wallpaper && spotlight)
                values.spotlightWallpaper = spotlight
            const poster = Quickshell.env("LUMA_LOCK_POSTER")
            if (data.Wallpaper === true && poster) {
                values.wallpaper = poster
                values.customWallpaper = true
                values.enfield = data.Enfield === true
            }
        } catch (_) { /* The bundled face supplies readable defaults. */ }
        return values
    }
    readonly property string account: Quickshell.env("USER")
    readonly property var layouts: (Quickshell.env("LUMA_LOCK_LAYOUTS") || "").split(",")
    property int layoutIndex: -1
    readonly property string layoutCode: layouts[layoutIndex] ?? ""
    readonly property string layoutLabel: layoutCode === "ir" ? "FA" : layoutCode === "us" ? "EN" : layoutCode.toUpperCase()
    Socket {
        id: layoutChannel
        path: Quickshell.env("LUMA_LOCK_LAYOUT_SOCKET") || ""
        connected: path.length > 0
        onConnectedChanged: if (!connected) shell.layoutIndex = -1
        parser: SplitParser {
            onRead: data => {
                if (/^[0-3]$/.test(data) && Number(data) < shell.layouts.length)
                    shell.layoutIndex = Number(data)
            }
        }
    }
    property bool checking: false
    property string notice: ""
    property var field: null
    property string powerNotice: ""
    property bool canSuspend: false
    property bool canHibernate: false
    property bool canPowerOff: false
    property bool canReboot: false
    function requestPower(action) {
        if (!session.secure || checking || powerProcess.running) return
        if (!({suspend:canSuspend,hibernate:canHibernate,poweroff:canPowerOff,reboot:canReboot})[action]) return
        powerNotice = ""
        powerProcess.command = ["/usr/bin/systemctl","--no-ask-password","--check-inhibitors=yes",action]
        powerProcess.running = true
    }
    Process {
        id: powerProcess
        onExited: (code, status) => {
            if (code !== 0) shell.powerNotice = "The system did not accept the power request."
        }
    }
    // Only offer actions permitted by the system's current logind policy.
    Process {
        id: probe
        property int step: 0
        readonly property var methods: ["CanSuspend","CanHibernate","CanPowerOff","CanReboot"]
        command: ["/usr/bin/busctl","--system","call","org.freedesktop.login1","/org/freedesktop/login1","org.freedesktop.login1.Manager",methods[step]]
        stdout: StdioCollector { id: answer }
        running: true
        onExited: (code, status) => {
            const allowed = code === 0 && answer.text.trim() === 's "yes"'
            if (step === 0) shell.canSuspend = allowed
            else if (step === 1) shell.canHibernate = allowed
            else if (step === 2) shell.canPowerOff = allowed
            else shell.canReboot = allowed
            if (step < methods.length-1) { step++; Qt.callLater(() => { probe.running = true }) }
        }
    }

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
                    opts.powerActions = Qt.binding(() => {
                        const entries = []
                        if (shell.canSuspend) entries.push({id:"suspend",label:"Sleep",icon:"moon"})
                        if (shell.canHibernate) entries.push({id:"hibernate",label:"Hibernate",icon:"hibernate"})
                        if (shell.canPowerOff) entries.push({id:"poweroff",label:"Shut down",icon:"power"})
                        if (shell.canReboot) entries.push({id:"reboot",label:"Restart",icon:"restart"})
                        return entries
                    })
                    opts.powerEnabled = Qt.binding(() => session.secure && !shell.checking && !powerProcess.running)
                    opts.powerNotice = Qt.binding(() => shell.powerNotice)
                    setSource(shell.desktop + "LoginFace.qml", opts)
                }
                // Exit while still locked so the compositor starts swaylock.
                onStatusChanged: if (status === Loader.Error) Qt.quit()
                onLoaded: item.powerRequested.connect(shell.requestPower)
            }
            Component {
                id: unlock
                Item {
                    id: form
                    readonly property var face: scene.item
                    Text {
                        text: shell.account
                        x: form.face?.nameInset ?? 0
                        width: parent.width - x; height: form.face?.eclipseLayout ? 34 : 44
                        textFormat: Text.PlainText
                        font.pixelSize: 27
                        font.weight: form.face?.eclipseLayout || form.face?.templateId === 3 ? Font.Normal : Font.DemiBold
                        color: form.face?.ink ?? "#f4f2ff"
                        horizontalAlignment: form.face?.eclipseLayout ? Text.AlignLeft : Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                    }
                    Text {
                        visible: form.face?.eclipseLayout ?? false
                        x: form.face?.nameInset ?? 0; y: 35
                        width: parent.width - x; height: 19
                        color: form.face?.soft ?? "#bcbdce"
                        text: "Local account"
                        font.pixelSize: 15
                    }
                    TextField {
                        id: password
                        y: 62; width: parent.width; height: 48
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
                            radius: 8
                            color: form.face?.field ?? "#0e1722"
                            border.color: !form.face?.fluent && password.activeFocus ? (form.face?.tint ?? "#c8bafa") : (form.face?.line ?? "#38ffffff")
                            border.width: 1
                            Rectangle {
                                anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter
                                width: parent.width - (form.face?.fluent ? 6 : 16); height: 2; radius: 1
                                color: password.activeFocus ? (form.face?.fluent ? form.face.accent : form.face?.tint ?? "#c8bafa") : "transparent"
                            }
                        }
                    }
                    AbstractButton {
                        id: enter
                        x: parent.width-width-5; y: password.y+5
                        width: 38; height: 38
                        Accessible.name: "Unlock"
                        enabled: session.secure && !shell.checking
                        hoverEnabled: true
                        onClicked: { password.forceActiveFocus(); shell.submit(password) }
                        background: Rectangle {
                            color: enter.hovered ? Qt.lighter(form.face?.solid ?? "#2aabee", 1.18)
                                                 : form.face?.fluent ? "transparent" : (form.face?.solid ?? "#2aabee")
                            border.color: enter.visualFocus ? "white" : "transparent"
                            radius: 6
                        }
                        contentItem: Text {
                            text: shell.checking ? "…" : "→"
                            color: "white"; font.pixelSize: 23
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                    Text {
                        y: 118; width: parent.width
                        horizontalAlignment: form.face?.eclipseLayout ? Text.AlignLeft : Text.AlignHCenter
                        textFormat: Text.PlainText
                        text: shell.notice || "Unlock session"
                        color: shell.notice && !shell.checking ? "#ffbec5" : (form.face?.soft ?? "#bcbdce")
                        font.pixelSize: 14
                    }
                }
            }
            Component {
                id: hint
                Item {
                    AbstractButton {
                        id: language
                        objectName: "lock-keyboard"
                        anchors.right: parent.right
                        width: Math.min(parent.width, Math.max(100, implicitContentWidth + 26))
                        height: parent.height
                        focusPolicy: Qt.NoFocus
                        hoverEnabled: true
                        text: shell.layoutLabel + (shell.layouts.length > 1
                              ? (shell.layoutLabel ? "   ·   " : "") + "Alt + Shift" : "")
                        Accessible.name: "Switch keyboard layout " + text
                        enabled: session.secure && !shell.checking && shell.layouts.length > 1
                                 && layoutChannel.connected && shell.layoutIndex >= 0
                        contentItem: Text {
                            text: language.text
                            textFormat: Text.PlainText
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            color: scene.item?.ink ?? "#f4f2ff"
                            font.pixelSize: 15
                            elide: Text.ElideRight
                        }
                        background: Rectangle {
                            color: language.down ? "#35ffffff" : language.hovered ? "#20ffffff" : "transparent"
                            radius: 8
                        }
                        onClicked: {
                            layoutChannel.write("n")
                            layoutChannel.flush()
                        }
                    }
                }
            }
        }
    }
}
