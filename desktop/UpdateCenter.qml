pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Column {
    id: page
    objectName: "updates-page"
    spacing: 12
    readonly property var api: lumaUpdate
    readonly property var shellControl: typeof lumaShellControl !== "undefined" ? lumaShellControl : null
    readonly property bool busy: api.busy
    readonly property string working: ({
        check: "Checking Luma and Arch packages…",
        "check-luma": "Checking Luma releases…",
        "check-packages": "Checking Arch repositories…",
        install: "Installing Luma…",
        upgrade: "Upgrading Arch packages…",
        "update-all": "Downloading and installing updates…",
        rollback: "Restoring the previous desktop…",
        schedule: "Saving the update schedule…",
        pause: "Updating background activity…",
        status: "Reading the update schedule…"
    })[api.operation] || "Working…"
    readonly property int inset: width < 400 ? 12 : 16
    readonly property bool paired: width >= Theme.px(614)
    readonly property real tileWidth: paired ? Math.floor((width - spacing) / 2) : width
    readonly property bool switched: api.sessionSwitched
    readonly property bool canEdit: api.scheduleReady && !busy && !switched
    // Checking only Luma must never promote an unchecked Arch upgrade.
    readonly property bool updatesAvailable: !switched && api.packagesChecked && (api.available || api.packageCount > 0)
    property bool checkingLuma: false
    property string offered: ""
    readonly property bool offerVisible: pending === "install" && !!offered && !switched
    readonly property bool lumaBusy: api.operation === "install" || api.operation === "check-luma"
    property string pending: ""
    property bool showingPackages: false
    property int packagePage: 0
    readonly property int perPage: 10
    readonly property int listed: api.packages.length
    readonly property int packagePages: Math.ceil(listed / perPage)

    // Leave the saved settings intact until the user explicitly authorizes a change.
    property var draft: null
    readonly property bool installing: draft?.install ?? api.autoInstall
    readonly property bool includeLuma: draft?.luma ?? api.autoLuma
    readonly property bool includeArch: draft?.arch ?? api.autoPackages
    readonly property int day: draft?.day ?? api.day
    readonly property int hour: draft?.hour ?? api.hour
    readonly property int minute: draft?.minute ?? api.minute
    readonly property bool dirty: installing !== api.autoInstall || includeLuma !== api.autoLuma ||
        includeArch !== api.autoPackages || day !== api.day || hour !== api.hour || minute !== api.minute
    readonly property bool valid: !installing || includeLuma || includeArch
    readonly property var days: ["Every day", "Mondays", "Tuesdays", "Wednesdays", "Thursdays",
                                 "Fridays", "Saturdays", "Sundays"]
    readonly property var pauses: [1, 4, 24, 168, 720]

    function edit(key, value) {
        const values = {install: installing, luma: includeLuma, arch: includeArch, day, hour, minute};
        values[key] = value;
        draft = values;
        if (!dirty) draft = null;
    }
    function check(operation) {
        pending = "";
        checkingLuma = operation === "check-luma";
        offered = "";
        if (!checkingLuma) {
            showingPackages = false;
            packagePage = 0;
        }
        api.run(operation);
    }
    function twoDigits(count) {
        return Array.from({length: count}, (_, i) => String(i).padStart(2,"0"));
    }
    property bool needsStatus: false
    Component.onCompleted: {
        if (shellControl) shellControl.refresh();
        if (busy) needsStatus = true;
        else api.run("status");
    }
    // Read the local timer state only. This never triggers a network check.
    Timer {
        interval: 60000
        repeat: true
        running: page.visible && page.api.paused && !page.busy && !page.dirty && !page.pending
        onTriggered: page.api.run("status")
    }
    Connections {
        target: page.api
        function onChanged() {
            if (page.api.busy) return;
            if (page.checkingLuma) {
                page.checkingLuma = false;
                if (page.api.available && page.api.latest) {
                    page.offered = page.api.latest;
                    page.pending = "install";
                }
            }
            if (page.needsStatus) {
                page.needsStatus = false;
                page.api.run("status");
                return;
            }
            if (page.draft && !page.dirty) page.draft = null;
            if (page.packagePage >= page.packagePages) page.packagePage = 0;
            if (!page.listed) page.showingPackages = false;
        }
    }

    component Card: Rectangle {
        color: Theme.panel
        border.color: Theme.line
        radius: Theme.radius
    }
    component Detail: Text {
        textFormat: Text.PlainText
        color: Theme.muted
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(13)
        wrapMode: Text.Wrap
    }
    component Heading: Detail {
        font.weight: Font.DemiBold
        font.pixelSize: Theme.px(16)
        color: Theme.text
    }
    component Action: QuickButton {
        enabled: !page.busy
        framed: true
        implicitHeight: Math.max(34, Theme.px(30))
    }
    component Toggle: AbstractButton {
        id: toggle
        required property bool value
        property string description: ""
        width: parent.width
        implicitHeight: Math.max(36, labels.implicitHeight + 8)
        hoverEnabled: true
        opacity: enabled ? 1 : .55
        Accessible.name: text
        Accessible.description: description
        Accessible.role: Accessible.CheckBox
        Accessible.checked: value
        contentItem: RowLayout {
            spacing: 12
            Column {
                id: labels
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 3
                Detail {
                    width: parent.width
                    text: toggle.text
                    color: Theme.text
                    font.pixelSize: Theme.px(14)
                    font.weight: Font.Medium
                }
                Detail { width: parent.width; text: toggle.description; visible: !!text }
            }
            Rectangle {
                implicitWidth: 42
                implicitHeight: 23
                radius: 12
                color: toggle.value ? Theme.tint : (toggle.hovered ? Theme.hover : Theme.base)
                border.color: toggle.visualFocus ? Theme.text : toggle.value ? Theme.tint : Theme.muted
                border.width: toggle.visualFocus ? 2 : 1
                Rectangle {
                    width: 15; height: 15; radius: 8
                    x: toggle.value ? 23 : 4
                    anchors.verticalCenter: parent.verticalCenter
                    color: toggle.value ? Theme.tintInk : Theme.text
                    Behavior on x { NumberAnimation { duration: Theme.ms(120) } }
                }
            }
        }
    }

    Card {
        width: parent.width
        height: overview.implicitHeight + page.inset * 2
        color: Qt.tint(Theme.panel, Qt.alpha(Theme.tint, .055))
        Column {
            id: overview
            x: page.inset; y: page.inset; width: parent.width - 2*x
            spacing: 9
            GridLayout {
                width: parent.width
                columns: width > Theme.px(459) ? 2 : 1
                columnSpacing: 14
                rowSpacing: 10
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    Icon { name: "refresh-cw"; color: Theme.tint; size: 26; visible: !page.busy }
                    BusyIndicator { running: page.busy; visible: running; implicitWidth: 26; implicitHeight: 26 }
                    Column {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 4
                        Heading {
                            width: parent.width
                            text: page.busy ? page.working : page.switched ? "Desktop session changed" :
                                page.offerVisible ? "Luma update available" :
                                page.updatesAvailable ? "Updates available" :
                                page.api.packagesChecked && !!page.api.lumaMessage ? "Update check complete" :
                                "Keep Luma up to date"
                        }
                        Detail {
                            width: parent.width
                            visible: !!text
                            text: page.switched ? "Reopen Settings from the new session to check for updates again." :
                                page.offerVisible ? "Review the version below. This will not run a full Arch upgrade." :
                                page.api.paused ? "Automatic updates paused until " + page.api.pausedUntil :
                                page.api.autoInstall && page.api.nextRun ? "Next run  ·  " + page.api.nextRun :
                                page.updatesAvailable ? "Update all includes Arch packages and Luma." :
                                "Check for desktop and system updates."
                        }
                    }
                }
                Action {
                    objectName: "updates-check"
                    enabled: !page.busy && !page.switched && !page.offerVisible
                    text: page.updatesAvailable ? "Update all" : "Check for updates"
                    primary: page.updatesAvailable
                    onClicked: {
                        if (page.updatesAvailable) page.pending = "update-all";
                        else page.check("check");
                    }
                }
            }
            Detail {
                objectName: "updates-notice"
                width: parent.width
                visible: !!text
                color: Theme.text
                text: page.api.notice
            }
        }
    }
    Grid {
        columns: page.paired ? 2 : 1
        spacing: page.spacing
        Card {
            width: page.tileWidth
            height: (page.paired ? Math.max(lumaBody.implicitHeight, archBody.implicitHeight) : lumaBody.implicitHeight) + 2*page.inset
            Column {
                id: lumaBody
                x: page.inset; y: page.inset; width: parent.width - 2*x
                spacing: 10
                RowLayout {
                    width: parent.width
                    Icon { name: "monitor"; size: 19; color: Theme.tint }
                    Heading { Layout.fillWidth: true; text: "Luma" }
                    Detail { text: page.api.revision; color: Theme.tint; visible: lumaBody.width > Theme.px(235) }
                }
                Detail { width: parent.width; visible: lumaBody.width <= Theme.px(235); text: page.api.revision }
                Detail {
                    width: parent.width
                    objectName: "updates-luma-status"
                    text: page.offerVisible ? "Install Luma " + page.offered + "? Administrator approval is required. Missing dependencies may be installed." :
                          page.lumaBusy ? page.working :
                          page.api.lumaMessage || "Check for a stable release without upgrading Arch packages."
                }
                Detail {
                    objectName: "updates-shell-status"
                    width: parent.width
                    visible: !!text
                    text: page.shellControl?.status || ""
                }
                Flow {
                    width: parent.width; spacing: 7
                    Action {
                        objectName: "updates-luma"
                        visible: !page.offerVisible
                        enabled: !page.busy && !page.switched
                        primary: true
                        text: "Update Luma"
                        hint: "Check GitHub for Luma updates only"
                        onClicked: page.check("check-luma")
                    }
                    Action {
                        objectName: "updates-install"
                        visible: page.offerVisible
                        enabled: !page.busy && page.api.available && page.api.latest === page.offered
                        primary: true
                        text: "Install " + page.offered
                        onClicked: {
                            page.pending = "";
                            page.offered = "";
                            page.api.run("install");
                        }
                    }
                    Action {
                        objectName: "updates-cancel-install"
                        visible: page.offerVisible
                        text: "Cancel"
                        onClicked: { page.pending = ""; page.offered = ""; }
                    }
                    Action {
                        objectName: "updates-restart-shell"
                        text: "Restart shell"
                        visible: !!page.shellControl && !page.offerVisible
                        enabled: !page.busy && !!page.shellControl?.ready
                        onClicked: page.pending = "restart-shell"
                    }
                    Action {
                        objectName: "updates-rollback"
                        visible: page.api.canRollback && !page.offerVisible
                        text: "Roll back"
                        onClicked: page.pending = "rollback"
                    }
                }
            }
        }
        Card {
            width: page.tileWidth
            height: (page.paired ? Math.max(lumaBody.implicitHeight, archBody.implicitHeight) : archBody.implicitHeight) + 2*page.inset
            Column {
                id: archBody
                x: page.inset; y: page.inset; width: parent.width - 2*x
                spacing: 10
                RowLayout {
                    width: parent.width
                    Icon { name: "archive"; size: 19; color: Theme.tint }
                    Heading { Layout.fillWidth: true; text: "Arch packages" }
                    Detail { visible: page.api.packagesChecked; text: String(page.api.packageCount); color: Theme.tint }
                }
                Detail {
                    width: parent.width
                    text: page.api.packageMessage || "System packages from configured pacman repositories."
                }
                Flow {
                    width: parent.width; spacing: 7
                    Action {
                        objectName: "updates-package-details"
                        visible: page.listed > 0
                        text: page.showingPackages ? "Hide details" : "View packages"
                        onClicked: page.showingPackages = !page.showingPackages
                    }
                }
            }
        }
    }
    Card {
        width: parent.width
        visible: ["restart-shell", "update-all", "rollback"].includes(page.pending)
        height: confirm.implicitHeight + 2*page.inset
        border.color: Theme.tint
        Column {
            id: confirm
            x: page.inset; y: page.inset; width: parent.width - 2*x
            spacing: 8
            Heading {
                width: parent.width
                text: page.pending === "restart-shell" ? "Restart the desktop shell?" :
                      page.pending === "update-all" ? "Download and install all updates?" : "Restore the previous Luma release?"
            }
            Detail {
                width: parent.width
                text: page.pending === "restart-shell"
                    ? "Your apps and windows stay open. The taskbar and desktop reload. Temporary notifications and clipboard history will clear."
                    : page.pending === "update-all"
                    ? "Packages of 10 MiB or more download one at a time, largest first. Smaller files download together (up to six). All packages are verified and installed in a single full upgrade, then Luma is updated. Keep your computer on."
                    : "The previous desktop will be available at sign-in. Personal files and Arch packages stay in place."
            }
            Flow {
                width: parent.width; spacing: 8
                Action {
                    objectName: "updates-confirm"
                    text: "Confirm"
                    primary: true
                    onClicked: {
                        const op = page.pending;
                        page.pending = "";
                        if (op === "restart-shell") page.shellControl.restart();
                        else page.api.run(op);
                    }
                }
                Action { objectName: "updates-cancel"; text: "Cancel"; onClicked: page.pending = "" }
            }
        }
    }
    Card {
        width: parent.width
        visible: page.showingPackages && page.listed > 0
        height: packageBody.implicitHeight + 2*page.inset
        Column {
            id: packageBody
            x: page.inset; y: page.inset; width: parent.width - 2*x
            spacing: 8
            Heading { text: "Packages · largest downloads first" }
            Detail {
                objectName: "updates-package-list"
                width: parent.width
                color: Theme.text
                lineHeight: 1.5
                text: page.showingPackages ? page.api.packages.slice(page.packagePage * page.perPage,
                    (page.packagePage + 1) * page.perPage).join("\n") : ""
            }
            Detail {
                visible: page.api.packageCount > page.listed
                width: parent.width
                text: "Showing the first " + page.listed + " of " + page.api.packageCount + " packages."
            }
            Flow {
                width: parent.width
                visible: page.packagePages > 1
                spacing: 8
                Action { text: "Previous"; enabled: page.packagePage > 0; onClicked: page.packagePage-- }
                Detail { height: 34; verticalAlignment: Text.AlignVCenter; text: (page.packagePage + 1) + " / " + page.packagePages }
                Action { objectName: "updates-next"; text: "Next"; enabled: page.packagePage+1 < page.packagePages; onClicked: page.packagePage++ }
            }
        }
    }

    Card {
        width: parent.width
        height: schedule.implicitHeight + page.inset*2
        Column {
            id: schedule
            x: page.inset; y: page.inset; width: parent.width - 2*x
            spacing: 10
            RowLayout {
                width: parent.width
                Icon { name: "clock"; size: 19; color: Theme.tint }
                Heading { Layout.fillWidth: true; text: "Schedule" }
                Action {
                    objectName: "updates-refresh"
                    text: "Refresh schedule"
                    glyph: "refresh-cw"
                    enabled: !page.busy && !page.dirty
                    onClicked: page.api.run("status")
                }
            }
            Detail {
                width: parent.width
                visible: !page.api.scheduleReady && !page.busy
                text: "Schedule unavailable. Refresh to try again."
            }
            Toggle {
                objectName: "updates-auto-install"
                text: "Install updates automatically"
                description: "Applies to this computer. Save the schedule with administrator approval."
                enabled: page.canEdit
                value: page.installing
                onClicked: page.edit("install", !value)
            }
            Column {
                width: parent.width
                visible: page.installing
                enabled: page.canEdit
                spacing: 10
                Flow {
                    width: parent.width; spacing: 8
                    Repeater {
                        model: ["Luma", "Arch packages"]
                        Action {
                            required property int index
                            required property string modelData
                            readonly property bool selected: index === 0 ? page.includeLuma : page.includeArch
                            objectName: index === 0 ? "updates-scope-luma" : "updates-scope-arch"
                            text: modelData
                            primary: selected
                            Accessible.role: Accessible.CheckBox
                            Accessible.checked: selected
                            onClicked: page.edit(index === 0 ? "luma" : "arch", !selected)
                        }
                    }
                }
                Detail {
                    width: parent.width
                    text: !page.valid ? "Choose at least one update source." :
                        page.includeArch ? "Arch upgrades run pacman -Syu without further confirmation." :
                                           "Luma may also install missing dependencies."
                    color: page.valid ? Theme.muted : "#ffc291"
                }
                Detail { width: parent.width; text: "Local time  ·  24-hour clock" }
                Flow {
                    width: parent.width
                    spacing: 8
                    PreferenceSelect {
                        objectName: "updates-day"
                        Accessible.name: "Repeat"
                        width: Math.min(schedule.width, Theme.px(148))
                        model: page.days
                        currentIndex: page.day
                        onActivated: index => page.edit("day", index)
                    }
                    Row {
                        spacing: 5
                        PreferenceSelect {
                            objectName: "updates-hour"
                            Accessible.name: "Hour"
                            width: Math.min((schedule.width - 24)/2, Theme.px(74))
                            model: page.twoDigits(24)
                            currentIndex: page.hour
                            onActivated: index => page.edit("hour", index)
                        }
                        QuickLabel { text: ":"; height: 34 }
                        PreferenceSelect {
                            objectName: "updates-minute"
                            Accessible.name: "Minute"
                            width: Math.min((schedule.width - 24)/2, Theme.px(74))
                            model: page.twoDigits(60)
                            currentIndex: page.minute
                            onActivated: index => page.edit("minute", index)
                        }
                    }
                }
                Detail {
                    width: parent.width
                    text: "If the computer is off, missed updates can run when it comes back online."
                }
            }
            Detail {
                objectName: "updates-unsaved"
                width: parent.width
                color: Theme.tint
                visible: page.dirty
                text: page.installing ? "Schedule changes are pending." : "Save to turn automatic installation off."
            }
            Flow {
                width: parent.width
                visible: page.dirty
                spacing: 7
                Action {
                    objectName: "updates-save"
                    text: "Save schedule"
                    enabled: page.canEdit && page.valid
                    primary: true
                    onClicked: page.api.saveSchedule(page.installing, page.includeLuma, page.includeArch,
                                                     page.day, page.hour, page.minute)
                }
                Action { objectName: "updates-discard"; text: "Discard"; onClicked: page.draft = null }
            }
            Detail {
                width: parent.width
                visible: !!page.api.lastRun
                text: "Last run  ·  " + page.api.lastRun
            }
            Rectangle { width: parent.width; height: 1; color: Theme.line }
            Toggle {
                objectName: "updates-notify"
                text: "Check daily and notify me"
                description: "Check both sources for this account without installing updates."
                value: page.api.automatic
                enabled: !page.busy
                onClicked: page.api.automatic = !value
            }
        }
    }

    Card {
        width: parent.width
        height: pauseBody.implicitHeight + 2*page.inset
        Column {
            id: pauseBody
            x: page.inset; y: page.inset; width: parent.width - 2*x
            spacing: 9
            Heading { width: parent.width; text: "Pause background updates" }
            Detail {
                width: parent.width
                text: (page.api.paused ? "Paused until " + page.api.pausedUntil + ". " : "") +
                      "Pauses automatic installations and daily checks. Manual updates stay available."
            }
            Flow {
                width: parent.width; spacing: 8
                PreferenceSelect {
                    id: pauseDuration
                    objectName: "updates-duration"
                    Accessible.name: "Pause duration"
                    width: Math.min(pauseBody.width, Theme.px(126))
                    model: ["1 hour", "4 hours", "1 day", "1 week", "30 days"]
                    currentIndex: 2
                    enabled: page.canEdit
                }
                Action {
                    objectName: "updates-pause"
                    text: page.api.paused ? "Change pause" : "Pause"
                    enabled: page.canEdit
                    onClicked: page.api.pause(page.pauses[pauseDuration.currentIndex])
                }
                Action {
                    objectName: "updates-resume"
                    text: "Resume now"
                    visible: page.api.paused
                    enabled: page.canEdit
                    primary: true
                    onClicked: page.api.pause(0)
                }
            }
        }
    }
}
