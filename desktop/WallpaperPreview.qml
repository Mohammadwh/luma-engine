pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia

Item {
    id: page
    required property var hub
    required property bool paused
    signal organize()
    signal back()
    readonly property bool live: !!hub.current.live
    readonly property bool steam: !!String(hub.current.workshop || "") || hub.current.source === "steam"
    readonly property bool scene: !!hub.current.scene
    readonly property bool web: !!hub.current.web
    readonly property bool canSave: available && (!web || !!webPlayer.item?.ready) && (!scene || !!scenePlayer.item?.ready)
    readonly property var interactive: scene ? scenePlayer.item : webPlayer.item
    readonly property bool reacts: !!interactive?.reactive && !!interactive?.ready
    property bool consent: false
    readonly property string sourceUrl: String(steam ? (hub.current.workshop || "") : (hub.current.lively || ""))
    readonly property bool narrow: width < Theme.px(660)
    readonly property bool available: !!hub.media.toString()
    property bool manualPause: false
    readonly property string detail: [scene ? "Wallpaper Engine Scene" : web ? "Interactive Web" : steam ? "Wallpaper Engine" : sourceUrl ? "LivelyWallpaper.app" : live ? "Live Wallpaper" : "Photo Wallpaper",
        hub.current.author || "", hub.current.resolution || "", hub.current.size || ""].filter(Boolean).join("   ·   ")
    function save() {
        if (!canSave) return
        if (hub.saved) organize()
        else hub.save()
    }
    ColumnLayout {
        anchors.fill: parent
        spacing: 14
        RowLayout {
            spacing: 12
            QuickButton {
                objectName: "wall-preview-back"
                glyph: "arrow-left"; framed: true; text: "Back"
                onClicked: page.back()
            }
            ColumnLayout {
                spacing: 3
                Layout.fillWidth: true
                QuickLabel {
                    Layout.fillWidth: true
                    font.pixelSize: Theme.px(19)
                    font.weight: Font.DemiBold
                    text: page.hub.current.name || ""
                }
                QuickLabel {
                    Layout.fillWidth: true
                    font.pixelSize: Theme.px(12)
                    color: Theme.muted
                    text: page.detail
                }
            }
            QuickButton {
                objectName: "wall-preview-source"
                text: page.steam ? "View on Workshop ↗" : "View on Lively ↗"
                glyph: page.narrow ? "link" : ""; framed: true
                visible: !!page.sourceUrl
                onClicked: Qt.openUrlExternally(page.sourceUrl)
            }
        }
        Rectangle {
            id: stage
            Layout.fillWidth: true; Layout.fillHeight: true
            radius: Theme.radius; color: "#090910"; clip: true
            Image {
                id: picture
                anchors.fill: parent
                source: page.live ? page.hub.current.thumb || "" : page.hub.media
                visible: page.scene ? (!scenePlayer.item?.ready || page.manualPause || page.paused) : page.web ? (!webPlayer.item?.ready || page.manualPause || page.paused) : !page.live || !video.item?.ready
                asynchronous: true
                fillMode: Image.PreserveAspectFit
                sourceSize.width: 2560
                autoTransform: true
                cache: false
            }
            Loader {
                id: scenePlayer
                anchors.fill: parent
                active: page.scene && page.available
                source: "ScenePlayer.qml"
                onLoaded: {
                    item.fit = 1
                    item.file = page.hub.media
                    item.paused = Qt.binding(() => page.paused || page.manualPause)
                }
            }
            Loader {
                id: webPlayer
                anchors.fill: parent
                active: page.web && page.available && (!!page.hub.current.trusted || page.consent)
                sourceComponent: InteractiveSurface {
                    file: page.hub.media
                    preview: true
                    paused: page.paused || page.manualPause
                }
            }
            Rectangle {
                anchors.fill: parent
                visible: page.web && !webPlayer.active
                color: "#cd0b0e18"
                Column {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 40, 460)
                    spacing: 12
                    QuickLabel {
                        text: "This wallpaper runs JavaScript. Only open a project if you trust its files."
                        width: parent.width; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
                    }
                    QuickLabel {
                        text: page.hub.current.root || ""
                        width: parent.width; color: Theme.muted; elide: Text.ElideMiddle
                        horizontalAlignment: Text.AlignHCenter; font.pixelSize: Theme.px(12)
                    }
                    QuickButton {
                        objectName: "wall-run-web"
                        text: "Run preview"; primary: true
                        anchors.horizontalCenter: parent.horizontalCenter
                        onClicked: page.consent = true
                    }
                }
            }
            Loader {
                id: video
                anchors.fill: parent
                active: page.live && !page.scene && !page.web && page.available
                sourceComponent: VideoOutput {
                    id: output
                    readonly property int softwareFit: 1
                    Component.onCompleted: if (typeof wallpaperFrames !== "undefined") wallpaperFrames.attach(output, videoSink)
                    readonly property bool ready: player.hasVideo && player.position > 0 && player.error === MediaPlayer.NoError
                    readonly property bool failed: player.error !== MediaPlayer.NoError
                    readonly property real progress: player.duration > 0 ? player.position/player.duration : 0
                    fillMode: VideoOutput.PreserveAspectFit
                    MediaPlayer {
                        id: player
                        objectName: "wall-preview-player"
                        videoOutput: output
                        source: page.hub.media
                        loops: MediaPlayer.Infinite
                        readonly property bool suspended: page.paused || page.manualPause
                        function sync() {
                            if (suspended) {
                                if (playing) pause()
                            } else if (mediaStatus === MediaPlayer.LoadedMedia || playbackState === MediaPlayer.PausedState)
                                play()
                        }
                        onMediaStatusChanged: if (mediaStatus === MediaPlayer.LoadedMedia) Qt.callLater(sync)
                        onSuspendedChanged: Qt.callLater(sync)
                        onPlayingChanged: if (player.playing && player.suspended) player.pause()
                    }
                }
            }
            Rectangle {
                visible: !!video.item?.ready
                width: parent.width * (video.item?.progress ?? 0); height: 3
                anchors.bottom: parent.bottom; color: Theme.tint
            }
            QuickButton {
                objectName: "wall-audio"
                anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 16
                visible: page.reacts
                readonly property bool enabledByUser: !!Theme.options.wallpaperAudio
                text: enabledByUser ? "Audio response on" : "React to system audio"
                primary: enabledByUser
                ink: primary ? Theme.tintInk : "#ffffff"
                background: Rectangle {
                    radius: 7
                    color: parent.primary ? Theme.tint : "#da101019"
                    border.color: Theme.line
                }
                onClicked: Theme.store.apply({"wallpaperAudio": !enabledByUser})
            }
            QuickButton {
                objectName: "wall-pause"
                visible: page.live && page.canSave && !video.item?.failed
                anchors.left: parent.left; anchors.bottom: parent.bottom; anchors.margins: 16
                ink: "#ffffff"
                text: page.manualPause ? "Play" : "Pause"
                background: Rectangle { radius: 7; color: "#bc101019"; border.color: Theme.line }
                onClicked: page.manualPause = !page.manualPause
            }
            Rectangle {
                anchors.centerIn: parent
                visible: note.text.length > 0
                color: "#da0a0a12"; radius: 10
                width: Math.min(parent.width - 30, note.implicitWidth + 36)
                height: note.height + 24
                QuickLabel {
                    id: note
                    textFormat: Text.PlainText
                    anchors.centerIn: parent
                    width: parent.width - 36
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    text: page.scene && !scenePlayer.item?.ready ? (scenePlayer.item?.error || (scenePlayer.status === Loader.Error ? "The Scene renderer is unavailable." : "Reading scene…"))
                          : webPlayer.item?.failed ? "This Web wallpaper could not start. Check the project files."
                          : video.item?.failed ? "This video can’t be played."
                          : !page.live && picture.status === Image.Error ? "This picture can’t be displayed."
                          : !page.available && page.hub.busy ? page.hub.message : ""
                }
            }
        }
        RowLayout {
            spacing: 10
            Layout.fillWidth: true
            QuickLabel {
                Layout.fillWidth: true; Layout.minimumWidth: 0
                visible: !page.narrow
                font.pixelSize: Theme.px(13); color: Theme.muted
                text: page.hub.saved ? "Saved" + (page.hub.albums.length > 1 ? "   ·   " + page.hub.albums.filter(a => a !== "Saved").join(", ") : "")
                      : page.scene ? "Local scene   ·   Move the pointer to interact"
                      : page.web ? "Move or click to interact   ·   Offline"
                      : page.steam ? "Local video   ·   Save keeps a link to this file"
                      : page.live ? "Muted preview   ·   Full video when saved or set" : "Preview   ·   Original quality"
            }
            Item { visible: page.narrow; Layout.fillWidth: true }
            QuickButton {
                visible: page.hub.busy
                text: "Cancel"; framed: true
                onClicked: if (page.available) page.hub.cancel(); else page.back()
            }
            QuickButton {
                objectName: "wall-download"
                visible: !!page.hub.current.lively && !page.hub.saved && !page.hub.busy
                text: "Download"; framed: true; implicitHeight: 40
                enabled: page.canSave
                onClicked: page.hub.download()
            }
            QuickButton {
                objectName: "wall-save"
                enabled: !page.hub.busy && page.canSave
                text: page.hub.saved ? "Saved" : "Save"
                hint: "Save to collection"
                implicitWidth: content.implicitWidth+30; implicitHeight: 40
                framed: true
                contentItem: Row {
                    id: content
                    spacing: 8
                    leftPadding: 12; rightPadding: 12
                    WallpaperMark { anchors.verticalCenter: parent.verticalCenter; filled: page.hub.saved }
                    QuickLabel { anchors.verticalCenter: parent.verticalCenter; text: page.hub.saved ? "Saved" : "Save" }
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "chevron-down"; size: 14 }
                }
                onClicked: page.save()
            }
            QuickButton {
                objectName: "wall-set"
                primary: true; implicitHeight: 40
                text: "Set wallpaper"
                enabled: page.canSave && !page.hub.busy && (page.live ? !video.item?.failed : picture.status === Image.Ready)
                onClicked: page.hub.apply()
            }
        }
        QuickLabel {
            visible: !!text
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            font.pixelSize: Theme.px(13)
            color: page.hub.error ? "#ffab99" : Theme.tint
            text: page.hub.error || page.interactive?.audioError || page.hub.message || (scenePlayer.item?.skipped ? "Partial scene. Some layers or effects are unsupported." : "")
        }
    }
}
