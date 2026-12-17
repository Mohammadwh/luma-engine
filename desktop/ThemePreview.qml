pragma ComponentBehavior: Bound
import QtQuick

Rectangle {
    id: demo
    color: Theme.rim
    radius: 9
    property var o: Theme.options
    readonly property int dockHeight: Math.round((o.barHeight ?? 48) * .21)
    readonly property real winRadius: Math.round(Theme.radius / 2)
    WallpaperView {
        id: desk
        anchors.fill: parent
        anchors.margins: 2
        sample: true
        Rectangle {
            x: parent.width * .42
            y: (parent.height - demo.dockHeight) * .18 + (demo.o.barTop ? demo.dockHeight : 0)
            width: parent.width * .47
            height: (parent.height - demo.dockHeight) * .52
            radius: demo.winRadius
            color: Qt.alpha(Theme.panel, Theme.windowOpacity)
            GlassPane { previewBackdrop: true }
            border.color: (demo.o.borderAccent ?? false) ? Theme.accent : Theme.rim
            border.width: Theme.borderless ? 0 : Math.min(demo.o.borderWidth ?? 1, 1)
            Column {
                x: parent.width * .5
                y: 17
                spacing: 5
                Repeater {
                    model: 3
                    Rectangle {
                        required property int index
                        width: desk.width * (.19 - .03 * index)
                        height: 3
                        radius: 2
                        color: index ? Theme.line : Theme.tint
                    }
                }
            }
        }
        Rectangle {
            id: sample
            width: parent.width * .54
            height: (parent.height - demo.dockHeight) * .58
            y: (parent.height - demo.dockHeight) * .32 + (demo.o.barTop ? demo.dockHeight : 0)
            x: parent.width * .11
            radius: demo.winRadius
            color: Qt.alpha(Theme.base, Theme.windowOpacity)
            GlassPane { previewBackdrop: true; surface: Theme.base }
            border.width: Theme.borderless ? 0 : Math.min(2, demo.o.borderWidth ?? 1)
            border.color: demo.o.borderAccent ? Theme.tint : Theme.rim
            Rectangle {
                x: 2; y: 12; width: parent.width - 4; height: 1
                color: Theme.line
            }
            Row {
                x: demo.o.captionLeft ? 6 : parent.width - width - 6
                y: 5; spacing: 3
                Repeater {
                    model: 3
                    Rectangle {
                        required property int index
                        width: 4; height: width
                        radius: 2
                        color: demo.o.captionStyle === 2 ? ["#fa6c60","#f4ba42","#43c967"][index] : Theme.muted
                    }
                }
            }
            Rectangle { x: 4; y: 17; height: parent.height - 21; width: parent.width * .28; radius: 2; color: Theme.panel }
            Rectangle { x: 6; y: 23; height: 8; width: parent.width * .28 - 4; radius: 2; color: Theme.selection }
            Row {
                x: parent.width * .37; y: 21; spacing: 5
                Repeater {
                    model: 3
                    Image {
                        width: sample.width * .16; height: width; source: Theme.icon("folder")
                        sourceSize: Qt.size(45,45)
                        smooth: true
                    }
                }
            }
            Rectangle {
                x: parent.width * .37; y: parent.height - 11
                height: 3; width: parent.width * .49; radius: 2; color: Theme.line
            }
        }
        Rectangle {
            transformOrigin: Item.Center
            width: Theme.verticalBar ? parent.height : parent.width
            height: demo.dockHeight
            rotation: Theme.verticalBar ? 90 : 0
            x: Theme.verticalBar ? (Theme.barEdge === 2 ? height/2 : parent.width-height/2) - width/2 : 0
            y: Theme.verticalBar ? (parent.height-height)/2 : Theme.barEdge === 1 ? 0 : parent.height - height
            color: Theme.taskbarGlass
            Row {
                x: Theme.taskbarLeft ? 6 : (parent.width - width) / 2
                anchors.verticalCenter: parent.verticalCenter
                spacing: Math.max(2, Math.round((demo.o.barSpacing ?? 21) / 4))
                Repeater {
                    model: [Theme.tint, "#6eabeb", Theme.folder, "#80c3bc", "#9dbbf2", "#c4d5ea"]
                    Rectangle {
                        required property var modelData
                        width: Math.min(demo.dockHeight - 4, (demo.o.barIconSize ?? 24) / 4)
                        height: width; radius: 2; color: modelData
                    }
                }
            }
            Rectangle {
                visible: demo.o.showClock ?? true
                height: 3; radius: 2; width: 16; color: Theme.muted
                anchors.verticalCenter: parent.verticalCenter; x: parent.width - 21
            }
        }
    }
}
