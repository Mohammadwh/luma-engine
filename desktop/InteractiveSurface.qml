pragma ComponentBehavior: Bound
import QtQuick
import QtWebEngine
import Luma.Scene 1.0

Item {
    id: wall
    property url file
    property bool preview: false
    property bool paused: false
    property url document
    property bool started: false
    property bool failed: false
    property bool ready: false
    property bool reactive: false
    readonly property string audioError: meter.error
    WallpaperAudio {
        id: meter
        active: wall.reactive && wall.ready && !wall.suspended && !!Theme.options.wallpaperAudio
        onSpectrumChanged: if (wall.ready && !wall.suspended)
            browser.runJavaScript("window.lumaAudio?.(" + JSON.stringify(spectrum) + ")")
    }
    property point cursor
    readonly property bool suspended: paused || !visible

    function rejectDialog(request) {
        request.accepted = true
        request.dialogReject()
    }
    function load() {
        ready = false
        reactive = false
        if (document.toString()) wallpaperWeb.close(document)
        document = wallpaperWeb.open(file, preview)
        failed = !document.toString()
        if (!failed) browser.url = document
    }
    function freeze() {
        if (!ready) return
        if (!suspended) browser.lifecycleState = WebEngineView.LifecycleState.Active
        browser.runJavaScript("window.wallpaperPropertyListener?.setPaused?.(" + suspended + ")")
        if (suspended) browser.lifecycleState = WebEngineView.LifecycleState.Frozen
    }
    function pointer(x, y, click) {
        if (suspended || !ready || !width || !height) return
        cursor = Qt.point(Math.max(0, Math.min(1, x/width)), Math.max(0, Math.min(1, y/height)))
        if (click) send(true)
        else if (!throttle.running) throttle.start()
    }
    function send(click) {
        if (suspended || !ready) return
        const point = JSON.stringify([cursor.x, cursor.y, click])
        browser.runJavaScript("window.lumaPointer && window.lumaPointer(..." + point + ")")
    }
    Timer { id: throttle; interval: 32; onTriggered: wall.send(false) }
    onSuspendedChanged: Qt.callLater(freeze)
    onFileChanged: if (started) load()
    Component.onCompleted: {
        const script = WebEngine.script()
        script.name = "Luma desktop input"
        script.injectionPoint = WebEngineScript.DocumentCreation
        script.worldId = WebEngineScript.MainWorld
        script.sourceCode = `
            for (const key of ['RTCPeerConnection', 'webkitRTCPeerConnection', 'WebTransport', 'WebSocket'])
                Object.defineProperty(window, key, { value: undefined, configurable: false });
            (() => {
                let listener;
                window.wallpaperRegisterAudioListener = fn => {
                    listener = typeof fn === 'function' ? fn : null;
                    console.info(listener ? 'luma:audio:on' : 'luma:audio:off');
                    if (listener) listener(Array(128).fill(0));
                };
                window.lumaAudio = spectrum => listener?.(spectrum);
            })();
            window.lumaPointer = (x, y, click) => {
                const init = {bubbles:true, clientX:x*innerWidth, clientY:y*innerHeight, view:window};
                const el = document.elementFromPoint(init.clientX, init.clientY) || document.body;
                if (!el) return;
                for (const type of (click ? ['pointerdown','mousedown','pointerup','mouseup','click'] : ['pointermove','mousemove'])) {
                    const Ctor = type.startsWith('pointer') ? PointerEvent : MouseEvent;
                    el.dispatchEvent(new Ctor(type, {...init, pointerType:'mouse', isPrimary:true, buttons:type.endsWith('down') ? 1 : 0}));
                }
            };
        `
        browser.userScripts.insert(script)
        started = true
        if (file.toString()) load()
    }
    Component.onDestruction: if (typeof wallpaperWeb !== "undefined" && wallpaperWeb) wallpaperWeb.close(document)
    WebEngineView {
        id: browser
        objectName: "wall-interactive-browser"
        anchors.fill: parent
        visible: !wall.suspended && !wall.failed
        enabled: wall.preview
        activeFocusOnPress: false
        profile: wallpaperWeb.local
        audioMuted: true
        backgroundColor: "#0b0d18"
        settings.unknownUrlSchemePolicy: WebEngineSettings.DisallowUnknownUrlSchemes
        settings.localContentCanAccessFileUrls: false
        settings.localContentCanAccessRemoteUrls: false
        settings.localStorageEnabled: false
        settings.javascriptCanOpenWindows: false
        settings.javascriptCanAccessClipboard: false
        settings.javascriptCanPaste: false
        settings.navigateOnDropEnabled: false
        settings.showScrollBars: false
        settings.fullScreenSupportEnabled: false
        settings.screenCaptureEnabled: false
        settings.focusOnNavigationEnabled: false
        settings.pdfViewerEnabled: false
        settings.dnsPrefetchEnabled: false
        settings.webRTCPublicInterfacesOnly: true
        onJavaScriptConsoleMessage: (level, message, line, source) => {
            if (message === "luma:audio:on" || message === "luma:audio:off")
                wall.reactive = message === "luma:audio:on"
        }
        onNavigationRequested: request => {
            if (!request.isMainFrame || String(request.url).split("#")[0] !== String(wall.document))
                request.reject()
        }
        onFileDialogRequested: request => wall.rejectDialog(request)
        onJavaScriptDialogRequested: request => wall.rejectDialog(request)
        onAuthenticationDialogRequested: request => wall.rejectDialog(request)
        onColorDialogRequested: request => wall.rejectDialog(request)
        onContextMenuRequested: request => request.accepted = true
        onFileSystemAccessRequested: request => request.reject()
        onPermissionRequested: permission => permission.deny()
        onFullScreenRequested: request => request.reject()
        onWebAuthUxRequested: request => request.cancel()
        onRegisterProtocolHandlerRequested: request => request.reject()
        onRenderProcessTerminated: { wall.failed = true; wall.ready = false }
        onLoadingChanged: info => {
            if (info.status === WebEngineLoadingInfo.LoadSucceededStatus) {
                wall.ready = true
                const defaults = JSON.stringify(wallpaperWeb.defaults(wall.document))
                runJavaScript("window.wallpaperPropertyListener?.applyUserProperties?.(JSON.parse(" +
                              JSON.stringify(defaults) + "))")
                Qt.callLater(wall.freeze)
            } else if (info.status === WebEngineLoadingInfo.LoadFailedStatus) {
                wall.failed = true
                wall.ready = false
            }
        }
    }
}
