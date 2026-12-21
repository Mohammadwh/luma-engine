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
    }
}
