pragma ComponentBehavior: Bound
import QtQuick
import QtMultimedia

Rectangle {
    id: root
    property bool sample: false
    property bool livePreview: false
    property bool suspended: false
    readonly property bool live: visible && mode === 0 && (!sample || livePreview)
    // The same instance is used by each real output and by the preview.
    // Shared settings remain active for any display with no override.
    property string outputName: sample ? "" : Screen.name
    readonly property string custom: String(Theme.store?.outputWallpaperUrls?.[outputName] || "")
    readonly property url sourceUrl: custom || Theme.store?.wallpaperUrl || ""
    readonly property bool video: /\.(mp4|m4v|mov|webm|mkv)$/i.test(String(sourceUrl))
    readonly property bool web: /\.html?$/i.test(String(sourceUrl))
    readonly property bool scene: /(\.pkg|\/scene\.json)$/i.test(String(sourceUrl))
    function pointer(x, y, click) {
        if (webPlayer.item) webPlayer.item.pointer(x, y, click)
        if (scenePlayer.item) scenePlayer.item.pointer(x, y, click)
    }
    readonly property bool animated: /\.(gif|webp)$/i.test(String(sourceUrl))
    readonly property int mode: custom ? 0 : (Theme.options.wallpaperMode ?? 0)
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
        readonly property string clip: String(root.sourceUrl)
        readonly property url poster: root.scene
            ? (/\/interactive\/(moonlit-pines|prism-tide)\/scene\.(pkg|json)$/.test(clip) ? clip.replace(/scene\.(pkg|json)$/, "preview.webp") : Theme.defaultWallpaper)
            : root.web
            ? (/\/interactive\/(tidal-glass|ember-dunes)\/index\.html$/.test(clip) ? clip.replace(/index\.html$/, "preview.webp") : Theme.defaultWallpaper)
            : root.video && clip.startsWith(Qt.resolvedUrl("motion/").toString())
            ? clip.replace(/\.mp4$/i, ".webp") : root.video ? Theme.defaultWallpaper : (root.custom || Theme.wallpaperUrl)
        source: root.mode === 0 && !playerReady ? poster : ""
        readonly property bool playerReady: root.scene ? !!scenePlayer.item?.ready : root.web ? (!!webPlayer.item?.ready && !root.suspended) : movie.item?.ready ?? false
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
            source: root.sourceUrl
            asynchronous: true
            cache: false
            fillMode: picture.fillMode
            sourceSize: picture.sourceSize
            playing: frameCount > 1
            paused: root.suspended
        }
    }
    Loader {
        id: scenePlayer
        anchors.fill: parent
        active: root.live && root.scene && !root.sample
        source: "ScenePlayer.qml"
        onLoaded: {
            item.file = Qt.binding(() => root.sourceUrl)
            item.paused = Qt.binding(() => root.suspended)
            item.fit = Qt.binding(() => root.fit)
        }
    }
    Loader {
        id: webPlayer
        anchors.fill: parent
        active: root.live && root.web && !root.sample && typeof wallpaperWeb !== "undefined"
        source: "InteractiveSurface.qml"
        onLoaded: {
            item.paused = Qt.binding(() => root.suspended)
            item.file = Qt.binding(() => root.sourceUrl)
        }
    }
    Loader {
        id: movie
        anchors.fill: parent
        active: root.live && root.video
        sourceComponent: VideoOutput {
            id: output
            readonly property int softwareFit: root.fit
            Component.onCompleted: if (typeof wallpaperFrames !== "undefined") wallpaperFrames.attach(output, videoSink)
            readonly property bool ready: player.position > 0 && player.hasVideo && player.error === MediaPlayer.NoError
            fillMode: root.fit === 2 ? VideoOutput.Stretch : root.fit === 1 ? VideoOutput.PreserveAspectFit : VideoOutput.PreserveAspectCrop
            MediaPlayer {
                id: player
                objectName: "wallpaperPlayer"
                source: root.sourceUrl
                videoOutput: output
                loops: MediaPlayer.Infinite
                // Retain the last frame and position while a fullscreen surface
                // covers this output. Do not restart a paused stream on load.
                readonly property bool suspend: root.suspended
                function syncPlayback() {
                    if (suspend) {
                        if (playbackState === MediaPlayer.PlayingState) pause()
                    } else if (playbackState === MediaPlayer.PausedState ||
                               (playbackState === MediaPlayer.StoppedState && mediaStatus === MediaPlayer.LoadedMedia)) {
                        play()
                    }
                }
                onMediaStatusChanged: if (mediaStatus === MediaPlayer.LoadedMedia) Qt.callLater(syncPlayback)
                onSuspendChanged: Qt.callLater(syncPlayback)
                onPlaybackStateChanged: if (suspend && playbackState === MediaPlayer.PlayingState) Qt.callLater(syncPlayback)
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
