pragma ComponentBehavior: Bound
import QtQuick
import Luma.Scene 1.0

Item {
    id: root
    property alias file: scene.file
    property alias fit: scene.fit
    property alias paused: scene.paused
    readonly property bool ready: scene.gpu ? !!graphics.item?.ready : scene.ready
    readonly property bool reactive: scene.reactive
    readonly property string audioError: meter.error
    readonly property string error: scene.error || (graphics.status === Loader.Error
        ? "WebGL renderer unavailable." : graphics.item?.error || "")
    readonly property int skipped: scene.skipped + (graphics.item?.skipped || 0)
    function pointer(x,y,click = false) {
        if (scene.gpu) graphics.item?.pointer(x,y,click)
        else scene.pointer(x,y)
    }
    SceneSurface {
        id: scene
        objectName: "wall-scene-renderer"
        anchors.fill: parent
        visible: !gpu
    }
    Loader {
        id: graphics
        anchors.fill: parent
        active: scene.gpu
        sourceComponent: SceneGpuView {
            surface: scene
            paused: root.paused || !root.visible
            fit: root.fit
        }
    }
    WallpaperAudio {
        id: meter
        active: root.reactive && root.ready && root.visible && !root.paused && !!Theme.options.wallpaperAudio
        onSpectrumChanged: {
            if (scene.gpu) graphics.item?.audio(spectrum)
            else scene.spectrum(spectrum)
        }
    }
    TapHandler {
        enabled: scene.gpu
        onTapped: eventPoint => root.pointer(eventPoint.position.x, eventPoint.position.y, true)
    }
    HoverHandler {
        onPointChanged: root.pointer(point.position.x, point.position.y)
        onHoveredChanged: if (!hovered) root.pointer(root.width/2, root.height/2)
    }
}
