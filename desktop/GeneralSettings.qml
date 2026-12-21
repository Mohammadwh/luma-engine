pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Column {
    id: page
    required property string section
    signal navigate(string name)
    spacing: 6
    readonly property var prefs: typeof lumaSession !== "undefined" ? lumaSession : null
    readonly property var accounts: typeof lumaAccounts !== "undefined" ? lumaAccounts : null
    readonly property var power: controls.energy || null
    readonly property var profile: controls.systemInfo
    readonly property bool system: section === "System"
    readonly property bool account: section === "Accounts"
    readonly property bool privacy: section === "Privacy"
    readonly property var sensors: typeof lumaPrivacy !== "undefined" ? lumaPrivacy : null
    readonly property bool alerts: section === "Notifications"
    readonly property bool narrow: width < 390
    readonly property var fields: (Theme.store?.categories || []).reduce((rows,c) => rows.concat(Array.from(c.rows)), [])
    property var device: ({})
    function refreshPage() {
        if (privacy && sensors) sensors.start();
        if (section === "Accounts") accounts?.refresh();

        if (prefs) {
            prefs.clearNotice();
            if (system) device = prefs.resources();
        }
    }
    onSectionChanged: refreshPage()
    Component.onCompleted: refreshPage()
    Timer {
        interval: 5000
        running: page.visible && page.system && !!page.prefs && page.Window.active
        repeat: true
        onTriggered: page.device = page.prefs.resources()
    }
    function size(n) { return (n / 1073741824).toLocaleString(Qt.locale(), "f", 1) + " GiB" }
    function uptime(seconds) {
        const minutes = Math.floor((seconds || 0) / 60);
        return Math.floor(minutes / 1440) + "d  " + Math.floor(minutes / 60) % 24 + "h  " + minutes % 60 + "m";
    }
    component Title: QuickLabel {
        width: parent.width
        font.pixelSize: Theme.px(16)
        font.weight: Font.DemiBold
        height: 35
        verticalAlignment: Text.AlignBottom
        bottomPadding: 4
    }
    component Detail: QuickLabel {
        width: parent.width
        color: Theme.muted
        font.pixelSize: Theme.px(13)
        wrapMode: Text.Wrap
        elide: Text.ElideNone
        topPadding: 3
        bottomPadding: 6
    }
    component Card: Rectangle {
        default property alias elements: body.data
        width: parent.width
        height: body.height + 26
        radius: 9
        color: "#0cffffff"
        border.color: Theme.line
        Column {
            id: body
            x: 14; y: 13
            width: Math.max(1, parent.width - 28)
            spacing: 7
        }
    }
    component Action: QuickButton {
        framed: true
        implicitHeight: 35
    }
    component Entry: TextField {
        width: parent.width
        height: 38
        color: Theme.text
        placeholderTextColor: Theme.muted
        font.pixelSize: Theme.px(14)
        leftPadding: 12
        background: Rectangle {
            color: Theme.base; radius: 6
            border.color: parent.activeFocus ? Theme.tint : Theme.line
        }
        Accessible.name: placeholderText
    }
    component Setting: Rectangle {
        id: row
        property string title
        property bool value
        signal change(bool next)
        width: parent.width
        height: Math.max(53, name.implicitHeight + 18)
        radius: 8
        border.color: hit.visualFocus ? Theme.tint : Theme.line
        color: hit.hovered ? Theme.hover : "#0cffffff"
        QuickLabel {
            id: name
            x: 14; width: Math.max(1, parent.width - 89)
            anchors.verticalCenter: parent.verticalCenter
            text: row.title
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }
        AbstractButton {
            id: hit
            anchors.fill: parent
            hoverEnabled: true
            Accessible.role: Accessible.CheckBox
            Accessible.name: row.title
            Accessible.checked: row.value
            onClicked: row.change(!row.value)
            background: Item {}
            Rectangle {
                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                width: 44; height: 23; radius: 12
                color: row.value ? Theme.selection : "#14ffffff"
                border.color: row.value ? Theme.tint : Theme.muted
                Rectangle {
                    width: 15; height: 15; radius: 8; y: 4
                    x: row.value ? 25 : 4
                    color: row.value ? Theme.text : Theme.muted
                    Behavior on x { NumberAnimation { duration: Theme.ms(120) } }
                }
            }
        }
    }
    component Usage: Column {
        property string label
        property real capacity
        property real free
        width: parent.width
        spacing: 7
        visible: capacity > 0
        RowLayout {
            width: parent.width
            QuickLabel { text: parent.parent.label; Layout.fillWidth: true; Layout.minimumWidth: 0 }
            QuickLabel {
                text: Math.max(0,Math.round((1 - parent.parent.free / (parent.parent.capacity || 1)) * 100)) + "%"
                color: Theme.tint
            }
        }
        Rectangle {
            height: 6; radius: 3; color: Theme.line
            width: parent.width
            Rectangle {
                height: 6; radius: 3; color: Theme.tint
                width: parent.width * Math.min(1, Math.max(0, 1 - parent.parent.free / (parent.parent.capacity || 1)))
            }
        }
        Detail { text: page.size(parent.free) + " available of " + page.size(parent.capacity) }
    }
    Column {
        visible: page.account
        width: page.width; spacing: 6
        property bool adding: false
        id: accountPage
        function dismiss() {
            adding = false;
            username.clear();
            realName.clear();
        }
        onVisibleChanged: if (!visible && username && realName) dismiss()
        Connections {
            target: page.accounts
            function onCreated() { accountPage.dismiss() }
        }
        Connections {
            target: page.Window.window
            function onActiveChanged() {
                if (page.Window.active && page.account) page.accounts?.refresh();
            }
        }
        Title { text: "Sign-in options" }
        Card {
            RowLayout {
                width: parent.width; spacing: 10
                Icon { name: "lock"; size: 20; visible: !page.narrow }
                QuickLabel {
                    text: "Linux password"
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                }
                Action {
                    objectName: "account-change-password"
                    text: "Change password"
                    enabled: !!page.accounts?.canChange && !page.accounts?.busy
                    onClicked: page.accounts.changePassword()
                }
            }
            Detail {
                text: page.accounts?.preview ? "Account changes are disabled in preview sessions."
                    : page.accounts?.canChange ? "A terminal opens for the system password tool. Your typing stays hidden."
                    : "Install passwd and a supported terminal such as Kitty to change passwords."
            }
        }
        Title { text: "Other accounts" }
        Card {
            RowLayout {
                width: parent.width; spacing: 8
                QuickLabel {
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    text: "Local users"; font.weight: Font.DemiBold
                }
                Action {
                    objectName: "accounts-refresh"
                    glyph: "refresh-cw"; text: "Refresh"
                    enabled: !!page.accounts && !page.accounts.busy
                    onClicked: page.accounts.refresh()
                }
                Action {
                    objectName: "account-add"
                    text: "Add account"; primary: true
                    enabled: !!page.accounts && !page.accounts.busy
                    visible: !accountPage.adding
                    onClicked: {
                        accountPage.adding = true;
                        username.forceActiveFocus();
                    }
                }
            }
            Detail {
                visible: !!text
                text: page.accounts?.serviceError || (!page.accounts?.others.length && !accountPage.adding ? "No other local accounts to show." : "")
            }
            Column {
                width: parent.width; spacing: 7
                visible: accountPage.adding
                readonly property string problem: username.text ? page.accounts?.validate(username.text, realName.text) || "" : ""
                Detail {
                    text: "Create a standard Linux account with its own home folder. An administrator approves creation and the first password."
                }
                Entry {
                    id: username
                    objectName: "account-login"
                    placeholderText: "Username"
                    inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                    maximumLength: 32
                    enabled: !page.accounts?.busy
                    onAccepted: realName.forceActiveFocus()
                }
                Entry {
                    id: realName
                    objectName: "account-full-name"
                    placeholderText: "Full name (optional)"
                    maximumLength: 60
                    enabled: !page.accounts?.busy
                }
                Detail {
                    text: parent.problem || (!page.accounts?.canCreate && !page.accounts?.busy &&
                         !page.accounts?.serviceError && !page.accounts?.preview
                         ? "Creation requires AccountsService, polkit and the system password tool." : "")
                    visible: !!text
                }
                Flow {
                    width: parent.width; spacing: 8
                    Action {
                        objectName: "account-create"
                        text: "Create account"; primary: true
                        enabled: !!page.accounts?.canCreate && !!username.text && !parent.parent.problem
                        onClicked: page.accounts.create(username.text, realName.text)
                    }
                    Action {
                        text: "Cancel"
                        enabled: !page.accounts?.busy
                        onClicked: accountPage.dismiss()
                    }
                }
            }
            Detail {
                objectName: "account-notice"
                text: page.accounts?.notice || ""
                visible: !!text
                color: Theme.tint
            }
            Repeater {
                model: page.accounts?.others || []
                Column {
                    id: person
                    required property var modelData
                    width: parent.width
                    spacing: 8
                    Rectangle { width: parent.width; height: 1; color: Theme.line }
                    RowLayout {
                        width: parent.width; spacing: 10
                        Icon { name: "user"; size: 18; visible: !page.narrow }
                        ColumnLayout {
                            Layout.fillWidth: true; Layout.minimumWidth: 0
                            QuickLabel {
                                text: person.modelData.name || person.modelData.login
                                Layout.fillWidth: true; Layout.minimumWidth: 0
                            }
                            QuickLabel {
                                text: (person.modelData.name ? person.modelData.login + " · " : "") +
                                    (person.modelData.admin ? "Administrator" : "Standard") +
                                    (person.modelData.setup ? " · Needs password" : person.modelData.locked ? " · Locked" : "")
                                color: Theme.muted
                                font.pixelSize: Theme.px(13)
                                Layout.fillWidth: true; Layout.minimumWidth: 0
                            }
                        }
                        Action {
                            objectName: "account-setup-" + person.modelData.login
                            text: "Set password"
                            visible: person.modelData.setup
                            enabled: !!page.accounts?.canCreate
                            primary: true
                            onClicked: page.accounts.setupPassword(person.modelData.login)
                        }
                    }
                }
            }
        }
        Title { text: "Your Luma profile" }
        Card {
            RowLayout {
                width: parent.width; spacing: 14
                Rectangle {
                    radius: 26; width: 52; height: 52
                    color: Theme.selection
                    border.color: Theme.tint
                    Icon { anchors.centerIn: parent; name: "user"; size: 26; visible: !letter.visible }
                    QuickLabel {
                        id: letter
                        anchors.centerIn: parent
                        font.pixelSize: Theme.px(21)
                        text: Array.from(display.text)[0]?.toUpperCase() || ""
                        visible: !!page.prefs?.monogram && !page.prefs?.anonymous
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    QuickLabel {
                        id: display
                        Layout.fillWidth: true; Layout.minimumWidth: 0
                        font.pixelSize: Theme.px(18); font.weight: Font.DemiBold
                        text: page.prefs?.anonymous ? "User" : page.prefs?.displayName || page.profile.user || "User"
                    }
                    QuickLabel {
                        Layout.fillWidth: true; Layout.minimumWidth: 0
                        color: Theme.muted; text: "Start menu"
                    }
                }
            }
            Detail { text: "Choose the name shown in Start. Your Linux login and home folder stay the same." }
            TextField {
                id: aliasField
                objectName: "session-display-name"
                width: parent.width
                height: 38
                maximumLength: 40
                placeholderText: page.profile.user || "Display name"
                placeholderTextColor: Theme.muted
                color: Theme.text
                text: page.prefs?.displayName || ""
                font.pixelSize: Theme.px(14)
                leftPadding: 12
                background: Rectangle {
                    color: Theme.base; radius: 6
                    border.color: aliasField.activeFocus ? Theme.tint : Theme.line
                }
                onAccepted: save.clicked()
            }
            Flow {
                width: parent.width; spacing: 8
                Action {
                    id: save
                    objectName: "session-name-save"
                    text: "Save name"; primary: true
                    enabled: aliasField.text !== (page.prefs?.displayName || "")
                    onClicked: if (page.prefs?.setName(aliasField.text)) aliasField.text = page.prefs.displayName
                }
                Action {
                    text: "Reset"
                    onClicked: if (page.prefs?.setName("")) aliasField.text = ""
                }
                Action { text: "Open home"; enabled: !!page.profile.home; onClicked: page.prefs?.openHome() }
            }
        }
        Setting {
            title: "Use my initial as the profile icon"
            value: !!page.prefs?.monogram
            onChange: next => page.prefs.setMonogram(next)
        }
    }
    Setting {
        visible: page.account || page.privacy
        objectName: "session-hide-account"
        title: "Hide my name and initial in Start"
        value: !!page.prefs?.anonymous
        onChange: next => page.prefs.setAnonymous(next)
    }
    Column {
        visible: page.privacy
        width: page.width; spacing: 6
        Title { text: "Microphone and camera" }
        Card {
            width: page.width
            Repeater {
                model: [
                    {name: "Microphone", icon: "mic", users: page.sensors?.microphones || []},
                    {name: "Camera", icon: "video-camera", users: page.sensors?.cameras || []}
                ]
                RowLayout {
                    required property var modelData
                    width: parent.width
                    spacing: 11
                    Icon { name: modelData.icon; size: 19; color: modelData.users.length ? "#51d9a8" : Theme.muted }
                    Detail {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        color: modelData.users.length ? Theme.text : Theme.muted
                        text: modelData.name + "  ·  " + (modelData.users.length ? modelData.users.join(", ") :
                              page.sensors?.connected ? "No active capture detected" : "PipeWire unavailable")
                    }
                }
            }
        }
        Detail { text: "Shows active PipeWire capture streams and direct camera access visible to your account. No audio, video or usage history is saved." }
        Title { text: "Clipboard" }
        Setting {
            objectName: "session-clipboard"
            title: "Remember new clipboard items"
            value: !!page.prefs?.capture
            onChange: next => page.prefs.setCapture(next)
        }
        Detail {
            text: "Pausing stops new entries. Use " + (Theme.shortcut(6) || "Clipboard history") +
                  " to remove existing entries or clear all. Items stay in memory until you sign out."
        }
        Title { text: "Previews" }
        Detail { text: "Control what appears in banners, taskbar previews and Files. These preferences also follow your personalization profile." }
    }
    Column {
        visible: page.alerts
        width: page.width; spacing: 6
        Setting {
            title: "Do not disturb"
            value: !!controls.focus
            enabled: !!controls.focusAvailable && !controls.busy
            opacity: enabled ? 1 : .55
            onChange: controls.toggle("focus")
        }
        Detail { text: controls.focus ? "New banners are silenced. Open Notification Center to see them." : "Set the location and duration of notification banners." }
    }
    Repeater {
        model: page.alerts ? (Theme.store?.categories || []).find(c => c.key === "alerts")?.rows || []
              : page.privacy ? page.fields.filter(f => ["toastPrivate","hoverPreviews","filesThumbnails","filesPreview","startPlaces"].includes(f.key)) : []
        PreferenceRow {
            required property var modelData
            field: modelData
            width: page.width
            visible: field.key !== "toastActions" || !Theme.options.toastPrivate
        }
    }
    Action {
        visible: page.alerts
        text: "Send test notification"
        onClicked: page.prefs?.testBanner()
    }
    Column {
        visible: page.system && !!page.prefs
        width: page.width; spacing: 6
        Title { text: "Device & storage" }
        Card {
            QuickLabel {
                text: page.device.host || "This computer"
                width: parent.width
                font.weight: Font.DemiBold
                font.pixelSize: Theme.px(17)
            }
            Detail {
                text: [page.device.processor, page.device.architecture, page.device.threads > 0 ? page.device.threads + " logical CPUs" : "",
                       "Up " + page.uptime(page.device.uptime)].filter(Boolean).join("  ·  ")
            }
            Usage { label: "Memory"; capacity: page.device.memory || 0; free: page.device.available || 0 }
            Usage { label: "Home storage"; capacity: page.device.capacity || 0; free: page.device.free || 0 }
            Flow {
                width: parent.width; spacing: 8
                Action {
                    text: "Copy specifications"
                    onClicked: {
                        const sys = page.profile, dev = page.device;
                        appActions.copyText([sys.system, "Kernel " + sys.kernel, "Luma " + sys.version, "Qt " + sys.qt,
                                             dev.processor, dev.architecture, page.size(dev.memory) + " RAM"].filter(Boolean).join("\n"));
                        copied.visible = true; cooldown.restart();
                    }
                }
                Action { text: "Open Files"; enabled: !!page.profile.home; onClicked: page.prefs?.openHome() }
                Action { text: "Displays"; onClicked: page.navigate("Displays") }
            }
            Detail {
                id: copied; visible: false; text: "Copied system specifications."
                Timer { id: cooldown; interval: 2400; onTriggered: copied.visible = false }
            }
        }
        Title { visible: energy.visible; text: "Power" }
        Card {
            id: energy
            visible: !!page.power && (page.power.battery >= 0 || page.power.profiles.length > 0)
            QuickLabel {
                width: parent.width
                visible: !!page.power && page.power.battery >= 0
                text: (page.power?.charging ? "Charging" : "Battery") + "  ·  " + (page.power?.battery ?? 0) + "%"
            }
            Flow {
                width: parent.width; spacing: 6
                Repeater {
                    model: page.power?.profiles || []
                    Action {
                        required property string modelData
                        text: ({"power-saver":"Power saver",balanced:"Balanced",performance:"Performance"})[modelData] || modelData
                        primary: page.power.profile === modelData
                        enabled: !page.power.busy
                        onClicked: page.power.setProfile(modelData)
                    }
                }
            }
        }
    }
    Detail { visible: !!text; text: page.prefs?.message || Theme.store?.error || "" }
}
