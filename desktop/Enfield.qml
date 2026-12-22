// SPDX-License-Identifier: GPL-3.0-only
// Enfield by Darkkal44 and qylock contributors, see Enfield.LICENSE.
// https://github.com/Darkkal44/qylock/tree/c45eed24c0f9a3148a7d13081b28acc4d7874853/themes/enfield
// Adapted for Luma. Only the checked media and petals are drawn here.
// LoginFace owns the presentation and the host owns authentication.
import QtQuick
import QtMultimedia

Item {
    id: root
    enabled: false
    clip: true
    readonly property bool playing: player.error === MediaPlayer.NoError && player.hasVideo
                                    && player.playbackState === MediaPlayer.PlayingState
                                    && output.sourceRect.width > 0 && output.sourceRect.height > 0
    readonly property string clockFamily: orbitron.status === FontLoader.Ready ? orbitron.name : ""
    FontLoader {
        id: orbitron
        source: "file:///var/lib/luma-login/Orbitron-VariableFont_wght.ttf"
    }
    MediaPlayer {
        id: player
        source: "file:///var/lib/luma-login/bg.mp4"
        loops: MediaPlayer.Infinite
        videoOutput: output
        Component.onCompleted: play()
    }
    VideoOutput {
        id: output
        anchors.fill: parent
        fillMode: VideoOutput.PreserveAspectCrop
        opacity: root.playing ? 1 : 0
    }

    // Effect
    Repeater {
        model: root.playing ? 18 : 0
        delegate: Item {
            id: petal
            property real startX: Math.random() * root.width
            property real drift:  (Math.random() - 0.5) * 120
            property real dur:    7000 + Math.random() * 8000
            property real sz:     4 + Math.random() * 6
            property real delayMs: Math.random() * 8000
            property real rot:    Math.random() * 360

            x: startX; y: -20
            width: sz; height: sz * 0.6
            opacity: 0

            Rectangle {
                anchors.fill: parent
                radius: width * 0.5
                color: Qt.rgba(
                    0.85 + Math.random() * 0.15,
                    0.55 + Math.random() * 0.2,
                    0.65 + Math.random() * 0.2,
                    0.7
                )
                rotation: petal.rot
            }

            SequentialAnimation {
                running: true; loops: Animation.Infinite
                PauseAnimation { duration: petal.delayMs }
                ParallelAnimation {
                    NumberAnimation {
                        target: petal; property: "y"
                        from: -20; to: root.height + 20
                        duration: petal.dur; easing.type: Easing.InOutSine
                    }
                    NumberAnimation {
                        target: petal; property: "x"
                        from: petal.startX; to: petal.startX + petal.drift
                        duration: petal.dur; easing.type: Easing.InOutSine
                    }
                    SequentialAnimation {
                        NumberAnimation { target: petal; property: "opacity"; to: 0.75; duration: 800 }
                        PauseAnimation { duration: petal.dur - 1600 }
                        NumberAnimation { target: petal; property: "opacity"; to: 0; duration: 800 }
                    }
                    NumberAnimation {
                        target: petal; property: "rotation"
                        from: petal.rot; to: petal.rot + 540
                        duration: petal.dur
                    }
                }
            }
        }
    }
}
