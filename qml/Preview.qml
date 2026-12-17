import QtQuick

// A bounded workspace rendered from the same plan as luma --plan. All labels
// and sample folders are local; no filesystem or Wi-Fi data is enumerated.
Item {
    id: scene
    width: 1120
    height: 730
    clip: true
    required property var prefs
    required property var session
    property var plugins: []
    readonly property var rects: layoutEngine.plan(prefs, width, height)
    readonly property bool tiled: prefs.layout === "tiling"
    readonly property bool classic: prefs.layout === "classic"
    readonly property color ink: "#1d2c43"
    readonly property color accent: prefs.accent
    readonly property int ms: prefs.animations ? prefs.duration : 0
    property int front: 1
    property string clock: Qt.formatTime(new Date(), "hh:mm")
    signal arrange
    onRectsChanged: arrange()
    onArrange: front = 1
    Timer {
        interval: 1000
        repeat: true
        running: true
        onTriggered: scene.clock = Qt.formatTime(new Date(), "hh:mm")
    }
    Image {
        anchors.fill: parent
        source: "qrc:/assets/coast.svg"
        fillMode: Image.PreserveAspectCrop
    }
    component Caption: Text {
        textFormat: Text.PlainText
        color: scene.ink
        font.pixelSize: 16
        font.weight: Font.Medium
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
    component Surface: Rectangle {
        required property var box
        x: box.x
        y: box.y
        width: box.w
        height: box.h
        color: "#f5fbfcff"
        border.color: "#baffffff"
        radius: scene.prefs.radius
        Behavior on x {
            NumberAnimation {
                duration: scene.ms
                easing.type: Easing.OutCubic
            }
        }
        Behavior on y {
            NumberAnimation {
                duration: scene.ms
                easing.type: Easing.OutCubic
            }
        }
        Behavior on width {
            NumberAnimation {
                duration: scene.ms
                easing.type: Easing.OutCubic
            }
        }
        Behavior on height {
            NumberAnimation {
                duration: scene.ms
                easing.type: Easing.OutCubic
            }
        }
        Behavior on radius {
            NumberAnimation {
                duration: scene.ms
                easing.type: Easing.OutCubic
            }
        }
    }
    component MiniWindow: Item {
        id: win
        required property var box
        required property int rank
        required property string title
        default property alias contents: body.data
        property int dx: 0
        property int dy: 0
        property int startX: 0
        property int startY: 0
        x: dx
        y: dy
        z: scene.front === rank ? 8 : rank
        property list<QtObject> structure: [
            Connections {
                target: scene
                function onArrange() {
                    win.dx = 0;
                    win.dy = 0;
                }
            },
            Rectangle {
                parent: win
                z: -1
                x: paper.x + 1
                y: paper.y + 6
                width: paper.width
                height: paper.height
                color: "#1b092540"
                radius: paper.radius
                visible: !scene.tiled
            },
            Surface {
                id: paper
                objectName: "surface-" + win.title
                parent: win
                z: 1
                box: win.box
                clip: true
                color: "#fbffffff"
                border.color: scene.front === win.rank && scene.tiled ? scene.accent : "#c0d5e4f2"
                border.width: scene.front === win.rank && scene.tiled ? 3 : 1
                Item {
                    width: parent.width
                    height: 51
                    Row {
                        visible: !scene.classic
                        x: 18
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 7
                        Repeater {
                            model: ["#fe685d", "#ffbf3b", "#39c858"]
                            Rectangle {
                                required property string modelData
                                width: 13
                                height: 13
                                radius: 7
                                color: modelData
                            }
                        }
                    }
                    Caption {
                        anchors.centerIn: parent
                        text: win.title
                        font.pixelSize: 17
                        font.weight: Font.DemiBold
                    }
                    Caption {
                        visible: scene.classic
                        anchors.right: parent.right
                        anchors.rightMargin: 17
                        anchors.verticalCenter: parent.verticalCenter
                        text: "–     □     ×"
                        font.pixelSize: 17
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: scene.tiled ? Qt.ArrowCursor : pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                        property point origin
                        onPressed: mouse => {
                            scene.front = win.rank;
                            origin = mapToItem(scene, mouse.x, mouse.y);
                            win.startX = win.dx;
                            win.startY = win.dy;
                        }
                        onPositionChanged: mouse => {
                            if (!pressed || scene.tiled)
                                return;
                            let at = mapToItem(scene, mouse.x, mouse.y), b = scene.rects.usable;
                            win.dx = Math.max(b.x - paper.x, Math.min(b.x + b.w - paper.width - paper.x, win.startX + at.x - origin.x));
                            win.dy = Math.max(b.y - paper.y, Math.min(b.y + b.h - paper.height - paper.y, win.startY + at.y - origin.y));
                        }
                        onDoubleClicked: scene.arrange()
                    }
                }
                Rectangle {
                    y: 50
                    width: parent.width - 2
                    x: 1
                    height: 1
                    color: "#dce4ef"
                }
                Item {
                    id: body
                    x: 3
                    y: 51
                    width: parent.width - 6
                    height: parent.height - 54
                    clip: true
                }
            }
        ]
    }
    MiniWindow {
        rank: 0
        title: "Home"
        box: scene.rects.files
        Rectangle {
            width: parent.width * .255
            x: 0
            y: 0
            height: parent.height - 4
            color: "#eff4fb"
            Column {
                x: 9
                y: 16
                width: parent.width - 18
                spacing: 4
                Repeater {
                    model: ["Home", "Recent", "Desktop", "Projects", "Music", "Pictures", "Trash"]
                    Rectangle {
                        required property int index
                        required property string modelData
                        width: parent.width
                        height: 34
                        radius: 8
                        color: index === 0 ? scene.accent : "transparent"
                        Caption {
                            x: 14
                            height: parent.height
                            width: parent.width - 16
                            color: index === 0 ? "white" : "#334764"
                            text: modelData
                            font.pixelSize: 15
                        }
                    }
                }
            }
        }
        Column {
            x: parent.width * .255 + 18
            y: 13
            width: parent.width - x - 18
            spacing: scene.tiled ? 18 : (parent.height < 415 ? 6 : 10)
            Caption {
                text: "Folders"
                font.pixelSize: 19
                font.bold: true
            }
            Grid {
                width: parent.width
                columns: 3
                rowSpacing: 9
                Repeater {
                    model: ["Desktop", "Projects", "Documents", "Downloads", "Music", "Pictures"]
                    Item {
                        required property string modelData
                        width: parent.width / 3
                        height: scene.tiled ? 110 : 89
                        Rectangle {
                            id: folder
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 12
                            width: 81
                            height: 53
                            radius: 7
                            color: "#259ceb"
                            Rectangle {
                                width: 35
                                height: 15
                                radius: 5
                                color: "#259ceb"
                                y: -7
                            }
                            Rectangle {
                                x: 5
                                y: 6
                                width: 71
                                height: 28
                                radius: 5
                                color: "#d7eeff"
                            }
                            Rectangle {
                                width: parent.width
                                height: 46
                                y: 11
                                radius: 6
                                gradient: Gradient {
                                    GradientStop {
                                        position: 0
                                        color: "#82d8ff"
                                    }
                                    GradientStop {
                                        position: 1
                                        color: "#2b9af5"
                                    }
                                }
                            }
                        }
                        Caption {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 76
                            text: modelData
                            font.pixelSize: 14
                        }
                    }
                }
            }
            Rectangle {
                width: parent.width
                height: 1
                color: "#e4e9f1"
            }
            Caption {
                text: "Recent"
                font.pixelSize: 19
                font.bold: true
            }
            Row {
                width: parent.width
                spacing: 10
                Repeater {
                    model: ["coast", "bloom", "dusk"]
                    Column {
                        required property string modelData
                        width: (parent.width - 20) / 3
                        spacing: 7
                        Image {
                            width: parent.width
                            height: width * (scene.tiled ? .72 : .54)
                            source: "qrc:/assets/" + modelData + ".svg"
                            fillMode: Image.PreserveAspectCrop
                            clip: true
                        }
                        Caption {
                            text: modelData + ".jpg"
                            anchors.horizontalCenter: parent.horizontalCenter
                            font.pixelSize: 14
                        }
                    }
                }
            }
        }
    }
    MiniWindow {
        id: appearance
        rank: 1
        title: "Appearance"
        box: scene.rects.settings
        readonly property int bodyHeight: scene.rects.settings.h - 54
        Column {
            x: 22
            width: parent.width - 44
            y: parent.height < 212 ? 6 : 12
            spacing: parent.height < 212 ? 4 : parent.height < 230 ? 7 : 12
            Caption {
                text: "Window layout"
                font.weight: Font.DemiBold
                font.pixelSize: 17
            }
            Row {
                width: parent.width
                spacing: 12
                Repeater {
                    model: ["Classic", "Floating", "Tiling"]
                    Column {
                        required property string modelData
                        required property int index
                        width: (parent.width - 24) / 3
                        spacing: 5
                        Rectangle {
                            width: parent.width
                            height: appearance.bodyHeight < 212 ? 54 : 70
                            radius: 10
                            border.width: 3
                            border.color: scene.prefs.layout === modelData.toLowerCase() ? scene.accent : "transparent"
                            color: "#ffffff"
                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: 5
                                radius: 6
                                gradient: Gradient {
                                    GradientStop {
                                        position: 0
                                        color: "#6ed2ff"
                                    }
                                    GradientStop {
                                        position: 1
                                        color: "#0865cb"
                                    }
                                }
                                Rectangle {
                                    x: 7
                                    y: 7
                                    width: parent.width * .49
                                    height: index === 2 ? parent.height - 14 : parent.height - 28
                                    radius: 3
                                    color: "#ebf7ff"
                                }
                                Rectangle {
                                    anchors.right: parent.right
                                    anchors.rightMargin: 7
                                    y: index === 2 ? 7 : 16
                                    width: parent.width * (index === 2 ? .35 : .49)
                                    height: index === 2 ? parent.height - 14 : parent.height - 31
                                    radius: 3
                                    color: "#e9fcffff"
                                    border.color: "#bfd6ed"
                                }
                                Rectangle {
                                    visible: index !== 2
                                    width: index === 0 ? parent.width - 6 : parent.width / 2
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    y: parent.height - 10
                                    height: 6
                                    radius: 3
                                    color: "#e6ffffff"
                                }
                            }
                        }
                        Caption {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: modelData
                            font.pixelSize: 14
                        }
                    }
                }
            }
            Row {
                width: parent.width
                spacing: 10
                Caption {
                    text: "Accent color"
                    width: parent.width - 194
                    height: 24
                }
                Repeater {
                    model: [scene.prefs.accent, "#8957e8", "#ea5492", "#ff833b", "#00a77b", "#23baca"]
                    Rectangle {
                        required property string modelData
                        width: 21
                        height: 21
                        radius: 11
                        color: modelData
                    }
                }
            }
            Rectangle {
                width: parent.width
                height: 1
                color: "#dce4ee"
            }
            Item {
                width: parent.width
                height: 26
                Caption {
                    text: "Window animations"
                    height: parent.height
                }
                Rectangle {
                    anchors.right: parent.right
                    width: 45
                    height: 26
                    radius: 13
                    color: scene.prefs.animations ? scene.accent : "#bac6d4"
                    Rectangle {
                        width: 20
                        height: 20
                        radius: 10
                        x: scene.prefs.animations ? 22 : 3
                        y: 3
                        color: "white"
                    }
                }
            }
        }
    }
    MiniWindow {
        rank: 2
        title: "Wi-Fi"
        box: scene.rects.network
        Column {
            width: parent.width - 28
            x: 14
            y: 8
            spacing: 2
            Repeater {
                model: ["Studio 5G", "Home", "Guest"]
                Rectangle {
                    required property int index
                    required property string modelData
                    width: parent.width
                    height: index === 0 ? 54 : 39
                    radius: 10
                    color: index === 0 ? Qt.rgba(scene.accent.r, scene.accent.g, scene.accent.b, .1) : "transparent"
                    Column {
                        x: 14
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        Caption {
                            text: modelData
                            font.weight: Font.DemiBold
                        }
                        Caption {
                            visible: index === 0
                            text: "Connected"
                            color: scene.accent
                            font.pixelSize: 14
                        }
                    }
                    Row {
                        anchors.right: parent.right
                        anchors.rightMargin: 16
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 3
                        Repeater {
                            model: 4
                            Rectangle {
                                required property int index
                                width: 4
                                height: 6 + index * 4
                                radius: 2
                                y: 18 - height
                                color: scene.accent
                            }
                        }
                    }
                }
            }
        }
    }
    Surface {
        id: panel
        box: scene.rects.panel
        z: 10
        visible: scene.prefs.panel
        clip: true
        readonly property bool sharedDock: scene.classic && scene.prefs.dock
        radius: scene.tiled ? Math.min(scene.prefs.radius, 15) : 0
        color: "#ecf6fbff"
        Image {
            x: 16
            width: 23
            height: 23
            anchors.verticalCenter: parent.verticalCenter
            source: "qrc:/assets/luma.svg"
        }
        Caption {
            id: panelMenu
            x: 54
            height: parent.height
            text: scene.tiled ? "Luma" : scene.classic ? "Search" : "Files     Edit     View     Go     Window"
            font.pixelSize: 15
        }
        Caption {
            objectName: "panelPlugins"
            x: panelMenu.x + panelMenu.width + 24
            width: Math.max(0, (panel.sharedDock ? scene.rects.dock.x - panel.x : panelStatus.x) - x - 18)
            height: parent.height
            clip: true
            maximumLineCount: 1
            font.pixelSize: 15
            text: scene.plugins.map(plugin => plugin.text).join("    ·    ")
        }
        Caption {
            id: panelStatus
            anchors.right: parent.right
            anchors.rightMargin: 16
            width: Math.min(implicitWidth, Math.max(0, panel.sharedDock ? panel.x + panel.width - scene.rects.dock.x - scene.rects.dock.w - 32 : panel.width / 3))
            clip: true
            maximumLineCount: 1
            height: parent.height
            font.pixelSize: 15
            text: scene.prefs.widget === "clock" ? Qt.formatDateTime(new Date(), "ddd, MMM d") + "     " + scene.clock : scene.prefs.widget === "system" ? (scene.session.connected ? scene.session.monitors + " display   ·   " + scene.session.windows + " windows" : "Preview") : (scene.session.connected ? "Workspace  " + (scene.session.workspace || "–") + "      ·      " : "") + scene.clock
        }
    }
    Dock {
        property var box: scene.rects.dock
        visible: scene.prefs.dock
        x: box.x
        y: box.y
        width: box.w
        height: box.h
        z: 11
        classic: scene.classic && scene.prefs.panel
        accent: scene.accent
        Behavior on y {
            NumberAnimation {
                duration: scene.ms
                easing.type: Easing.OutCubic
            }
        }
    }
}
