pragma ComponentBehavior: Bound
import QtQuick

Rectangle {
    id: root
    property bool sample: false
    readonly property int mode: Theme.options.wallpaperMode ?? 0
    readonly property int fit: Theme.options.wallpaperFit ?? 0
    color: Theme.options.desktopColor || Theme.base
    clip: true
    Rectangle {
        visible: root.mode === 2
        anchors.fill: parent
        gradient: Gradient {
            orientation: Theme.options.gradientDirection === 1 ? Gradient.Horizontal : Gradient.Vertical
            GradientStop { position: 0; color: root.color }
            GradientStop { position: 1; color: Theme.options.gradientColor || Theme.accent }
        }
    }
    Image {
        id: picture
        anchors.fill: parent
        source: root.mode === 0 ? Theme.wallpaperUrl : ""
        autoTransform: true
        smooth: true
        asynchronous: true
        cache: root.sample
        fillMode: [Image.PreserveAspectCrop, Image.PreserveAspectFit, Image.Stretch, Image.Pad, Image.Tile][root.fit]
        sourceSize.width: root.sample ? 540 : root.fit >= 3 ? -1 : Math.min(6144, Math.round(Screen.width * Screen.devicePixelRatio))
        sourceSize.height: root.sample ? 310 : root.fit >= 3 ? -1 : Math.min(6144, Math.round(Screen.height * Screen.devicePixelRatio))
    }
    Rectangle { anchors.fill: parent; color: "#090911"; opacity: Theme.wallpaperDim }
}
