pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

DesktopWindow {
    id: panel
    visible: false
    minimumHeight: 380
    width: Math.min(480,Screen.width-32)
    height: Math.min(680,Screen.height-48)
    required property var provider
    property int job: 0
    property string warning
    signal completed(var reply)
    function send(request) {
        if (!provider || job || !visible) return false
        warning=""
        job=provider.widgetRequest(request)
        if (!job) warning="The widget service is unavailable."
        return !!job
    }
    function cancel() {
        if (job) provider?.cancelRequest(job)
        job=0
    }
    Connections {
        target: panel.provider
        function onWidgetResponse(token,result) {
            if (token !== panel.job) return
            panel.job=0
            panel.warning=result.error || ""
            if (!panel.warning) panel.completed(result)
        }
    }
    Shortcut { sequence: "Escape"; enabled: panel.active; onActivated: panel.close() }
    onClosing: cancel()
    Component.onDestruction: cancel()
}
