pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: page
    required property var host
    required property var session
    required property var prefs
    readonly property bool compact: width < 1030
    readonly property bool narrow: width < 720
    readonly property int inset: narrow ? 12 : compact ? 16 : 24
    readonly property int gutter: narrow ? 10 : compact ? 12 : 18
    readonly property color ink: "#15243d"
    readonly property color muted: "#596c87"
    readonly property color accent: prefs.accent
    readonly property color wash: Qt.rgba(accent.r, accent.g, accent.b, 0.1)
    readonly property var installed: host.items
    readonly property var active: {
        const labels = [];
        for (const plugin of installed) {
            if (plugin.enabled)
                labels.push(host.render(plugin.id, session, prefs));
        }
        return labels;
    }
    property string folderError: ""

    function openFolder() {
        // A literal # or ? in a Linux directory name is part of the path.
        const url = "file://" + host.directory.split("/").map(part => encodeURIComponent(part)).join("/");
        folderError = Qt.openUrlExternally(url) ? "" : "Could not open " + host.directory + ". Check that a file manager is installed.";
    }

    component LabelText: Text {
        textFormat: Text.PlainText
        font.family: "Inter"
        font.pixelSize: 14
        font.weight: Font.Medium
        color: page.ink
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    component Description: LabelText {
        Layout.fillWidth: true
        color: page.muted
        font.pixelSize: 13
        font.weight: Font.Normal
        wrapMode: Text.Wrap
        elide: Text.ElideNone
        lineHeight: 1.24
    }
    component Action: Button {
        id: action
        implicitWidth: Math.ceil(contentItem.implicitWidth) + 26
        implicitHeight: 36
        hoverEnabled: true
        background: Rectangle {
            radius: 9
            border.color: action.visualFocus ? page.accent : "#d9e0eb"
            color: action.down ? "#eaf0fb" : action.hovered ? "#f4f7fe" : "white"
        }
        contentItem: LabelText {
            text: action.text
            font.pixelSize: 13
            font.weight: Font.DemiBold
            horizontalAlignment: Text.AlignHCenter
        }
    }
    component Sheet: Rectangle {
        color: "white"
        radius: 15
        border.color: "#dee5ef"
    }
    component PlugSwitch: AbstractButton {
        id: toggle
        required property var plugin
        objectName: "plugin-" + plugin.id
        implicitWidth: 48
        implicitHeight: 36
        hoverEnabled: true
        Accessible.name: plugin.name
        Accessible.role: Accessible.CheckBox
        Accessible.checked: plugin.enabled
        onClicked: page.host.setEnabled(plugin.id, !plugin.enabled)
        background: Rectangle {
            radius: 10
            color: "transparent"
            border.width: toggle.visualFocus ? 2 : 0
            border.color: page.accent
        }
        contentItem: Item {
            Rectangle {
                anchors.centerIn: parent
                width: 39
                height: 23
                radius: 12
                color: toggle.plugin.enabled ? page.accent : toggle.hovered ? "#a4b3c7" : "#c1cbda"
                Rectangle {
                    x: toggle.plugin.enabled ? 19 : 3
                    y: 3
                    width: 17
                    height: 17
                    radius: 9
                    color: "white"
                    Behavior on x {
                        enabled: page.prefs.animations
                        NumberAnimation {
                            duration: 110
                        }
                    }
                }
            }
        }
    }

    Flickable {
        id: scroller
        anchors.fill: parent
        clip: true
        contentWidth: width
        contentHeight: content.implicitHeight + page.inset * 2
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {
            policy: ScrollBar.AsNeeded
        }

        ColumnLayout {
            id: content
            width: Math.min(1320, scroller.width - page.inset * 2)
            x: Math.floor((scroller.width - width) / 2)
            y: page.inset
            spacing: page.gutter

            GridLayout {
                columns: page.narrow ? 2 : 4
                columnSpacing: 10
                rowSpacing: 8
                Layout.fillWidth: true
                LabelText {
                    Layout.fillWidth: page.narrow
                    text: "Panel plugins"
                    font.pixelSize: page.narrow ? 18 : 20
                    font.weight: Font.DemiBold
                }
                LabelText {
                    Layout.fillWidth: true
                    horizontalAlignment: page.narrow ? Text.AlignRight : Text.AlignLeft
                    text: page.active.length + " of " + page.installed.length + " enabled"
                    color: page.muted
                    font.pixelSize: 13
                }
                Action {
                    objectName: "pluginsReload"
                    Layout.fillWidth: page.narrow
                    text: "Reload"
                    onClicked: {
                        page.folderError = "";
                        page.host.reload();
                    }
                }
                Action {
                    objectName: "pluginsFolder"
                    Layout.fillWidth: page.narrow
                    text: "Open folder"
                    onClicked: page.openFolder()
                }
            }
            Rectangle {
                visible: page.host.error.length > 0 || page.folderError.length > 0
                Layout.fillWidth: true
                implicitHeight: errorLabel.implicitHeight + 24
                color: "#fff3df"
                border.color: "#f0d5a3"
                radius: 10
                LabelText {
                    id: errorLabel
                    x: 14
                    y: 12
                    width: parent.width - 28
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                    color: "#83420e"
                    text: page.folderError || (page.host.error + "\nCheck the plugin files and permissions, then click Reload.")
                }
            }
            GridLayout {
                Layout.fillWidth: true
                columns: page.narrow ? 1 : 2
                columnSpacing: page.gutter
                rowSpacing: page.gutter
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.alignment: Qt.AlignTop
                    spacing: page.gutter
                    Repeater {
                        model: page.installed
                        delegate: Sheet {
                            id: card
                            required property var modelData
                            Layout.fillWidth: true
                            implicitHeight: details.implicitHeight + page.inset * 2
                            border.color: modelData.enabled ? Qt.rgba(page.accent.r, page.accent.g, page.accent.b, 0.42) : "#dee5ef"

                            ColumnLayout {
                                id: details
                                anchors.fill: parent
                                anchors.margins: page.inset
                                spacing: page.narrow ? 8 : 12
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 11
                                    Rectangle {
                                        implicitWidth: 40
                                        implicitHeight: 40
                                        color: page.wash
                                        radius: 11
                                        // Miniature glyphs for the two included widgets and local additions.
                                        Row {
                                            anchors.centerIn: parent
                                            visible: card.modelData.id === "desk-stats"
                                            spacing: 3
                                            Repeater {
                                                model: [10, 20, 14]
                                                Rectangle {
                                                    required property int modelData
                                                    width: 4
                                                    height: modelData
                                                    y: 20 - height
                                                    radius: 2
                                                    color: page.accent
                                                }
                                            }
                                        }
                                        Grid {
                                            anchors.centerIn: parent
                                            visible: card.modelData.id === "layout-label"
                                            columns: 2
                                            spacing: 3
                                            Repeater {
                                                model: 4
                                                Rectangle {
                                                    width: 9
                                                    height: 9
                                                    radius: 2
                                                    color: page.accent
                                                }
                                            }
                                        }
                                        LabelText {
                                            anchors.centerIn: parent
                                            visible: !card.modelData.bundled
                                            font.pixelSize: 17
                                            font.weight: Font.Bold
                                            color: page.accent
                                            text: "{ }"
                                        }
                                    }
                                    ColumnLayout {
                                        spacing: 2
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        LabelText {
                                            Layout.fillWidth: true
                                            font.pixelSize: 16
                                            font.weight: Font.DemiBold
                                            text: card.modelData.name
                                        }
                                        LabelText {
                                            Layout.fillWidth: true
                                            color: page.muted
                                            font.pixelSize: 12
                                            text: (card.modelData.bundled ? "Built-in" : "Local") + "   ·   " + card.modelData.id
                                        }
                                    }
                                    PlugSwitch {
                                        plugin: card.modelData
                                    }
                                }
                                Description {
                                    text: card.modelData.description
                                }
                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: page.narrow ? Math.max(34, sample.implicitHeight + 12) : Math.max(42, sample.implicitHeight + 18)
                                    color: "#f3f6fb"
                                    radius: 9
                                    LabelText {
                                        id: previewTag
                                        text: "Preview"
                                        x: 12
                                        anchors.verticalCenter: parent.verticalCenter
                                        color: page.muted
                                        font.pixelSize: 12
                                    }
                                    LabelText {
                                        id: sample
                                        x: previewTag.x + previewTag.width + 16
                                        width: parent.width - x - 12
                                        anchors.verticalCenter: parent.verticalCenter
                                        wrapMode: Text.Wrap
                                        elide: Text.ElideNone
                                        text: page.host.render(card.modelData.id, page.session, page.prefs)
                                        font.pixelSize: 13
                                        horizontalAlignment: Text.AlignRight
                                    }
                                }
                            }
                        }
                    }
                    Description {
                        visible: page.installed.length === 0
                        text: "No plugins found. Add a widget in the plugins folder and reload."
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: page.narrow
                    Layout.preferredWidth: page.narrow ? content.width : Math.min(426, Math.floor(content.width * 0.39))
                    Layout.minimumWidth: page.narrow ? 0 : 274
                    Layout.maximumWidth: page.narrow ? content.width : Math.min(426, Math.floor(content.width * 0.39))
                    Layout.alignment: Qt.AlignTop
                    spacing: page.gutter
                    Sheet {
                        Layout.fillWidth: true
                        implicitHeight: panelBody.implicitHeight + page.inset * 2
                        ColumnLayout {
                            id: panelBody
                            anchors.fill: parent
                            anchors.margins: page.inset
                            spacing: 12
                            LabelText {
                                text: "Panel preview"
                                font.pixelSize: 16
                                font.weight: Font.DemiBold
                            }
                            Item {
                                Layout.fillWidth: true
                                implicitHeight: page.compact ? 94 : 128
                                clip: true
                                Image {
                                    anchors.fill: parent
                                    source: "qrc:/assets/coast.svg"
                                    fillMode: Image.PreserveAspectCrop
                                }
                                Rectangle {
                                    x: 10
                                    y: 10
                                    width: parent.width - 20
                                    height: 34
                                    color: "#f4ffffff"
                                    radius: Math.min(16, page.prefs.radius)
                                    Image {
                                        source: "qrc:/assets/luma.svg"
                                        anchors.verticalCenter: parent.verticalCenter
                                        x: 9
                                        width: 17
                                        height: 17
                                    }
                                    LabelText {
                                        anchors.verticalCenter: parent.verticalCenter
                                        x: 33
                                        width: parent.width - x - 10
                                        font.pixelSize: 12
                                        horizontalAlignment: Text.AlignRight
                                        text: page.active.length ? page.active.join("   ·   ") : "No widgets enabled"
                                    }
                                }
                            }
                            Description {
                                text: !page.prefs.panel ? "The panel is hidden in Studio. Turn on Show panel to see widgets there." : page.session.connected ? "Live values from " + page.session.backend + "." : "Using preview values until Hyprland connects."
                            }
                        }
                    }
                    Sheet {
                        Layout.fillWidth: true
                        implicitHeight: guide.implicitHeight + page.inset * 2
                        ColumnLayout {
                            id: guide
                            anchors.fill: parent
                            anchors.margins: page.inset
                            spacing: 10
                            LabelText {
                                text: "Add a widget"
                                font.pixelSize: 16
                                font.weight: Font.DemiBold
                            }
                            Description {
                                text: "Open the folder and save this sample as my-desk.json. Reload, then enable My desk."
                            }
                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: example.implicitHeight + 22
                                radius: 9
                                color: "#f3f6fb"
                                TextEdit {
                                    id: example
                                    x: 11
                                    y: 11
                                    width: parent.width - 22
                                    textFormat: TextEdit.PlainText
                                    readOnly: true
                                    selectByMouse: true
                                    font.family: "monospace"
                                    font.pixelSize: 12
                                    wrapMode: TextEdit.Wrap
                                    color: "#304966"
                                    text: JSON.stringify({
                                        version: 1,
                                        id: "my-desk",
                                        name: "My desk",
                                        description: "Workspace number",
                                        format: "Desk {workspace}"
                                    }, null, 2)
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                Action {
                                    text: copied.running ? "Copied" : "Copy JSON"
                                    onClicked: {
                                        example.selectAll();
                                        example.copy();
                                        example.deselect();
                                        copied.restart();
                                    }
                                    Timer {
                                        id: copied
                                        interval: 1400
                                    }
                                }
                                LabelText {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignRight
                                    color: page.muted
                                    font.pixelSize: 12
                                    text: "Widget API v1"
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
