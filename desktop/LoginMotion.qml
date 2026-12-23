// Loaded only by LoginFace, never as part of the credential form.
// No network sources, paths from a profile, audio track or input handlers.
import QtQuick
import QtMultimedia

Item {
    id: motion
    enabled: false
    clip: true
    property int templateId: 0
    readonly property string clockFamily: ""
    readonly property bool playing: player.error === MediaPlayer.NoError && player.hasVideo &&
                                    player.playbackState === MediaPlayer.PlayingState && frames.sourceRect.width > 0
    MediaPlayer {
        id: player
        source: motion.templateId === 1 ? Qt.resolvedUrl("motion/eclipse-night.mp4")
              : motion.templateId === 2 ? Qt.resolvedUrl("motion/blue-bloom.mp4") : ""
        loops: MediaPlayer.Infinite
        videoOutput: frames
        onSourceChanged: if (source.toString()) play()
    }
    VideoOutput {
        id: frames
        anchors.fill: parent
        fillMode: VideoOutput.PreserveAspectCrop
        opacity: motion.playing ? 1 : 0
    }
}
