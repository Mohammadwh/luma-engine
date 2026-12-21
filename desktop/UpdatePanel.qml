pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: panel
    implicitHeight: body.implicitHeight + 32
    color: Theme.panel
    radius: Theme.radius
    border.color: Theme.line
    property string pending: ""
    readonly property var diagnostics: typeof lumaDiagnostics !== "undefined" ? lumaDiagnostics : null
    property bool showingChecks: false
    property bool confirmingClear: false
    property int incidentLimit: 4

    function refreshReport() {
        confirmingClear = false
        incidentLimit = 4
        diagnostics.refresh()
        showingChecks = true
        lumaUpdate.run("health")
    }
    function incidentTitle(item) {
        const service = ({shell:"Desktop", auth:"Authentication", cast:"Screen sharing",
                          compositor:"Compositor", xwayland:"XWayland"})[item.service]
        const event = ({signal:"Signal", exit:"Exit code", spawn:"Start failed", panic:"Panic"})[item.event]
        return service + "  ·  " + event + (item.code ? " " + item.code : "")
    }
    function incidentTime(item) {
        const stamp = Qt.formatDateTime(new Date(item.epoch * 1000), "yyyy-MM-dd  HH:mm:ss")
        return stamp + (item.restarts ? "  ·  Restarts " + item.restarts : "")
    }
    component Copy: Text {
        textFormat: Text.PlainText
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        color: Theme.text
        wrapMode: Text.Wrap
    }
    component Action: Button {
        id: b
        enabled: !lumaUpdate.busy
        implicitWidth: contentItem.implicitWidth + 24
        implicitHeight: Math.max(36, contentItem.implicitHeight + 12)
        opacity: enabled ? 1 : .55
        contentItem: Copy { text: b.text; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
        background: Rectangle {
            radius: Math.min(Theme.radius,7)
            color: b.hovered ? Theme.hover : Theme.base
            border.color: b.visualFocus ? Theme.tint : Theme.line
        }
    }
    Column {
        id: body
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 16 }
        spacing: 11
        RowLayout {
            width: parent.width
            Copy { text: "Luma Update"; font.weight: Font.DemiBold; font.pixelSize: Theme.px(17); Layout.fillWidth: true }
            BusyIndicator { visible: running; running: lumaUpdate.busy; implicitHeight: 22; implicitWidth: 22 }
            Copy { text: lumaUpdate.revision; color: Theme.tint }
        }
        Copy { width: parent.width; visible: !!text; text: lumaUpdate.notice }
        Flow {
            width: parent.width; spacing: 7
            Action { text: "Check for updates"; onClicked: {panel.pending=""; lumaUpdate.run("check")} }
            Action { visible: lumaUpdate.available; text: "Install " + lumaUpdate.latest; onClicked: panel.pending="install" }
            Action { visible: lumaUpdate.canRollback; text: "Roll back"; onClicked: panel.pending="rollback" }
            Action { text: "Service status"; onClicked: lumaUpdate.run("health") }
        }
        CheckBox {
            id: autoCheck
            width: parent.width; checked: lumaUpdate.automatic
            onToggled: lumaUpdate.automatic = checked
            text: "Check for new releases daily"
            contentItem: Copy { leftPadding: autoCheck.indicator.width + 10; text: autoCheck.text; verticalAlignment: Text.AlignVCenter }
        }
        Copy {
            width: parent.width; visible: !!panel.pending
            text: panel.pending === "install" ? "Download and verify the release, then install Luma and any missing Arch packages. Sign out afterwards."
                  : "Restore the previous desktop for the next sign-in. Personal files and system packages stay in place."
        }
        Row {
            visible: !!panel.pending; spacing: 8
            Action { text: "Confirm"; onClicked: { lumaUpdate.run(panel.pending); panel.pending="" } }
            Action { text: "Cancel"; onClicked: panel.pending="" }
        }
        Copy { width: parent.width; visible: !!text; color: Theme.muted; text: lumaUpdate.status }
        Rectangle { width: parent.width; height: 1; color: Theme.line; visible: !!panel.diagnostics }
        Column {
            visible: !!panel.diagnostics
            width: parent.width
            spacing: 9
            Copy {
                width: parent.width
                text: "Diagnostics & crash history"
                font.weight: Font.DemiBold
                font.pixelSize: Theme.px(17)
            }
            Copy {
                width: parent.width
                color: Theme.muted
                text: "Check the current session and review the last 64 incidents in Luma services. Reports stay on this device."
            }
            Flow {
                width: parent.width; spacing: 7
                Action {
                    objectName: "diagnostics-run"
                    text: panel.showingChecks ? "Run again" : "Run checks"
                    onClicked: panel.refreshReport()
                }
                Action {
                    visible: panel.showingChecks
                    text: "Hide details"
                    onClicked: panel.showingChecks = false
                }
            }
            Column {
                width: parent.width
                visible: panel.showingChecks
                spacing: 9
                Copy {
                    width: parent.width
                    font.weight: Font.DemiBold
                    color: Theme.tint
                    text: panel.diagnostics?.issues ? ("Needs attention  ·  " + panel.diagnostics.issues) : "All local checks passed"
                }
                Repeater {
                    model: panel.diagnostics?.checks ?? []
                    delegate: Column {
                        id: check
                        required property var modelData
                        width: parent.width
                        spacing: 3
                        RowLayout {
                            width: parent.width
                            Copy { Layout.fillWidth: true; text: check.modelData.title }
                            Copy {
                                text: check.modelData.ok ? "OK" : "Review"
                                color: check.modelData.ok ? Theme.muted : "#ffcc97"
                                font.weight: Font.DemiBold
                            }
                        }
                        Copy {
                            width: parent.width
                            visible: !check.modelData.ok
                            text: check.modelData.help
                            color: Theme.muted
                            font.pixelSize: Theme.px(13)
                        }
                    }
                }
                Rectangle { width: parent.width; height: 1; color: Theme.line }
                Copy {
                    width: parent.width
                    text: "Recent incidents  ·  " + (panel.diagnostics?.incidents.length ?? 0)
                    font.weight: Font.DemiBold
                }
                Copy {
                    width: parent.width
                    color: "#ffcc97"
                    text: panel.diagnostics?.warning ?? ""
                    visible: !!text
                }
                Copy {
                    width: parent.width
                    color: Theme.muted
                    visible: !panel.diagnostics?.incidents.length && !panel.diagnostics?.warning
                    text: "No Luma crashes recorded."
                }
                Repeater {
                    model: (panel.diagnostics?.incidents ?? []).slice(0, panel.incidentLimit)
                    delegate: Rectangle {
                        id: incident
                        required property var modelData
                        width: parent.width
                        height: details.implicitHeight + 16
                        radius: Math.min(7, Theme.radius)
                        color: Theme.base
                        Column {
                            id: details
                            x: 12; y: 8
                            width: parent.width - 24; spacing: 3
                            Copy { width: parent.width; text: panel.incidentTitle(incident.modelData) }
                            Copy { width: parent.width; color: Theme.muted; font.pixelSize: Theme.px(12); text: panel.incidentTime(incident.modelData) }
                        }
                    }
                }
                Flow {
                    width: parent.width; spacing: 7
                    Action {
                        visible: (panel.diagnostics?.incidents.length ?? 0) > panel.incidentLimit
                        text: "Show older incidents"
                        onClicked: panel.incidentLimit += 10
                    }
                    Action {
                        objectName: "diagnostics-clear"
                        visible: !panel.confirmingClear && ((panel.diagnostics?.incidents.length ?? 0) > 0 || !!panel.diagnostics?.warning)
                        text: "Clear history…"
                        onClicked: panel.confirmingClear = true
                    }
                }
                Copy {
                    visible: panel.confirmingClear
                    width: parent.width
                    text: "Delete all local crash entries? Previously exported files will be kept."
                }
                Flow {
                    width: parent.width; spacing: 7
                    visible: panel.confirmingClear
                    Action {
                        objectName: "diagnostics-delete"
                        text: "Delete history"
                        onClicked: {
                            panel.confirmingClear = false
                            panel.diagnostics.clearHistory()
                        }
                    }
                    Action { text: "Cancel"; onClicked: panel.confirmingClear = false }
                }
                Copy {
                    width: parent.width
                    color: Theme.muted
                    text: "The private JSON file includes Luma and Qt versions, check results and all listed incidents with timestamps and restart counts. It excludes usernames, file paths and journal text."
                    font.pixelSize: Theme.px(13)
                }
                Action {
                    objectName: "diagnostics-export"
                    text: "Export report…"
                    onClicked: exportPicker.open()
                }
                Copy {
                    width: parent.width
                    wrapMode: Text.WrapAnywhere
                    visible: !!text
                    text: panel.diagnostics?.message ?? ""
                }
            }
        }
    }
    LumaPicker {
        id: exportPicker
        title: "Choose a folder for the diagnostics report"
        foldersOnly: true
        acceptLabel: "Save report"
        onAccepted: panel.diagnostics.exportReport(selectedFolder)
    }
}
