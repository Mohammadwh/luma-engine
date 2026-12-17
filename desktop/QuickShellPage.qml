pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Column {
    id: page
    spacing: 9
    readonly property var manager: typeof quickShellManager !== "undefined" ? quickShellManager : null
    readonly property bool disabled: !manager || !!manager.preview
    function saveDesign(path) { page.manager.createClock(corner.currentIndex,page.clockAccent.toString(),clockSize.currentIndex,clockFormat.currentIndex,finish.currentIndex,[8,22,64,96][distance.currentIndex],curvature.currentIndex*12,dateMode.currentIndex === 0,path) }
    property string pending: ""
    property color clockAccent: Theme.tint
    property bool restart: false
    onVisibleChanged: {
        pending = ""
        if (visible) manager?.refresh()
    }
    Timer {
        running: page.visible && !!page.manager?.running && !page.manager?.busy
        interval: 4500
        repeat: true
        onTriggered: page.manager.refresh()
    }
    component Description: QuickLabel {
        width: parent.width
        font.pixelSize: Theme.px(13)
        color: Theme.muted
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }
    component Card: Rectangle {
        default property alias elements: body.data
        width: parent.width
        height: body.implicitHeight + 28
        color: "#0dffffff"
        radius: 11
        border.color: Theme.line
        Column {
            id: body
            x: 14; y: 14; width: parent.width-28; spacing: 9
        }
    }
    component Button: QuickButton {
        framed: true
        enabled: !page.disabled && !page.manager?.busy
    }
    RowLayout {
        width: parent.width
        QuickLabel {
            text: "Quickshell profiles"
            font.pixelSize: Theme.px(17)
            font.weight: Font.DemiBold
            Layout.fillWidth: true
        }
        Button {
            text: "Folder"
            onClicked: page.manager.folder("")
        }
        QuickButton {
            objectName: "qs-refresh"
            glyph: "refresh-cw"; text: "Refresh"
            framed: true
            onClicked: { page.pending = ""; page.manager?.refresh(); }
        }
    }
    Description {
        text: page.disabled ? "Profile actions are unavailable in private previews."
              : !page.manager.available ? "Install Quickshell (qs) and sign in to a Wayland session to run a profile."
              : "Manage your own shell.qml files here. A profile starts only when you confirm. Luma controls just the instance you start here."
    }
    Card {
        RowLayout {
            width: parent.width
            Rectangle {
                implicitWidth: 48; implicitHeight: 48; radius: 13
                color: Qt.alpha(Theme.tint,.16)
                Icon { anchors.centerIn: parent; name: "clock"; color: Theme.tint; size: 25 }
            }
            ColumnLayout {
                Layout.fillWidth: true
                QuickLabel { text: "Create a clock"; font.weight: Font.DemiBold }
                QuickLabel {
                    text: "Choose a layout, time format and accent. Each profile is saved separately."
                    font.pixelSize: Theme.px(12); color: Theme.muted
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                }
            }
        }
        Rectangle {
            width: parent.width
            height: 100
            radius: 10
            color: "#161f35"
            Rectangle {
                anchors.centerIn: parent
                width: 166 + clockSize.currentIndex*24
                height: 62 + clockSize.currentIndex*12
                radius: curvature.currentIndex * 12
                color: ["#e111192b","#9911192b","transparent"][finish.currentIndex] ?? "transparent"
                border.color: finish.currentIndex === 2 ? "transparent" : page.clockAccent
                Column {
                    anchors.centerIn: parent
                    Text { anchors.horizontalCenter: parent.horizontalCenter; color: "white"; font.bold: true; font.pixelSize: 22+clockSize.currentIndex*5; text: ["18:42","6:42 PM","18:42:09"][clockFormat.currentIndex] ?? "" }
                    Text { visible: dateMode.currentIndex === 0; anchors.horizontalCenter: parent.horizontalCenter; color: page.clockAccent; text: Qt.formatDate(new Date(),"dddd, MMM d") }
                }
            }
        }
        Flow {
            width: parent.width
            spacing: 8
            Repeater {
                model: [Theme.tint.toString(),"#79cfff","#b59aff","#ff819e","#ffbd72","#5bd6af","#ffffff"]
                delegate: Rectangle {
                    required property string modelData
                    color: modelData; width: 28; height: 28; radius: 14
                    border.width: Qt.colorEqual(page.clockAccent,color) ? 3 : 0
                    border.color: Theme.text
                    Accessible.name: "Clock accent " + modelData
                    Accessible.role: Accessible.Button
                    activeFocusOnTab: true
                    Keys.onSpacePressed: page.clockAccent = modelData
                    Accessible.onPressAction: page.clockAccent = modelData
                    MouseArea { anchors.fill: parent; onClicked: page.clockAccent = parent.color }
                }
            }
        }
        Flow {
            width: parent.width
            spacing: 8
            PreferenceSelect { id: clockSize; width: 145; model: ["Small","Medium","Large"]; currentIndex: 1; Accessible.name: "Clock size" }
            PreferenceSelect { id: clockFormat; width: 145; model: ["24 hour","12 hour","With seconds"]; Accessible.name: "Time format" }
            PreferenceSelect { id: finish; width: 145; model: ["Dark","Glass","Transparent"]; Accessible.name: "Clock background" }
            PreferenceSelect { id: curvature; width: 145; currentIndex: 2; model: ["Square","Soft corners","Rounded","Pill"]; Accessible.name: "Corner radius" }
            PreferenceSelect { id: distance; width: 145; currentIndex: 1; model: ["Edge · 8 px","Inset · 22 px","Inset · 64 px","Inset · 96 px"]; Accessible.name: "Screen margins" }
            PreferenceSelect { id: dateMode; width: 145; model: ["Time and date","Time only"]; Accessible.name: "Show date" }
        }
        RowLayout {
            width: parent.width
            PreferenceSelect {
                id: corner
                model: ["Top right","Top left","Bottom right","Bottom left"]
                Accessible.name: "Clock corner"
                Layout.fillWidth: true
                Layout.minimumWidth: 50
            }
            Button {
                objectName: "qs-create"
                text: "Create profile"
                onClicked: page.saveDesign("")
            }
        }
    }
    Description {
        visible: !!text
        text: page.manager?.message || ""
        color: Theme.tint
    }
    Card {
        visible: !!page.manager?.running
        QuickLabel { text: "Running"; font.weight: Font.DemiBold }
        Description { text: page.manager?.running || ""; wrapMode: Text.WrapAnywhere }
        Row {
            spacing: 8
            Button {
                text: "Stop"
                objectName: "qs-stop"
                onClicked: { page.pending = ""; page.manager.stop(false); }
            }
            Button {
                text: "Restart"
                onClicked: { page.restart = true; page.pending = page.manager.running; }
            }
        }
        Loader { width: parent.width; active: page.restart && !!page.pending; sourceComponent: confirmation }
    }
    Component {
        id: confirmation
        Column {
            spacing: 8
            Description {
                text: "This profile can run programs and access your files as you. Run it only if you trust its code and dependencies."
                color: Theme.text
            }
            Row {
                spacing: 8
                Button {
                    text: page.restart ? "Trust and restart" : "Trust and run"
                    objectName: "qs-confirm"
                    primary: true
                    onClicked: {
                        const path = page.pending
                        page.pending = ""
                        if (page.restart) {
                            if (page.manager.running === path) page.manager.stop(true)
                        } else page.manager.launch(path)
                    }
                }
                Button { text: "Cancel"; onClicked: page.pending = "" }
            }
        }
    }
    Description {
        visible: !page.manager?.profiles.length
        text: "No profiles found. Create a clock or add a folder with shell.qml in " + (page.manager?.directory || "~/.config/quickshell") + "."
        wrapMode: Text.WrapAnywhere
    }
    Repeater {
        model: page.manager?.profiles || []
        delegate: Card {
            id: entry
            required property var modelData
            QuickLabel {
                text: entry.modelData.name
                width: parent.width
                font.weight: Font.DemiBold
            }
            Description { text: entry.modelData.target; wrapMode: Text.WrapAnywhere }
            Flow {
                width: parent.width
                spacing: 7
                Button {
                    text: "Start"
                    enabled: !!page.manager?.available && !page.manager.running && !page.manager.busy
                    primary: true
                    onClicked: { page.restart = false; page.pending = entry.modelData.path; }
                }
                Button {
                    visible: !!entry.modelData.editableClock
                    text: "Apply design above"
                    onClicked: page.saveDesign(entry.modelData.path)
                }
                Button { text: "Edit code"; onClicked: page.manager.edit(entry.modelData.path) }
                Button { text: "Open folder"; onClicked: page.manager.folder(entry.modelData.path) }
            }
            Loader {
                width: parent.width
                active: !page.restart && page.pending === entry.modelData.path
                sourceComponent: confirmation
            }
        }
    }
}
