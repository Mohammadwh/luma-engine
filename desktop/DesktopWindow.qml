pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

Window {
    id: root
    default property alias contents: body.data
    property Component headerContent: null
    property string iconName: ""
    property string iconArtwork: ""
    readonly property bool maximized: visibility === Window.Maximized
    readonly property bool fullScreen: visibility === Window.FullScreen
    readonly property int titleHeight: fullScreen ? 0 : (Theme.options.titleBarHeight ?? 50)
    readonly property int frameRadius: maximized || fullScreen ? 0 : Theme.radius
    readonly property int frameWidth: maximized || fullScreen || Theme.borderless ? 0 : (Theme.options.borderWidth ?? 1)
    readonly property bool captionLeft: Theme.options.captionLeft ?? false
    readonly property int captionStyle: Theme.options.captionStyle ?? 0

    flags: Qt.Window | Qt.FramelessWindowHint
    color: "transparent"
    minimumWidth: 360
    minimumHeight: 260
    visible: true

    function toggleMaximize() {
        if (maximized || fullScreen)
            showNormal();
        else
            showMaximized();
    }

    // Keep the frame outside the default property. Child controls declared
    // in Files and Settings belong to the content area below the title bar.
    readonly property Item frame: Item {
        parent: root.contentItem
        anchors.fill: parent

        // Stretch only the interior. The rounded antialiased corners retain
        // their radius while the window is resized, with no per-frame redraw.
        BorderImage {
            id: material
            anchors.fill: parent
            source: Theme.material ? Theme.texture(root.frameRadius) : ""
            border {
                left: 20
                top: 20
                right: 20
                bottom: 20
            }
            smooth: true
            opacity: Theme.windowOpacity
            visible: status === Image.Ready
        }
        Rectangle {
            anchors.fill: parent
            radius: root.frameRadius
            visible: !material.visible
            color: Theme.base
            opacity: Theme.windowOpacity
        }

        GlassPane {
            surface: Theme.base
            corner: root.frameRadius
            rim: root.frameWidth > 0
        }
        Item {
            id: titleBar
            width: parent.width
            height: root.titleHeight
            visible: !root.fullScreen
            readonly property int headerX: root.captionLeft ? captions.width : 0
            readonly property int headerWidth: Math.max(0, width - captions.width)

            AppMenu {
                id: windowMenu
            }
            function showMenu(x, y) {
                windowMenu.showAt(titleBar, x, y, [
                    ["restore", "Restore", () => root.showNormal(), "", root.maximized],
                    ["minus", "Minimize", () => root.showMinimized()],
                    ["square", "Maximize", () => root.showMaximized(), "", !root.maximized],
                    ["x", "Close", () => root.close(), "Alt+F4"]
                ]);
            }
            Shortcut {
                sequence: "Alt+Space"
                enabled: !root.fullScreen
                onActivated: titleBar.showMenu(8, titleBar.height - 4)
            }
            // Tabs in headerContent can consume a right click before the bar.
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.RightButton
                onClicked: mouse => titleBar.showMenu(mouse.x, mouse.y)
            }
            // The compositor owns the pointer grab. Custom tab buttons above
            // this area can still receive normal clicks and drags.
            Item {
                x: titleBar.headerX
                width: titleBar.headerWidth
                height: parent.height
                TapHandler {
                    enabled: Theme.options.doubleClickMaximize ?? true
                    acceptedButtons: Qt.LeftButton
                    onDoubleTapped: root.toggleMaximize()
                }
                DragHandler {
                    target: null
                    acceptedButtons: Qt.LeftButton
                    onActiveChanged: if (active)
                        root.startSystemMove()
                }
            }
            Row {
                visible: root.headerContent === null
                x: titleBar.headerX + (root.captionLeft ? 10 : 19)
                height: parent.height
                spacing: 12
                Icon {
                    visible: root.iconName.length > 0
                    name: root.iconName
                    artwork: root.iconArtwork
                    size: 20
                    anchors.verticalCenter: parent.verticalCenter
                }
                Text {
                    width: Math.max(0, titleBar.headerWidth - 76)
                    height: parent.height
                    text: root.title
                    color: Theme.text
                    textFormat: Text.PlainText
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.px(15)
                    font.weight: Font.Medium
                }
            }
            Loader {
                x: titleBar.headerX
                width: titleBar.headerWidth
                height: parent.height
                sourceComponent: root.headerContent
            }
            Row {
                id: captions
                x: root.captionLeft ? 0 : parent.width - width
                height: parent.height
                readonly property bool lights: root.captionStyle === 2
                readonly property bool compact: root.captionStyle === 1
                layoutDirection: root.captionLeft ? Qt.RightToLeft : Qt.LeftToRight
                leftPadding: lights ? 8 : compact ? 4 : 0
                rightPadding: leftPadding
                Repeater {
                    // Keep Close on the outer edge in both layouts. With lights
                    // on the left the order is red, amber, green.
                    model: captions.lights ? ["Maximize", "Minimize", "Close"] : ["Minimize", "Maximize", "Close"]
                    AbstractButton {
                        id: caption
                        required property string modelData
                        readonly property bool closeButton: modelData === "Close"
                        readonly property bool maximizeButton: modelData === "Maximize"
                        readonly property color ink: captions.lights ? "#301e16" : closeButton && (hovered || down) ? "white" : Theme.text
                        width: captions.lights ? 24 : captions.compact ? 36 : 46
                        height: titleBar.height
                        // Keep hit areas flush with the window edges. Only the
                        // background is inset, leaving the icon centers aligned.
                        padding: 0
                        topInset: root.frameWidth
                        bottomInset: 1
                        leftInset: closeButton && root.captionLeft ? root.frameWidth : 0
                        rightInset: closeButton && !root.captionLeft ? root.frameWidth : 0
                        hoverEnabled: true
                        focusPolicy: Qt.NoFocus
                        text: maximizeButton && root.maximized ? "Restore" : modelData
                        Accessible.name: text
                        ToolTip.visible: captions.lights && hovered
                        ToolTip.delay: 560
                        ToolTip.text: text
                        objectName: "caption-" + modelData.toLowerCase()
                        onClicked: {
                            // The xdg_toplevel request targets this surface even
                            // if keyboard focus changes during the click.
                            if (maximizeButton)
                                root.toggleMaximize();
                            else if (closeButton)
                                root.close();
                            else
                                root.showMinimized();
                        }
                        background: Item {
                            visible: !captions.lights
                            clip: true
                            opacity: caption.down ? 0.78 : caption.hovered ? 1 : 0
                            Behavior on opacity {
                                NumberAnimation {
                                    duration: caption.down ? 0 : Theme.ms(80)
                                }
                            }
                            // Extend the other three corners past the clip.
                            // Qt 6.6 has no per-corner Rectangle radii.
                            Rectangle {
                                radius: captions.compact ? Math.min(7, root.frameRadius)
                                    : caption.closeButton ? Math.max(0, root.frameRadius - root.frameWidth) : 0
                                x: captions.compact ? (parent.width - width) / 2 : root.captionLeft ? 0 : -radius
                                y: captions.compact ? (parent.height - height) / 2 : 0
                                width: captions.compact ? 31 : parent.width + radius
                                height: captions.compact ? 30 : parent.height + radius
                                color: caption.closeButton ? "#c42b1c" : Theme.hover
                            }
                        }
                        contentItem: Item {
                            Rectangle {
                                visible: captions.lights
                                anchors.centerIn: parent
                                width: 16
                                height: width
                                radius: width / 2
                                readonly property color fill: caption.closeButton ? "#ff665f"
                                    : caption.maximizeButton ? "#40ce75" : "#ffbf47"
                                color: caption.down ? Qt.darker(fill, 1.2)
                                    : caption.hovered ? Qt.lighter(fill, 1.2) : fill
                                border.color: caption.hovered ? "#bdffffff" : "#24000000"
                            }
                            Rectangle {
                                visible: !caption.closeButton && !caption.maximizeButton
                                anchors.centerIn: parent
                                width: captions.lights ? 8 : 12
                                height: captions.lights ? 1 : 2
                                color: caption.ink
                            }
                            Item {
                                visible: caption.maximizeButton
                                anchors.centerIn: parent
                                width: captions.lights ? 8 : 12
                                height: width
                                readonly property int offset: captions.lights ? 2 : 3
                                // Clip away the covered part of the rear
                                // outline without painting over the hover.
                                Item {
                                    visible: root.maximized
                                    anchors.top: parent.top
                                    anchors.right: parent.right
                                    width: parent.width - parent.offset
                                    height: parent.offset
                                    clip: true
                                    Rectangle {
                                        width: parent.width
                                        height: width
                                        color: "transparent"
                                        border.color: caption.ink
                                    }
                                }
                                Item {
                                    visible: root.maximized
                                    anchors.right: parent.right
                                    y: parent.offset
                                    width: parent.offset
                                    height: parent.height - parent.offset * 2
                                    clip: true
                                    Rectangle {
                                        anchors.right: parent.right
                                        anchors.bottom: parent.bottom
                                        width: parent.height + parent.width
                                        height: width
                                        color: "transparent"
                                        border.color: caption.ink
                                    }
                                }
                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.bottom: parent.bottom
                                    width: parent.width - (root.maximized ? parent.offset : 0)
                                    height: width
                                    color: "transparent"
                                    border.color: caption.ink
                                }
                            }
                            Item {
                                visible: caption.closeButton
                                anchors.centerIn: parent
                                width: 16
                                height: width
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: captions.lights ? 9 : 15
                                    height: 1.5
                                    rotation: 45
                                    antialiasing: true
                                    color: caption.ink
                                }
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: captions.lights ? 9 : 15
                                    height: 1.5
                                    rotation: -45
                                    antialiasing: true
                                    color: caption.ink
                                }
                            }
                        }
                    }
                }
            }
            Rectangle {
                height: 1
                width: parent.width
                color: Theme.line
                anchors.bottom: parent.bottom
            }
        }

        Item {
            id: body
            anchors.fill: parent
            anchors.topMargin: root.titleHeight
            clip: true
        }
        Rectangle {
            // In liquid mode the texture owns the lit edge. Keep explicit
            // accent, thick and accessibility borders above the material.
            visible: root.frameWidth > 0 && (!Theme.liquid || Theme.contrast ||
                     root.frameWidth > 1 || (Theme.options.borderAccent ?? false))
            radius: root.frameRadius
            anchors.fill: parent
            color: "transparent"
            border.color: (Theme.options.borderAccent ?? false)
                ? root.active ? Theme.accent : Qt.tint(Theme.rim, Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, .44))
                : root.active ? Qt.tint(Theme.rim, "#22ffffff") : Theme.rim
            border.width: root.frameWidth
        }

        Repeater {
            model: [Qt.LeftEdge, Qt.TopEdge, Qt.RightEdge, Qt.BottomEdge, Qt.TopEdge | Qt.LeftEdge, Qt.TopEdge | Qt.RightEdge, Qt.BottomEdge | Qt.RightEdge, Qt.BottomEdge | Qt.LeftEdge]
            delegate: MouseArea {
                required property int modelData
                required property int index
                readonly property bool corner: index >= 4
                readonly property int thickness: corner ? 9 : 4
                enabled: !root.maximized && !root.fullScreen
                x: modelData & Qt.RightEdge ? parent.width - width : 0
                y: modelData & Qt.BottomEdge ? parent.height - height : 0
                width: modelData & (Qt.LeftEdge | Qt.RightEdge) ? thickness : parent.width
                height: modelData & (Qt.TopEdge | Qt.BottomEdge) ? thickness : parent.height
                cursorShape: corner ? index % 2 === 0 ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor : index % 2 === 0 ? Qt.SizeHorCursor : Qt.SizeVerCursor
                acceptedButtons: Qt.LeftButton
                onPressed: root.startSystemResize(modelData)
            }
        }
    }
}
