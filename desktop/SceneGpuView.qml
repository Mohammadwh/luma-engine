pragma ComponentBehavior: Bound
import QtQuick
import QtWebEngine

Item {
    id: view
    required property var surface
    required property int fit
    required property bool paused
    property url source
    property bool ready: false
    property string error: ""
    property int skipped: 0
    property point cursor
    function fail(reason) {
        check.stop()
        timeout.stop()
        ready = false
        error = reason
    }
    function sync() {
        if (!ready) return
        if (!paused) browser.lifecycleState = WebEngineView.LifecycleState.Active
        browser.runJavaScript("lumaScene.fit(" + fit + ");lumaScene.pause(" + paused + ")")
        if (paused) browser.lifecycleState = WebEngineView.LifecycleState.Frozen
    }
    function audio(bins) {
        if (ready && !paused) browser.runJavaScript("lumaScene.audio(" + JSON.stringify(bins) + ")")
    }
    function pointer(x,y,click) {
        if (!ready || paused || width <= 0 || height <= 0) return
        cursor = Qt.point(Math.max(0,Math.min(1,x/width)),Math.max(0,Math.min(1,y/height)))
        if (click) {
            move.stop()
            browser.runJavaScript("lumaScene.pointer(" + cursor.x + "," + cursor.y + ",true)")
            release.restart()
        } else if (!move.running && !release.running) move.start()
    }
    onPausedChanged: Qt.callLater(sync)
    onFitChanged: sync()
    Component.onCompleted: {
        source = wallpaperWeb.openScene(surface)
        if (source.toString()) browser.url = source
        else fail("Cannot prepare this scene.")
    }
    Component.onDestruction: if (typeof wallpaperWeb !== "undefined" && wallpaperWeb) wallpaperWeb.close(source)
    Timer {
        id: release
        interval: 80
        onTriggered: move.restart()
    }
    Timer {
        id: move
        interval: 32
        onTriggered: if (view.ready && !view.paused)
            browser.runJavaScript("lumaScene.pointer(" + view.cursor.x + "," + view.cursor.y + ")")
    }
    Timer {
        id: timeout
        interval: 20000
        running: !view.paused && !view.ready && !view.error
        onTriggered: view.fail("3D scene timed out. Check WebGL 2 support and the project shaders.")
    }
    Timer {
        id: check
        interval: 85
        repeat: true
        property bool pending: false
        onTriggered: {
            if (pending || view.paused) return
            pending = true
            browser.runJavaScript("[window.lumaSceneError || window.lumaScene?.status, window.lumaScene?.skipped, window.lumaScene?.warning]", result => {
                if (!check) return
                pending = false
                if (!result || !check.running || result[0] === "loading") return
                check.stop()
                timeout.stop()
                if (result[0] !== "ready") {
                    view.fail(String(result[0] || "3D renderer failed to start."))
                    return
                }
                view.skipped = result[1] || 0
                if (result[2]) console.warn("Scene material:", String(result[2]).slice(0,256))
                view.ready = true
                view.sync()
            })
        }
    }
    WebEngineView {
        id: browser
        objectName: "wall-scene-gpu"
        anchors.fill: parent
        profile: wallpaperWeb.local
        enabled: false
        visible: !view.paused && !view.error
        audioMuted: true
        settings.webGLEnabled: true
        settings.showScrollBars: false
        settings.localContentCanAccessFileUrls: false
        settings.localContentCanAccessRemoteUrls: false
        settings.javascriptCanOpenWindows: false
        settings.localStorageEnabled: false
        settings.navigateOnDropEnabled: false
        settings.dnsPrefetchEnabled: false
        settings.focusOnNavigationEnabled: false
        onNavigationRequested: request => {
            if (!request.isMainFrame || String(request.url) !== String(view.source)) request.reject()
        }
        onPermissionRequested: permission => permission.deny()
        onRenderProcessTerminated: view.fail("3D renderer stopped.")
        onLoadingChanged: info => {
            if (info.status === WebEngineLoadingInfo.LoadSucceededStatus) check.start()
            if (info.status === WebEngineLoadingInfo.LoadFailedStatus) view.fail("Cannot load the offline 3D renderer.")
        }
    }
}
