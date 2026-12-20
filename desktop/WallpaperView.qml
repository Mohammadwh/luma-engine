pragma ComponentBehavior: Bound
import QtQuick
import QtMultimedia

Rectangle {
    id: root
    property bool sample: false
    property bool livePreview: false
    readonly property bool live: visible && mode === 0 && (!sample || livePreview)
    readonly property bool animated: /\.(gif|webp)$/i.test(Theme.options.wallpaper || "")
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
        source: root.mode === 0 && !(root.live && Theme.videoBackground && playerReady) ? Theme.wallpaperUrl : ""
        readonly property bool playerReady: movie.item?.ready ?? false
        autoTransform: true
        smooth: true
        asynchronous: true
        cache: root.sample
        fillMode: [Image.PreserveAspectCrop, Image.PreserveAspectFit, Image.Stretch, Image.Pad, Image.Tile][root.fit]
        sourceSize.width: root.sample ? 540 : root.fit >= 3 ? -1 : Math.min(6144, Math.round(Screen.width * Screen.devicePixelRatio))
        sourceSize.height: root.sample ? 310 : root.fit >= 3 ? -1 : Math.min(6144, Math.round(Screen.height * Screen.devicePixelRatio))
    }
    Loader {
        anchors.fill: parent
        active: root.live && root.animated
        sourceComponent: AnimatedImage {
            source: Theme.wallpaperUrl
            asynchronous: true
            cache: false
            fillMode: picture.fillMode
            sourceSize: picture.sourceSize
            playing: frameCount > 1
        }
    }
    Loader {
        id: movie
        anchors.fill: parent
        active: root.live && Theme.videoBackground
        sourceComponent: VideoOutput {
            id: output
            readonly property bool ready: player.hasVideo && player.error === MediaPlayer.NoError
            fillMode: root.fit === 2 ? VideoOutput.Stretch : root.fit === 1 ? VideoOutput.PreserveAspectFit : VideoOutput.PreserveAspectCrop
            MediaPlayer {
                id: player
                source: Theme.store.wallpaperUrl
                videoOutput: output
                loops: MediaPlayer.Infinite
                autoPlay: true
                // No audio output is connected.
                onErrorOccurred: (error, message) => console.warn("Wallpaper:", message)
            }
            Text {
                anchors.centerIn: parent
                visible: root.sample && player.error !== MediaPlayer.NoError
                text: "Cannot play video"
                color: "white"
            }
        }
    }
    Rectangle { anchors.fill: parent; color: "#090911"; opacity: Theme.wallpaperDim }
}
