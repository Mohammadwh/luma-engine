pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Column {
    id: editor
    required property var spec
    readonly property var provider: typeof widgetData !== "undefined" ? widgetData : null
    readonly property bool observing: visible && !!provider && spec?.kind === "media"
    property bool initialized: false
    property bool subscribed: false
    spacing: 8
    function sync() {
        if (subscribed === observing) return;
        subscribed = observing;
        provider?.watch("media",subscribed);
    }
    onObservingChanged: if (initialized) sync()
    Component.onCompleted: { initialized = true; sync(); }
    Component.onDestruction: {
        initialized = false;
        if (subscribed) provider?.watch("media",false);
    }
    Connections {
        target: editor.provider
        function onMediaFailed() { warning.restart(); }
    }
    Timer { id: warning; interval: 3000 }
    QuickLabel {
        width: parent.width
        text: warning.running ? "The player could not complete this action."
            : [editor.provider?.title,editor.provider?.artist].filter(Boolean).join("  ·  ")
              || (editor.provider?.mediaActions.length ? "Media player" : "Open a player and start a track")
    }
    RowLayout {
        width: parent.width
        Repeater {
            model: ["Previous","PlayPause","Next"]
            QuickButton {
                required property string modelData
                objectName: "widget-media-" + modelData
                text: modelData === "PlayPause" ? editor.provider?.playing ? "Pause" : "Play" : modelData
                Layout.preferredWidth: 105
                Layout.minimumWidth: 48
                Layout.fillWidth: true
                enabled: editor.observing && editor.provider.mediaActions.includes(modelData)
                primary: modelData === "PlayPause"
                framed: true
                onClicked: editor.provider.mediaCommand(modelData)
            }
        }
    }
    Component { id: lyricsWindow; MusicLyrics {} }
    property var popup: null
    QuickButton {
        text: "Lyrics"
        framed: true
        enabled: !!editor.provider?.title
        onClicked: {
            if (!editor.popup) {
                const win=lyricsWindow.createObject(editor,{provider:editor.provider,transientParent:null})
                if (!win) return
                editor.popup=win
                win.closing.connect(function() { editor.popup=null; win.destroy() })
            }
            editor.popup.show()
            editor.popup.requestActivate()
        }
    }
}
