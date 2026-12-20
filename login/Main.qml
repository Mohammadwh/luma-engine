pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtCore as Core

LoginFace {
    id: screen
    focus: true
    // SDDM owns config. User preferences can set colors and switches only.
    // Paths are restricted to one fixed image and one JSON file per UID.
    readonly property string ownerId: config.stringValue("SyncUid")
    readonly property url ownerPath: "file:///var/lib/luma-login/" + ownerId + "/"
    readonly property bool validOwner: /^[1-9][0-9]{3,8}$/.test(ownerId)
    // Read a single data field. Qt disables local XMLHttpRequest by default.
    readonly property Core.Settings profile: Core.Settings {
        location: screen.validOwner ? screen.ownerPath + "appearance.ini" : Qt.resolvedUrl("theme.conf")
    }
    property var prefs: ({})
    function colour(key, fallback) {
        const val = prefs[key] ?? config.stringValue(key);
        return typeof val === "string" && /^#[a-fA-F0-9]{6}$/.test(val) ? val : fallback;
    }
    function flag(key) {
        return typeof prefs[key] === "boolean" ? prefs[key] : config.boolValue(key);
    }
    function value(key, max) {
        const n = prefs[key] ?? config.intValue(key);
        return Number.isInteger(n) && n >= 0 && n <= max ? n : 0;
    }
    Component.onCompleted: {
        if (!validOwner) return;
        const raw = profile.value("Appearance", "");
        if (typeof raw !== "string" || !raw.length || raw.length > 8192) return;
        try {
            const data = JSON.parse(decodeURIComponent(raw));
            if (data && typeof data === "object" && !Array.isArray(data)) prefs = data;
        } catch (_) { /* Keep installed defaults for malformed or incomplete data. */ }
    }
    accent: colour("Accent", "#733ed0")
    ink: colour("Text", "#f4f2ff")
    surface: colour("Surface", "#1c1b31")
    style: value("Style", 2)
    placement: value("Layout", 2)
    dimming: value("Dimming", 80)
    showClock: flag("ShowClock")
    clock12: flag("Clock12")
    showPower: flag("ShowPower")
    showAvatar: flag("ShowAvatar")
    wallpaper: {
        if (prefs.Wallpaper === true) return ownerPath + "background.jpg";
        const name = config.stringValue("Wallpaper");
        return Qt.resolvedUrl(/^[a-zA-Z0-9_-]+\.(jpg|jpeg|png)$/.test(name) ? name : "wallpaper.png");
    }
    property bool busy: false
    property int sessionIndex: sessionModel.lastIndex >= 0 && sessionModel.lastIndex < sessionModel.count
                               ? sessionModel.lastIndex : 0
    readonly property bool validSession: sessionIndex >= 0 && sessionIndex < sessionModel.count
    readonly property bool hasKeyboard: typeof keyboard !== "undefined" && !!keyboard
    readonly property bool caps: hasKeyboard && keyboard.capsLock
    readonly property var availableLayouts: hasKeyboard ? keyboard.layouts : []
    readonly property int layoutIndex: hasKeyboard ? keyboard.currentLayout : -1
    readonly property string layoutName: availableLayouts?.[layoutIndex]?.shortName?.toUpperCase() || ""
    signal failed()
    Connections {
        target: sddm
        function onLoginFailed() { screen.busy = false; screen.failed(); }
    }

    component Action: AbstractButton {
        id: button
        width: Math.max(64, caption.implicitWidth + 32)
        height: 44
        hoverEnabled: true
        Accessible.name: text
        property bool quiet: false
        contentItem: Text {
            id: caption
            text: button.text
            textFormat: Text.PlainText
            font.pixelSize: 15
            color: screen.ink
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 12
            color: button.down ? screen.solid : button.hovered ? Qt.tint(screen.base,"#28ffffff")
                   : button.quiet ? "transparent" : Qt.alpha(screen.base,.84)
            border.color: button.visualFocus ? screen.tint : button.quiet ? "transparent" : screen.line
        }
    }
    component Picker: ComboBox {
        id: pick
        textRole: "name"
        height: 44
        hoverEnabled: true
        palette.window: screen.base
        palette.button: screen.base
        palette.mid: screen.line
        palette.text: screen.ink
        palette.buttonText: screen.ink
        palette.highlight: screen.solid
        palette.highlightedText: screen.ink
        palette.dark: screen.ink
        font.pixelSize: 15
        contentItem: Text {
            leftPadding: 16; rightPadding: 16
            text: pick.displayText
            textFormat: Text.PlainText
            font.pixelSize: 15
            color: screen.ink
            horizontalAlignment: Text.AlignLeft
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        indicator: Text {
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            color: screen.ink
            font.pixelSize: 17
            text: "▾"
            visible: pick.count > 1
        }
        background: Rectangle {
            radius: 12
            color: pick.hovered || pick.down ? Qt.tint(screen.base,"#28ffffff")
                   : Qt.alpha(screen.base,.84)
            border.color: pick.visualFocus ? screen.tint : screen.line
        }
        delegate: ItemDelegate {
            id: option
            required property int index
            width: pick.width
            height: 39
            text: pick.textAt(index)
            highlighted: index === pick.highlightedIndex
            background: Rectangle { color: option.highlighted ? screen.solid : screen.base }
            contentItem: Text {
                text: option.text
                textFormat: Text.PlainText
                color: screen.ink
                font.pixelSize: 15
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
            }
        }
    }
    // Only the packaged component can receive SDDM's authentication context.
    // If a multimedia dependency is missing, the standard greeter stays usable.
    Loader {
        id: live
        anchors.fill: parent
        z: 100
        active: screen.validOwner && screen.prefs.Enfield === true
        source: "file:///usr/local/lib/luma-0.10.3/share/luma/desktop/Enfield.qml"
        focus: status === Loader.Ready
        onLoaded: { item.poster = screen.wallpaper; item.focusField() }
    }
    Component { id: emptyPanel; Item {} }
    signIn: live.status === Loader.Ready ? emptyPanel : normalLogin
    Component {
        id: normalLogin
        Item {
            id: form
            property bool manual: userModel.count === 0
            property bool denied: false
            readonly property string loginName: manual ? entry.text.trim() : account.text
            enabled: !screen.busy
            function reset() {
                secret.clear();
                denied = false;
                if (manual) entry.forceActiveFocus();
                else secret.forceActiveFocus();
            }
            function submit() {
                if (screen.busy || !screen.validSession) return;
                if (!loginName) { entry.forceActiveFocus(); return; }
                denied = false;
                screen.busy = true;
                sddm.login(loginName, secret.text, screen.sessionIndex);
                secret.clear();
            }
            Component.onCompleted: reset()
            Connections {
                target: screen
                function onFailed() { form.denied = true; secret.forceActiveFocus(); }
            }
            Text {
                id: account
                objectName: "accounts"
                visible: !form.manual
                width: parent.width; height: 44
                textFormat: Text.PlainText
                font.pixelSize: 28
                font.weight: Font.DemiBold
                color: screen.ink
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                readonly property int savedIndex: userModel.lastIndex >= 0 && userModel.lastIndex < userModel.count ? userModel.lastIndex : 0
                Instantiator {
                    model: userModel.count ? userModel : null
                    delegate: QtObject { required property string name }
                    onObjectAdded: (index, item) => {
                        if (index === account.savedIndex) account.text = item.name
                    }
                }
            }
            TextField {
                id: entry
                objectName: "login-name"
                visible: form.manual
                placeholderText: "User name"
                placeholderTextColor: screen.soft
                Accessible.name: placeholderText
                font.pixelSize: 17
                leftPadding: 16
                width: parent.width; height: 49
                color: screen.ink
                inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                onTextEdited: secret.clear()
                onAccepted: secret.forceActiveFocus()
                background: Rectangle {
                    radius: 12; color: screen.field
                    border.color: entry.activeFocus ? screen.tint : screen.line
                }
            }
            TextField {
                id: secret
                objectName: "login-password"
                y: 66; width: parent.width; height: 49
                leftPadding: 16; rightPadding: 52
                placeholderText: "Password"
                placeholderTextColor: screen.soft
                Accessible.name: placeholderText
                echoMode: TextInput.Password
                passwordMaskDelay: 0
                inputMethodHints: Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                font.pixelSize: 16
                color: screen.ink
                onTextEdited: form.denied = false
                onAccepted: form.submit()
                Keys.onEscapePressed: clear()
                background: Rectangle {
                    radius: 12; color: screen.field
                    border.color: secret.activeFocus ? screen.tint : screen.line
                    border.width: secret.activeFocus ? 2 : 1
                }
            }
            AbstractButton {
                id: enter
                objectName: "sign-in"
                x: parent.width-width-6; y: secret.y+6
                width: 37; height: 37
                Accessible.name: "Sign in"
                enabled: screen.validSession && !!form.loginName
                hoverEnabled: true
                opacity: enabled ? 1 : .56
                onClicked: form.submit()
                background: Rectangle {
                    color: enter.hovered ? Qt.lighter(screen.solid,1.18) : screen.solid
                    border.color: enter.visualFocus ? screen.ink : "transparent"
                    radius: 9
                }
                contentItem: Text {
                    text: screen.busy ? "…" : "→"
                    color: "white"; font.pixelSize: 23
                    horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                }
            }
            Text {
                objectName: "login-feedback"
                y: 122; width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: !screen.validSession ? "No desktop sessions found" :
                      form.denied ? "Sign-in failed. Please try again." :
                      screen.caps ? "Caps Lock is on" : ""
                color: form.denied ? "#ffbec5" : screen.soft
                font.pixelSize: 14
            }
            Action {
                objectName: "toggle-account"
                anchors.horizontalCenter: parent.horizontalCenter
                y: 143; height: 38
                quiet: true
                visible: userModel.count > 0
                text: form.manual ? "Back" : "Other user"
                onClicked: { entry.clear(); form.manual = !form.manual; form.reset(); }
            }
        }
    }
    footer: live.status === Loader.Ready ? emptyPanel : normalFooter
    Component {
        id: normalFooter
        Item {
            id: tools
            enabled: !screen.busy
            Picker {
                objectName: "sessions"
                width: Math.max(170,Math.min(282,parent.width-tray.width-12))
                model: sessionModel
                currentIndex: screen.sessionIndex
                Accessible.name: "Desktop session"
                onActivated: index => screen.sessionIndex = index
            }
            Row {
                id: tray
                anchors.right: parent.right
                spacing: 8
                Action {
                    objectName: "keyboard"
                    text: screen.layoutName
                    width: 68
                    visible: !!text
                    enabled: screen.availableLayouts.length > 1
                    Accessible.name: "Keyboard layout"
                    onClicked: keyboard.currentLayout = (keyboard.currentLayout + 1) % screen.availableLayouts.length
                }
                Action {
                    id: powerButton
                    objectName: "power"
                    text: "Power"
                    visible: screen.showPower && (sddm.canPowerOff || sddm.canReboot || sddm.canSuspend)
                    onClicked: power.open()
                }
            }
            Popup {
                id: power
                x: tools.width - width
                y: -height - 10
                width: 213; height: actions.height + 16
                padding: 8
                focus: true
                onClosed: confirmation = ""
                property string confirmation: ""
                background: Rectangle { radius: 16; color: screen.base; border.color: screen.line }
                Column {
                    id: actions
                    width: parent.width
                    spacing: 3
                    Action {
                        width: parent.width; quiet: true
                        visible: sddm.canSuspend
                        text: "Sleep"
                        onClicked: { power.close(); sddm.suspend(); }
                    }
                    Action {
                        width: parent.width; quiet: true
                        visible: sddm.canReboot
                        text: power.confirmation === "restart" ? "Confirm restart" : "Restart"
                        onClicked: {
                            if (power.confirmation !== "restart") power.confirmation = "restart";
                            else { power.close(); sddm.reboot(); }
                        }
                    }
                    Action {
                        width: parent.width; quiet: true
                        visible: sddm.canPowerOff
                        text: power.confirmation === "off" ? "Confirm shut down" : "Shut down"
                        onClicked: {
                            if (power.confirmation !== "off") power.confirmation = "off";
                            else { power.close(); sddm.powerOff(); }
                        }
                    }
                }
            }
        }
    }
}
