pragma ComponentBehavior: Bound
import QtQuick

// A scaled mock dock for the layout preview. It never launches applications.
Rectangle {
    id: dock
    property bool classic: false
    property color accent: "#276ef1"
    implicitWidth: 392
    implicitHeight: classic ? 50 : 64
    radius: height * 0.34
    color: classic ? "transparent" : "#c5edf7ff"
    border.width: classic ? 0 : 1
    border.color: "#e5ffffff"
    readonly property real iconSize: Math.min(39, (width - 30) / 9.4, height - 14)
    readonly property real ratio: Math.max(0, iconSize / 40)

    component Tile: Item {
        id: tile
        width: 40
        height: 40
        property color topColor: "#ffffff"
        property color bottomColor: "#f0f3f8"
        property bool active: false
        Rectangle {
            anchors.fill: parent
            anchors.topMargin: 2
            anchors.bottomMargin: -2
            radius: 11
            color: "#20374f70"
        }
        Rectangle {
            anchors.fill: parent
            radius: 11
            gradient: Gradient {
                GradientStop {
                    position: 0
                    color: tile.topColor
                }
                GradientStop {
                    position: 1
                    color: tile.bottomColor
                }
            }
            border.width: 1
            border.color: "#32ffffff"
        }
        Rectangle {
            visible: parent.active
            y: 43
            anchors.horizontalCenter: parent.horizontalCenter
            width: dock.classic ? 15 : 4
            height: dock.classic ? 3 : 4
            radius: 2
            color: dock.accent
        }
    }

    Row {
        anchors.centerIn: parent
        anchors.verticalCenterOffset: -1
        spacing: 8
        scale: dock.ratio

        Tile {
            Image {
                anchors.centerIn: parent
                width: 30
                height: 30
                source: "qrc:/assets/luma.svg"
                sourceSize.width: 72
                smooth: true
            }
        }
        Tile {
            topColor: "#92e1ff"
            bottomColor: "#1887ea"
            active: true
            Rectangle {
                x: 4
                y: 8
                width: 15
                height: 11
                radius: 3
                color: "#0f6dd4"
            }
            Rectangle {
                x: 4
                y: 11
                width: 32
                height: 20
                radius: 3
                color: "#0f6dd4"
            }
            Rectangle {
                x: 6
                y: 13
                width: 28
                height: 12
                radius: 2
                color: "#f4feff"
            }
            Rectangle {
                x: 3
                y: 16
                width: 34
                height: 17
                radius: 3
                gradient: Gradient {
                    GradientStop {
                        position: 0
                        color: "#99e6ff"
                    }
                    GradientStop {
                        position: 1
                        color: "#47b4ff"
                    }
                }
            }
        }
        Tile {
            Rectangle {
                anchors.centerIn: parent
                width: 34
                height: 34
                radius: 17
                gradient: Gradient {
                    GradientStop {
                        position: 0
                        color: "#19daf6"
                    }
                    GradientStop {
                        position: 1
                        color: "#1255dd"
                    }
                }
                Repeater {
                    model: 20
                    Item {
                        required property int index
                        anchors.fill: parent
                        rotation: index * 18
                        Rectangle {
                            x: 16.5
                            y: 1.5
                            width: 1
                            height: index % 5 === 0 ? 3 : 1.5
                            color: "white"
                        }
                    }
                }
                // Draw the two halves of the compass needle.
                Canvas {
                    anchors.fill: parent
                    onPaint: {
                        const ctx = getContext("2d");
                        ctx.clearRect(0, 0, width, height);
                        ctx.beginPath();
                        ctx.moveTo(6, 28);
                        ctx.lineTo(14, 14);
                        ctx.lineTo(20, 20);
                        ctx.fillStyle = "#ffffff";
                        ctx.fill();
                        ctx.beginPath();
                        ctx.moveTo(28, 6);
                        ctx.lineTo(14, 14);
                        ctx.lineTo(20, 20);
                        ctx.fillStyle = "#ff3b4e";
                        ctx.fill();
                    }
                }
            }
        }
        Tile {
            topColor: "#ff5c55"
            bottomColor: "#df1d30"
            Rectangle {
                x: 0
                y: 10
                width: 40
                height: 30
                radius: 10
                color: "white"
            }
            Rectangle {
                x: 0
                y: 10
                width: 40
                height: 13
                color: "white"
            }
            Rectangle {
                x: 10
                y: 2
                width: 3
                height: 6
                radius: 1.5
                color: "#ffebe4"
            }
            Rectangle {
                x: 27
                y: 2
                width: 3
                height: 6
                radius: 1.5
                color: "#ffebe4"
            }
            Text {
                anchors.centerIn: parent
                anchors.verticalCenterOffset: 4
                text: Qt.formatDate(new Date(), "d")
                font.pixelSize: 22
                font.weight: Font.DemiBold
                color: "#18243b"
            }
        }
        Tile {
            topColor: "#2253ec"
            bottomColor: "#42c5ff"
            Rectangle {
                x: 5
                y: 10
                width: 30
                height: 21
                radius: 3
                color: "white"
                Rectangle {
                    x: -1
                    y: 5
                    rotation: 34
                    width: 18
                    height: 1.5
                    color: "#2585f3"
                }
                Rectangle {
                    x: 13
                    y: 5
                    rotation: -34
                    width: 18
                    height: 1.5
                    color: "#2585f3"
                }
            }
        }
        Tile {
            Repeater {
                model: ["#ff9700", "#ffcb00", "#74c91b", "#04bcb7", "#208bf9", "#6f43da", "#e348a2", "#fc3e4e"]
                Item {
                    required property int index
                    required property string modelData
                    anchors.fill: parent
                    rotation: index * 45
                    Rectangle {
                        x: 15
                        y: 3
                        width: 10
                        height: 16
                        radius: 5
                        color: parent.modelData
                        opacity: 0.82
                    }
                }
            }
            Rectangle {
                anchors.centerIn: parent
                width: 7
                height: 7
                radius: 4
                color: "#fffefd"
            }
        }
        Tile {
            topColor: "#34405b"
            bottomColor: "#0b172a"
            Rectangle {
                x: 7
                y: 13
                rotation: 45
                width: 12
                height: 2.4
                radius: 1
                color: "#ffffff"
            }
            Rectangle {
                x: 7
                y: 20
                rotation: -45
                width: 12
                height: 2.4
                radius: 1
                color: "#ffffff"
            }
            Rectangle {
                x: 20
                y: 24
                width: 12
                height: 2.5
                radius: 1
                color: "#83e9ff"
            }
        }
        Tile {
            topColor: "#f8fbff"
            bottomColor: "#a7b3c4"
            active: true
            Repeater {
                model: 10
                Item {
                    required property int index
                    anchors.fill: parent
                    rotation: index * 36
                    Rectangle {
                        x: 17.5
                        y: 4
                        width: 5
                        height: 8
                        radius: 1
                        color: "#445570"
                    }
                }
            }
            Rectangle {
                anchors.centerIn: parent
                width: 25
                height: 25
                radius: 13
                color: "#445570"
            }
            Rectangle {
                anchors.centerIn: parent
                width: 16
                height: 16
                radius: 8
                color: "#e5edf6"
                border.color: "#93a2b9"
                border.width: 2
            }
            Rectangle {
                anchors.centerIn: parent
                width: 9
                height: 9
                radius: 5
                color: "#34415a"
            }
        }
    }
}
