pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: page
    required property var controller
    required property var prefs
    readonly property bool narrow: width < 730
    readonly property bool compact: height < 530 || width < 940
    readonly property int pad: narrow ? 8 : compact ? 13 : 24
    readonly property color ink: "#15243d"
    readonly property color muted: "#63738e"
    readonly property color line: "#dee6f1"
    readonly property color accent: prefs.accent
    readonly property color wash: Qt.rgba(accent.r, accent.g, accent.b, 0.1)
    readonly property var entries: controller.items
    property string selectedKey: ""
    // Resolve from the latest snapshot by identity, never by list index.
    readonly property int selectedIndex: selectedKey ? entries.findIndex(entry => entry.key === selectedKey) : -1
    readonly property var selected: selectedIndex < 0 ? null : entries[selectedIndex]
    onEntriesChanged: {
        if (selectedKey && !entries.some(entry => entry.key === selectedKey))
            selectedKey = "";
    }
    readonly property bool movable: !!selected && !selected.blocked && !controller.busy
    function appName(entry) {
        return entry.app || "Unnamed window";
    }
    function run(action) {
        if (selected && !controller.busy && (action === "focus" || movable))
            controller.run(selectedKey, action, prefs.gap);
    }

    component LabelText: Text {
        font.family: "Inter"
        font.pixelSize: 14
        font.weight: Font.Medium
        textFormat: Text.PlainText
        color: page.ink
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
        Layout.minimumWidth: 0
    }
    component Action: Button {
        id: action
        required property string hotkey
        property bool prominent: false
        implicitWidth: contentItem.implicitWidth + (page.narrow ? 20 : 32)
        implicitHeight: page.narrow ? 32 : page.compact ? 34 : 40
        hoverEnabled: true
        ToolTip.visible: hovered && enabled
        ToolTip.delay: 450
        ToolTip.text: text + "   " + trigger.nativeText
        Shortcut {
            id: trigger
            sequence: action.hotkey
            autoRepeat: false
            enabled: page.visible && action.visible && action.enabled
            onActivated: action.clicked()
        }
        background: Rectangle {
            radius: 9
            color: action.prominent && action.enabled ? (action.down ? "#14499d" : action.hovered ? "#1955c1" : "#2465dc") : action.down ? page.wash : action.hovered ? "#f5f8fe" : "white"
            border.color: action.visualFocus ? page.accent : action.prominent && action.enabled ? "transparent" : page.line
            border.width: action.visualFocus ? 2 : 1
        }
        contentItem: LabelText {
            text: action.text
            horizontalAlignment: Text.AlignHCenter
            font.pixelSize: 13
            font.weight: Font.DemiBold
            color: !action.enabled ? "#93a0b5" : action.prominent ? "white" : page.ink
        }
    }
    component Card: Rectangle {
        color: "white"
        radius: 16
        border.color: page.line
        Layout.fillHeight: true
        Layout.minimumHeight: 0
    }

    Flickable {
        anchors.fill: parent
        contentWidth: width
        contentHeight: Math.max(height, page.narrow ? 404 : 376)
        clip: true
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {
            policy: ScrollBar.AsNeeded
        }
        Panel {
            anchors.centerIn: parent
            width: Math.min(1300, parent.width - page.pad * 2)
            height: Math.min(798, parent.height - page.pad * 2)
        }
    }

    component Panel: ColumnLayout {
        spacing: page.narrow ? 6 : page.compact ? 10 : 18
        RowLayout {
            spacing: page.narrow ? 6 : 10
            ColumnLayout {
                spacing: page.narrow ? 1 : 3
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                LabelText {
                    text: page.narrow ? "Windows  ·  " + page.entries.length : "Hyprland windows"
                    Layout.fillWidth: true
                    font.pixelSize: page.narrow ? 16 : page.compact ? 18 : 22
                    font.weight: Font.DemiBold
                }
                LabelText {
                    text: page.narrow ? "Controls real windows" : "Actions affect real windows. Select a window, then choose an action."
                    font.pixelSize: page.narrow ? 12 : 13
                    color: page.muted
                    Layout.fillWidth: true
                }
            }
            Action {
                objectName: "win-refresh"
                text: "Refresh"
                hotkey: "F5"
                enabled: !page.controller.busy
                onClicked: page.controller.refresh()
            }
            Action {
                objectName: "win-undo"
                text: "Undo"
                hotkey: "Ctrl+Z"
                enabled: page.controller.undoAvailable && !page.controller.busy
                onClicked: page.controller.undo()
            }
        }

        GridLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            columns: page.narrow ? 1 : 2
            columnSpacing: page.pad
            rowSpacing: 6
            Card {
                Layout.fillWidth: true
                Layout.preferredWidth: 38
                Layout.minimumWidth: 0
                Layout.preferredHeight: page.narrow ? 108 : -1
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: page.narrow ? 5 : 10
                    spacing: 6
                    LabelText {
                        visible: !page.narrow
                        text: "Open windows   ·   " + page.entries.length
                        font.weight: Font.DemiBold
                        Layout.leftMargin: 10
                        Layout.preferredHeight: page.compact ? 26 : 36
                    }
                    ListView {
                        id: windows
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumHeight: 0
                        clip: true
                        model: page.entries
                        spacing: page.narrow ? 2 : 4
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar {}
                        // A snapshot replacement can reset the viewport even if the selected window still exists.
                        function revealSelection() {
                            if (page.selectedIndex >= 0 && page.selectedIndex < count)
                                positionViewAtIndex(page.selectedIndex, ListView.Contain);
                        }
                        onModelChanged: Qt.callLater(revealSelection)
                        onHeightChanged: Qt.callLater(revealSelection)
                        LabelText {
                            visible: windows.count === 0
                            anchors.centerIn: parent
                            width: parent.width - 16
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            text: page.controller.busy ? "Reading windows…" : "No windows found.\nCheck your Hyprland session and refresh."
                            color: page.muted
                        }
                        delegate: AbstractButton {
                            id: entry
                            required property var modelData
                            required property int index
                            objectName: "window-" + modelData.key
                            readonly property bool chosen: modelData.key === page.selectedKey
                            width: windows.width - 8
                            height: page.narrow ? 46 : page.compact ? 58 : 68
                            hoverEnabled: true
                            enabled: !page.controller.busy
                            Accessible.name: page.appName(modelData) + ", workspace " + modelData.workspace
                            onClicked: page.selectedKey = modelData.key
                            onActiveFocusChanged: if (activeFocus)
                                windows.positionViewAtIndex(index, ListView.Contain)
                            background: Rectangle {
                                radius: 10
                                color: entry.chosen ? page.wash : entry.hovered ? "#f4f7fc" : "transparent"
                                border.color: entry.chosen || entry.visualFocus ? page.accent : "transparent"
                            }
                            contentItem: RowLayout {
                                spacing: 10
                                Rectangle {
                                    Layout.leftMargin: 10
                                    implicitWidth: 34
                                    implicitHeight: 34
                                    radius: 9
                                    color: entry.chosen ? "white" : "#eff4fc"
                                    LabelText {
                                        anchors.centerIn: parent
                                        text: page.appName(entry.modelData).split(".").pop().slice(0, 2).toUpperCase()
                                        font.pixelSize: 12
                                        font.weight: Font.Bold
                                        color: "#375582"
                                    }
                                }
                                ColumnLayout {
                                    spacing: page.narrow ? 1 : 4
                                    Layout.fillWidth: true
                                    Layout.rightMargin: 8
                                    LabelText {
                                        text: page.appName(entry.modelData)
                                        Layout.fillWidth: true
                                        font.weight: Font.DemiBold
                                    }
                                    LabelText {
                                        text: "WS " + entry.modelData.workspace + "    ·    " + entry.modelData.w + " × " + entry.modelData.h + "    ·    " + (entry.modelData.fullscreen ? "Full screen" : entry.modelData.floating ? "Floating" : "Tiled")
                                        Layout.fillWidth: true
                                        font.pixelSize: 12
                                        color: page.muted
                                    }
                                }
                            }
                        }
                    }
                }
            }

            Card {
                Layout.fillWidth: true
                Layout.preferredWidth: 62
                Layout.minimumWidth: 0
                Layout.minimumHeight: page.narrow ? 184 : 0
                Layout.maximumHeight: page.narrow ? 236 : Infinity
                Layout.preferredHeight: page.narrow ? 184 : -1
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: page.pad
                    spacing: page.narrow ? 6 : page.compact ? 10 : 18
                    RowLayout {
                        ColumnLayout {
                            spacing: page.narrow ? 1 : 4
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            LabelText {
                                Layout.fillWidth: true
                                text: page.selected ? page.appName(page.selected) : "Select a window"
                                font.pixelSize: page.narrow ? 15 : page.compact ? 17 : 20
                                font.weight: Font.DemiBold
                            }
                            LabelText {
                                Layout.fillWidth: true
                                text: page.selected ? "Monitor " + page.selected.monitor + "    ·    Workspace " + page.selected.workspace + "    ·    (" + page.selected.x + ", " + page.selected.y + ")" : "Your selection will appear here."
                                color: page.muted
                                font.pixelSize: page.narrow ? 12 : 13
                            }
                        }
                        Action {
                            objectName: "win-focus"
                            text: "Focus"
                            hotkey: "Ctrl+Return"
                            prominent: true
                            enabled: !!page.selected && !page.controller.busy
                            onClicked: page.run("focus")
                        }
                    }
                    Rectangle {
                        visible: !page.narrow
                        Layout.fillWidth: true
                        height: 1
                        color: page.line
                    }
                    LabelText {
                        text: "Snap to work area    ·    " + page.prefs.gap + " px gap"
                        font.pixelSize: page.narrow ? 12 : 14
                        font.weight: Font.DemiBold
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumHeight: 68
                        spacing: page.compact ? 6 : 12
                        Repeater {
                            model: ["left", "right", "center", "fill"]
                            Action {
                                id: snap
                                required property string modelData
                                objectName: "win-" + modelData
                                hotkey: "Ctrl+" + ({
                                        left: "Left",
                                        right: "Right",
                                        center: "Down",
                                        fill: "Up"
                                    })[modelData]
                                text: modelData[0].toUpperCase() + modelData.slice(1)
                                Layout.fillHeight: true
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                enabled: page.movable
                                padding: 0
                                onClicked: page.run(modelData)
                                background: Rectangle {
                                    radius: 10
                                    color: snap.down ? page.wash : snap.hovered ? "#f3f7ff" : "#fafbfd"
                                    border.color: snap.hovered || snap.visualFocus ? page.accent : page.line
                                }
                                contentItem: Item {
                                    opacity: snap.enabled ? 1 : 0.55
                                    Column {
                                        anchors.centerIn: parent
                                        spacing: page.compact ? 6 : 15
                                        Rectangle {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            width: Math.max(20, Math.min(snap.width * 0.7, (snap.height - 37) * 1.55, 112))
                                            height: width * .64
                                            radius: 5
                                            color: "white"
                                            border.width: 2
                                            border.color: "#9daec6"
                                            Rectangle {
                                                readonly property bool centered: snap.modelData === "center"
                                                width: parent.width * (centered ? 0.72 : snap.modelData === "fill" ? 1 : 0.5) - 8
                                                height: parent.height * (centered ? 0.76 : 1) - 8
                                                anchors.verticalCenter: parent.verticalCenter
                                                x: snap.modelData === "left" ? 5 : snap.modelData === "right" ? parent.width - width - 5 : (parent.width - width) / 2
                                                radius: 2
                                                color: page.accent
                                            }
                                        }
                                        LabelText {
                                            text: snap.text
                                            font.pixelSize: 13
                                            font.weight: Font.DemiBold
                                            anchors.horizontalCenter: parent.horizontalCenter
                                        }
                                    }
                                }
                            }
                        }
                    }
                    RowLayout {
                        spacing: 10
                        Action {
                            objectName: "win-float"
                            text: "Float"
                            hotkey: "Ctrl+F"
                            enabled: page.movable && !page.selected.floating
                            Layout.fillWidth: true
                            onClicked: page.run("float")
                        }
                        Action {
                            objectName: "win-tile"
                            text: "Return to tiling"
                            hotkey: "Ctrl+T"
                            enabled: page.movable && page.selected.floating
                            Layout.fillWidth: true
                            onClicked: page.run("tile")
                        }
                    }
                }
            }
        }

        LabelText {
            Layout.fillWidth: true
            Layout.minimumHeight: 20
            Layout.preferredHeight: page.narrow ? 34 : -1
            maximumLineCount: 2
            wrapMode: Text.Wrap
            font.pixelSize: page.narrow ? 12 : 13
            color: page.controller.error ? "#a23c18" : page.muted
            text: page.controller.error || (page.controller.busy ? "Working…" : page.selected && page.selected.blocked ? "This window only supports Focus in its current state." : page.controller.notice || "Snapping moves the selected window into floating mode. Undo restores the last placement.")
        }
    }
}
