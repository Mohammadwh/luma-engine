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
    accent: colour("Accent", "#2aabee")
    ink: colour("Text", "#f4f2ff")
    surface: colour("Surface", "#172533")
    style: value("Style", 2)
    placement: value("Layout", 2)
    templateId: Number.isInteger(prefs.Template) && prefs.Template >= 0 && prefs.Template <= 3 ? prefs.Template : 0
    animated: prefs.Animated !== false
    motionComponent: "file:///usr/local/lib/luma-0.15.0/share/luma/desktop/LoginMotion.qml"
    spotlightWallpaper: validOwner && sunriseLayout ? ownerPath + "spotlight.jpg" : ""
    customWallpaper: validOwner && prefs.Wallpaper === true
    dimming: value("Dimming", 80)
    showClock: flag("ShowClock")
    clock12: flag("Clock12")
    showPower: flag("ShowPower")
    showAvatar: flag("ShowAvatar")
    wallpaper: {
        if (customWallpaper) return ownerPath + "background.jpg";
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
            radius: 8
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
            radius: 8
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
    // The profile can opt into the packaged Enfield layer, never a path.
    enfield: validOwner && prefs.Wallpaper === true && prefs.Enfield === true
    powerEnabled: !screen.busy
    powerActions: {
        const actions = []
        if (sddm.canSuspend) actions.push({id:"suspend",label:"Sleep",icon:"moon"})
        if (typeof sddm.canHibernate !== "undefined" && sddm.canHibernate)
            actions.push({id:"hibernate",label:"Hibernate",icon:"hibernate"})
        if (sddm.canPowerOff) actions.push({id:"poweroff",label:"Shut down",icon:"power"})
        if (sddm.canReboot) actions.push({id:"reboot",label:"Restart",icon:"restart"})
        return actions
    }
    onPowerRequested: action => {
        if (screen.busy) return
        if (action === "suspend" && sddm.canSuspend) sddm.suspend()
        else if (action === "hibernate" && typeof sddm.canHibernate !== "undefined" && sddm.canHibernate) sddm.hibernate()
        else if (action === "poweroff" && sddm.canPowerOff) sddm.powerOff()
        else if (action === "reboot" && sddm.canReboot) sddm.reboot()
    }
    signIn: normalLogin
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
            function switchAccount() {
                entry.clear();
                manual = !manual;
                reset();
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
                x: screen.nameInset
                width: parent.width - x; height: screen.eclipseLayout ? 34 : 44
                textFormat: Text.PlainText
                font.pixelSize: 27
                font.weight: screen.eclipseLayout || screen.templateId === 3 ? Font.Normal : Font.DemiBold
                color: screen.ink
                horizontalAlignment: screen.eclipseLayout ? Text.AlignLeft : Text.AlignHCenter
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
            Text {
                visible: screen.eclipseLayout && !form.manual
                x: screen.nameInset; y: 35
                width: parent.width - x; height: 19
                color: screen.soft
                text: "Local account"
                font.pixelSize: 15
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
                x: screen.nameInset
                width: parent.width - x; height: 49
                color: screen.ink
                inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                onTextEdited: secret.clear()
                onAccepted: secret.forceActiveFocus()
                background: Rectangle {
                    radius: 8; color: screen.field
                    border.color: entry.activeFocus ? screen.tint : screen.line
                }
            }
            TextField {
                id: secret
                objectName: "login-password"
                y: 62; width: parent.width; height: 48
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
                    radius: 8; color: screen.field
                    border.color: !screen.fluent && secret.activeFocus ? screen.tint : screen.line
                    border.width: 1
                    Rectangle {
                        anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter
                        width: parent.width - (screen.fluent ? 6 : 16); height: 2; radius: 1
                        color: secret.activeFocus ? (screen.fluent ? screen.accent : screen.tint) : "transparent"
                    }
                }
            }
            AbstractButton {
                id: enter
                objectName: "sign-in"
                x: parent.width-width-5; y: secret.y+5
                width: 38; height: 38
                Accessible.name: "Sign in"
                enabled: screen.validSession && !!form.loginName
                hoverEnabled: true
                opacity: enabled ? 1 : .56
                onClicked: form.submit()
                background: Rectangle {
                    color: enter.hovered ? Qt.lighter(screen.solid,1.18) : screen.fluent ? "transparent" : screen.solid
                    border.color: enter.visualFocus ? screen.ink : "transparent"
                    radius: 6
                }
                contentItem: Text {
                    text: screen.busy ? "…" : "→"
                    color: "white"; font.pixelSize: 23
                    horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                }
            }
            Text {
                objectName: "login-feedback"
                y: 118; width: parent.width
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
                y: 139; height: 38
                quiet: true
                visible: !screen.fluent && userModel.count > 0
                text: form.manual ? "Back" : "Other user"
                onClicked: form.switchAccount()
            }
            Action {
                objectName: "sign-in-options"
                visible: screen.fluent
                x: screen.eclipseLayout ? -14 : (parent.width - width) / 2
                y: 139; height: 38
                quiet: true
                text: "Sign-in options"
                onClicked: options.open()
            }
            Popup {
                id: options
                objectName: "sign-in-menu"
                x: 0; y: 34; width: form.width
                padding: 12
                height: choices.implicitHeight + 2 * padding
                focus: true
                modal: true
                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                onOpened: sessionChoice.forceActiveFocus()
                onClosed: {
                    if (form.manual && !form.loginName) entry.forceActiveFocus()
                    else secret.forceActiveFocus()
                }
                background: Rectangle {
                    radius: 12; color: screen.base; border.color: screen.line
                }
                contentItem: Column {
                    id: choices
                    spacing: 6
                    Text { text: "Desktop session"; font.pixelSize: 14; color: screen.soft }
                    Picker {
                        id: sessionChoice
                        objectName: "template-sessions"
                        width: parent.width
                        model: sessionModel
                        currentIndex: screen.sessionIndex
                        Accessible.name: "Desktop session"
                        onActivated: index => { screen.sessionIndex = index; options.close() }
                    }
                    Row {
                        spacing: 6
                        Action {
                            visible: userModel.count > 0
                            text: form.manual ? "Saved account" : "Other user"
                            onClicked: { form.switchAccount(); options.close() }
                        }
                        Action {
                            text: "Back"; quiet: true
                            onClicked: options.close()
                        }
                    }
                }
            }
        }
    }
    footer: normalFooter
    Component {
        id: normalFooter
        Item {
            id: tools
            enabled: !screen.busy
            Picker {
                objectName: "sessions"
                visible: !screen.fluent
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
                    quiet: screen.fluent
                    text: screen.layoutName
                    width: 68
                    visible: !!text
                    enabled: screen.availableLayouts.length > 1
                    Accessible.name: "Keyboard layout"
                    onClicked: keyboard.currentLayout = (keyboard.currentLayout + 1) % screen.availableLayouts.length
                }
            }
        }
    }
}
