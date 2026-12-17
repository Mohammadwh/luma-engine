pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: root
    visible: true
    width: 1220
    height: 760
    minimumWidth: 360
    minimumHeight: 420
    title: "Luma Studio"
    color: "#f3f6fb"
    font.family: "Inter"
    font.pixelSize: 14
    readonly property var prefs: configStore.values
    readonly property var session: runtimeSource.data
    property int page: 0
    onPageChanged: if (page === 1)
        windowController.refresh()
    Connections {
        target: runtimeSource
        enabled: root.page === 1
        function onWindowsChanged() {
            if (!windowController.busy)
                windowController.refresh();
        }
    }
    readonly property color ink: "#15243d"
    readonly property color muted: "#63738e"
    readonly property color accent: prefs.accent
    readonly property color wash: Qt.rgba(accent.r, accent.g, accent.b, .1)
    readonly property bool narrow: width < 760
    readonly property bool small: width < 1030
    readonly property bool bad: configStore.error.length > 0
    function setMode(mode) {
        configStore.apply({
            "layout": mode
        });
    }
    function update(key, val) {
        let patch = {};
        patch[key] = val;
        configStore.apply(patch);
    }
    Shortcut {
        sequence: "Ctrl+1"
        onActivated: root.page = 0
    }
    Shortcut {
        sequence: "Ctrl+2"
        onActivated: root.page = 1
    }
    Shortcut {
        sequence: "Ctrl+3"
        onActivated: root.page = 2
    }
    Shortcut {
        sequence: "F1"
        enabled: root.page === 0
        onActivated: root.setMode("classic")
    }
    Shortcut {
        sequence: "F2"
        enabled: root.page === 0
        onActivated: root.setMode("floating")
    }
    Shortcut {
        sequence: "F3"
        enabled: root.page === 0
        onActivated: root.setMode("tiling")
    }
    Shortcut {
        sequence: "Ctrl+R"
        onActivated: configStore.reload()
    }
    Shortcut {
        sequence: "Ctrl+O"
        onActivated: Qt.openUrlExternally("file://" + configStore.path)
    }
    component Txt: Text {
        textFormat: Text.PlainText
        color: root.ink
        font.family: root.font.family
        font.pixelSize: 14
        font.weight: Font.Medium
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    component Line: Rectangle {
        height: 1
        width: parent.width
        color: "#e3e9f2"
    }
    component Action: Button {
        id: act
        implicitWidth: Math.ceil(contentItem.implicitWidth) + 28
        implicitHeight: 36
        hoverEnabled: true
        background: Rectangle {
            color: act.down ? "#eaf0fb" : act.hovered ? "#f4f7fe" : "white"
            radius: 9
            border.color: act.visualFocus ? root.accent : "#d9e0eb"
        }
        contentItem: Txt {
            text: act.text
            font.pixelSize: 13
            font.weight: Font.DemiBold
            horizontalAlignment: Text.AlignHCenter
        }
    }
    component SwitchRow: AbstractButton {
        id: sw
        objectName: "switch-" + field
        required property string field
        width: parent.width
        implicitHeight: 28
        hoverEnabled: true
        readonly property bool active: root.prefs[sw.field]
        Accessible.role: Accessible.CheckBox
        Accessible.checked: active
        onClicked: root.update(field, !active)
        contentItem: Item {
            Txt {
                text: sw.text
                anchors.verticalCenter: parent.verticalCenter
                color: sw.hovered || sw.visualFocus ? root.accent : root.ink
            }
            Rectangle {
                width: 39
                height: 23
                radius: 12
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                color: sw.active ? root.accent : "#c1cbda"
                Rectangle {
                    x: sw.active ? 19 : 3
                    y: 3
                    width: 17
                    height: 17
                    radius: 9
                    color: "white"
                    Behavior on x {
                        NumberAnimation {
                            duration: 120
                        }
                    }
                }
            }
        }
    }
    component Adjust: Column {
        id: adj
        required property string label
        required property string field
        required property int limit
        property int step: 1
        property string suffix: "px"
        width: parent.width
        spacing: 3
        RowLayout {
            width: parent.width
            height: 22
            Txt {
                text: adj.label
                Layout.fillWidth: true
            }
            Txt {
                text: Math.round(bar.value) + " " + adj.suffix
                color: root.muted
                font.pixelSize: 13
            }
        }
        Slider {
            id: bar
            objectName: "slider-" + adj.field
            width: parent.width
            height: 18
            padding: 0
            from: 0
            to: adj.limit
            stepSize: adj.step
            snapMode: Slider.SnapAlways
            value: root.prefs[adj.field]
            Accessible.name: adj.label
            onMoved: if (!pressed)
                root.update(adj.field, Math.round(value))
            onPressedChanged: if (!pressed && value !== root.prefs[adj.field])
                root.update(adj.field, Math.round(value))
            background: Rectangle {
                width: bar.width
                height: 5
                y: 6
                radius: 3
                color: "#e6ebf3"
                Rectangle {
                    width: parent.width * bar.visualPosition
                    height: 5
                    radius: 3
                    color: root.accent
                }
            }
            handle: Rectangle {
                x: (bar.width - width) * bar.visualPosition
                y: 0
                width: 17
                height: 17
                radius: 9
                color: bar.pressed ? root.wash : "white"
                border.width: bar.visualFocus ? 4 : 2
                border.color: root.accent
            }
        }
    }
    header: Rectangle {
        height: root.narrow ? 56 : 70
        color: "white"
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: root.small ? 14 : 24
            anchors.rightMargin: anchors.leftMargin
            spacing: root.small ? 8 : 12
            Image {
                visible: root.width >= 408
                source: "qrc:/assets/luma.svg"
                sourceSize.width: 64
                Layout.preferredHeight: 32
                Layout.preferredWidth: 32
            }
            Txt {
                visible: !root.narrow
                text: "Luma Studio"
                font.pixelSize: root.small ? 19 : 22
                font.weight: Font.Bold
                font.letterSpacing: -.6
            }
            Txt {
                visible: root.width >= 900
                text: "0.2"
                color: root.muted
                font.pixelSize: 13
            }
            Rectangle {
                Layout.leftMargin: root.small ? 4 : 16
                Layout.fillWidth: root.narrow
                Layout.preferredWidth: root.small ? 273 : 312
                Layout.preferredHeight: 40
                radius: 11
                color: "#eff3f9"
                Row {
                    anchors.fill: parent
                    anchors.margins: 3
                    Repeater {
                        model: ["Studio", "Windows", "Plugins"]
                        AbstractButton {
                            id: tab
                            required property int index
                            required property string modelData
                            readonly property bool current: root.page === index
                            objectName: "nav-" + index
                            width: parent.width / 3
                            height: parent.height
                            hoverEnabled: true
                            text: modelData
                            Accessible.role: Accessible.PageTab
                            Accessible.selected: current
                            onClicked: root.page = index
                            background: Rectangle {
                                radius: 8
                                color: tab.current ? "white" : tab.hovered ? "#e5ecf7" : "transparent"
                                border.color: tab.visualFocus ? root.accent : tab.current ? "#dce4f0" : "transparent"
                            }
                            contentItem: Txt {
                                text: tab.text
                                color: tab.current ? root.ink : root.muted
                                font.pixelSize: 13
                                font.weight: tab.current ? Font.DemiBold : Font.Medium
                                horizontalAlignment: Text.AlignHCenter
                            }
                        }
                    }
                }
            }
            Item {
                visible: !root.narrow
                Layout.fillWidth: true
            }
            Row {
                visible: !root.small
                spacing: 7
                Rectangle {
                    width: 8
                    height: 8
                    radius: 5
                    color: root.bad ? "#e6a234" : "#1eae79"
                    anchors.verticalCenter: parent.verticalCenter
                }
                Txt {
                    text: root.bad ? "Check config" : "Auto-save on"
                    font.pixelSize: 13
                    color: root.muted
                }
            }
            Action {
                visible: !root.narrow
                text: "Open config"
                onClicked: Qt.openUrlExternally("file://" + configStore.path)
            }
            Action {
                visible: !root.narrow
                objectName: "resetBtn"
                text: "Reset"
                onClicked: confirm.open()
            }
            Action {
                objectName: "compactMenu"
                visible: root.narrow
                Layout.preferredWidth: 36
                Accessible.name: "More options"
                text: "•••"
                onClicked: compactMenu.popup()
                Menu {
                    id: compactMenu
                    MenuItem {
                        text: "Open config"
                        onTriggered: Qt.openUrlExternally("file://" + configStore.path)
                    }
                    MenuItem {
                        text: "Recenter preview"
                        enabled: root.page === 0 && root.prefs.layout !== "tiling"
                        onTriggered: preview.arrange()
                    }
                    MenuItem {
                        text: "Reset settings…"
                        onTriggered: confirm.open()
                    }
                }
            }
        }
        Line {
            anchors.bottom: parent.bottom
        }
    }
    Dialog {
        id: confirm
        objectName: "confirmReset"
        width: Math.min(root.width - 24, 420)
        implicitWidth: 420
        implicitHeight: 175
        anchors.centerIn: parent
        modal: true
        title: "Restore defaults?"
        standardButtons: Dialog.Cancel | Dialog.Reset
        onReset: {
            configStore.reset();
            close();
        }
        contentItem: Txt {
            text: "This replaces the current Luma settings file.\nOther desktop settings stay unchanged."
            wrapMode: Text.Wrap
            lineHeight: 1.35
        }
    }
    Rectangle {
        id: warningBar
        visible: root.bad
        height: visible ? 52 : 0
        width: parent.width
        color: "#fff0dd"
        z: 2
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 22
            anchors.rightMargin: 22
            Txt {
                Layout.fillWidth: true
                color: "#924c17"
                text: configStore.error
                maximumLineCount: 2
                wrapMode: Text.Wrap
            }
            Action {
                text: "Reload"
                onClicked: configStore.reload()
            }
        }
    }
    WindowsPage {
        anchors.fill: parent
        anchors.topMargin: warningBar.height
        visible: root.page === 1
        controller: windowController
        prefs: root.prefs
    }
    PluginsPage {
        anchors.fill: parent
        anchors.topMargin: warningBar.height
        visible: root.page === 2
        host: pluginsStore
        session: root.session
        prefs: root.prefs
    }
    GridLayout {
        id: studio
        anchors.fill: parent
        anchors.topMargin: warningBar.height
        visible: root.page === 0
        columns: root.narrow ? 1 : 2
        columnSpacing: 0
        rowSpacing: 0
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: root.narrow ? 9 : root.small ? 14 : 24
            Layout.maximumHeight: root.narrow ? Math.max(92, Math.min(studio.height * 0.40, studio.width * 0.54)) : Infinity
            spacing: 14
            RowLayout {
                visible: !root.narrow
                Layout.fillWidth: true
                spacing: 9
                Txt {
                    text: "Desktop preview"
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                    Layout.fillWidth: true
                }
                Txt {
                    text: root.small ? "" : (root.prefs.layout === "tiling" ? "Windows arranged automatically" : "Drag a title bar to move")
                    font.pixelSize: 13
                    color: root.muted
                }
                Action {
                    text: "Recenter"
                    visible: root.prefs.layout !== "tiling"
                    onClicked: preview.arrange()
                }
            }
            Item {
                id: canvas
                Layout.fillWidth: true
                Layout.fillHeight: true
                Rectangle {
                    anchors.centerIn: parent
                    width: preview.width * preview.scale + 12
                    height: preview.height * preview.scale + 12
                    radius: 8
                    color: "white"
                    border.color: "#d7e0ef"
                }
                Preview {
                    id: preview
                    anchors.centerIn: parent
                    scale: Math.min((canvas.width - 14) / width, (canvas.height - 14) / height)
                    prefs: root.prefs
                    session: root.session
                    plugins: pluginsStore.items.length ? pluginsStore.renderEnabled(root.session, root.prefs) : []
                }
            }
            RowLayout {
                visible: !root.narrow
                Layout.fillWidth: true
                spacing: 9
                Rectangle {
                    width: 8
                    height: 8
                    radius: 4
                    color: root.session.connected ? "#19a774" : "#879bb3"
                }
                Txt {
                    text: root.session.connected ? "Hyprland connected" : "Preview mode"
                    font.pixelSize: 13
                    color: root.muted
                    Layout.fillWidth: true
                }
                Txt {
                    text: root.session.connected ? "Workspace " + (root.session.workspace || "–") + "   /   " + root.session.windows + (root.session.windows === 1 ? " window   /   " : " windows   /   ") + root.session.monitors + " display" + (root.session.monitors === 1 ? "" : "s") : root.session.status
                    color: root.muted
                    font.pixelSize: 13
                    visible: root.width > 860
                }
            }
        }
        Rectangle {
            Layout.fillWidth: root.narrow
            Layout.preferredWidth: root.narrow ? -1 : root.small ? 285 : 330
            Layout.fillHeight: true
            color: "white"
            Rectangle {
                width: root.narrow ? parent.width : 1
                height: root.narrow ? 1 : parent.height
                color: "#e2e8f2"
            }
            Flickable {
                id: scroll
                anchors.fill: parent
                contentHeight: tools.height + 44
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {
                    policy: ScrollBar.AsNeeded
                }
                Column {
                    id: tools
                    x: 22
                    y: root.narrow ? 12 : 22
                    width: parent.width - 44
                    spacing: root.narrow ? 10 : 15
                    Txt {
                        text: "Window layout"
                        font.weight: Font.DemiBold
                        font.pixelSize: 17
                    }
                    Row {
                        spacing: 7
                        width: parent.width
                        Repeater {
                            model: ["Classic", "Floating", "Tiling"]
                            AbstractButton {
                                id: mode
                                objectName: "layout-" + modelData
                                required property string modelData
                                required property int index
                                width: (tools.width - 14) / 3
                                height: 82
                                hoverEnabled: true
                                readonly property bool active: root.prefs.layout === modelData.toLowerCase()
                                text: modelData
                                Accessible.name: text
                                onClicked: root.setMode(modelData.toLowerCase())
                                background: Rectangle {
                                    color: mode.active ? root.wash : (mode.hovered ? "#f5f8fc" : "white")
                                    radius: 11
                                    border.width: mode.active ? 2 : 1
                                    border.color: mode.active || mode.visualFocus ? root.accent : "#dce3ef"
                                }
                                contentItem: Item {
                                    Rectangle {
                                        width: 50
                                        height: 32
                                        radius: 5
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        y: 12
                                        color: mode.active ? root.accent : "#8294ad"
                                        Rectangle {
                                            x: 4
                                            y: 4
                                            width: mode.index === 2 ? 22 : 27
                                            height: mode.index === 2 ? 24 : 16
                                            radius: 2
                                            color: "white"
                                        }
                                        Rectangle {
                                            x: mode.index === 2 ? 29 : 21
                                            y: mode.index === 2 ? 4 : 9
                                            width: mode.index === 2 ? 17 : 24
                                            height: mode.index === 2 ? 10 : 14
                                            radius: 2
                                            color: "#e1eaff"
                                            border.color: parent.color
                                        }
                                        Rectangle {
                                            x: mode.index === 2 ? 29 : mode.index === 0 ? 3 : 15
                                            y: mode.index === 2 ? 16 : 26
                                            width: mode.index === 2 ? 17 : mode.index === 0 ? 44 : 20
                                            height: mode.index === 2 ? 12 : 3
                                            radius: 2
                                            color: "white"
                                        }
                                    }
                                    Txt {
                                        text: mode.text
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        y: 52
                                        font.pixelSize: 13
                                        font.weight: Font.DemiBold
                                        color: mode.active ? root.accent : root.ink
                                    }
                                }
                                ToolTip.visible: hovered
                                ToolTip.text: "F" + (index + 1)
                                ToolTip.delay: 500
                            }
                        }
                    }
                    Line {}
                    Adjust {
                        label: "Window gap"
                        field: "gap"
                        limit: 32
                    }
                    Adjust {
                        label: "Corner radius"
                        field: "radius"
                        limit: 28
                    }
                    Txt {
                        text: "Accent color"
                    }
                    Row {
                        spacing: (parent.width - 7 * 27) / 6
                        Repeater {
                            model: ["#276EF1", "#7656DF", "#C249AA", "#E34B64", "#E17A23", "#118D76", "#283952"]
                            AbstractButton {
                                id: swatch
                                objectName: "accent-" + index
                                required property int index
                                required property string modelData
                                width: 27
                                height: 27
                                Accessible.name: "Accent " + modelData
                                onClicked: root.update("accent", modelData)
                                background: Rectangle {
                                    radius: 14
                                    border.color: swatch.modelData
                                    border.width: root.prefs.accent.toLowerCase() === swatch.modelData.toLowerCase() || swatch.visualFocus ? 2 : 0
                                    Rectangle {
                                        anchors.fill: parent
                                        anchors.margins: 4
                                        radius: 13
                                        color: swatch.modelData
                                    }
                                }
                            }
                        }
                    }
                    Line {}
                    SwitchRow {
                        text: "Show panel"
                        field: "panel"
                    }
                    SwitchRow {
                        text: "Show dock"
                        field: "dock"
                    }
                    SwitchRow {
                        text: "Window animations"
                        field: "animations"
                    }
                    Adjust {
                        label: "Duration"
                        field: "duration"
                        limit: 600
                        step: 10
                        suffix: "ms"
                        enabled: root.prefs.animations
                        opacity: enabled ? 1 : .45
                    }
                    Line {}
                    Txt {
                        text: "Panel widget"
                        font.weight: Font.DemiBold
                    }
                    Row {
                        width: parent.width
                        spacing: 4
                        Repeater {
                            model: ["Workspaces", "Clock", "System"]
                            AbstractButton {
                                id: choice
                                required property string modelData
                                required property int index
                                width: (tools.width - 8) * (index === 0 ? .44 : .28)
                                height: 34
                                text: modelData
                                property bool active: root.prefs.widget === modelData.toLowerCase()
                                onClicked: root.update("widget", modelData.toLowerCase())
                                background: Rectangle {
                                    radius: 8
                                    color: choice.active ? root.wash : "#f1f4f9"
                                    border.color: choice.visualFocus ? root.accent : "transparent"
                                }
                                contentItem: Txt {
                                    text: choice.text
                                    horizontalAlignment: Text.AlignHCenter
                                    font.pixelSize: 12
                                    color: choice.active ? root.accent : root.muted
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
