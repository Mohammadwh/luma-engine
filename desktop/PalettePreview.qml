pragma ComponentBehavior: Bound
import QtQuick

Rectangle {
    id: sample
    required property int presetIndex
    readonly property var colors: Theme.palettes[presetIndex] || Theme.palettes[0]
    readonly property color ink: Theme.inkFor(sample.colors[1])
    radius: 5
    color: sample.colors[1]
    clip: true
    Image {
        anchors.fill: parent
        anchors.margins: 1
        fillMode: Image.PreserveAspectCrop
        sourceSize.width: width > 360 ? 960 : 320
        source: Theme.store ? Theme.wallpaperUrl : ""
        opacity: sample.presetIndex ? .43 : .93
        asynchronous: true
    }
    Rectangle {
        anchors.fill: parent
        radius: 4
        opacity: sample.presetIndex ? .38 : .12
        color: sample.colors[2]
    }
    Rectangle {
        x: parent.width * .29
        y: parent.height * .19
        width: parent.width * .61
        height: parent.height * .58
        radius: 4
        color: sample.colors[1]
        border.color: Qt.alpha(sample.ink, .31)
        Rectangle {
            x: 4
            y: 5
            width: parent.width * .27
            height: parent.height - 10
            radius: 2
            color: sample.colors[2]
        }
        Repeater {
            model: 3
            Rectangle {
                required property int index
                x: parent.width * .43
                y: 6 + index * (parent.height - 15) / 2
                width: parent.width * (index ? .34 : .45)
                height: 2
                color: Qt.alpha(sample.ink, index ? .33 : .67)
                radius: 1
            }
        }
    }
    Rectangle {
        height: 5
        width: parent.width
        anchors.bottom: parent.bottom
        color: sample.colors[1]
        Rectangle {
            width: parent.width * .31
            height: 2
            color: Qt.alpha(sample.ink, .47)
            anchors.centerIn: parent
        }
    }
}
