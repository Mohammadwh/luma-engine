import QtQuick
import QtMultimedia

VideoOutput {
    id: output
    property url clipUrl
    fillMode: VideoOutput.PreserveAspectCrop
    MediaPlayer {
        source: output.clipUrl
        videoOutput: output
        // Source changes can leave an existing player stopped at LoadedMedia.
        onMediaStatusChanged: {
            if (mediaStatus === MediaPlayer.LoadedMedia && playbackState === MediaPlayer.StoppedState)
                Qt.callLater(play)
        }
        loops: MediaPlayer.Infinite
    }
}
