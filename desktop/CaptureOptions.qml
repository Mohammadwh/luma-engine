pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Column {
    id: panel
    required property var spec
    spacing: 7
    readonly property var history: typeof lumaCaptures === "undefined" ? null : lumaCaptures
    readonly property bool observing: visible && !!history && spec?.kind === "captures"
    property bool initialized: false
    property bool subscribed: false
    function sync() {
        if (subscribed === observing) return;
        subscribed = observing;
        history?.watch(subscribed);
    }
    onObservingChanged: if (initialized) sync()
    Component.onCompleted: { initialized = true; sync(); }
    Component.onDestruction: {
        initialized = false;
        if (subscribed) history?.watch(false);
    }
    property string status: ""
    function perform(action) {
        if (!history?.act(chosen.currentText,action)) status = "This screenshot is unavailable."
        else status = action === "copy" ? "Path copied" : ""
    }
    QuickLabel {
        width: parent.width
        text: panel.status || (chosen.count ? "Recent screenshots" : "Take a screenshot to start") + "   ·   ~/Pictures/Screenshots"
        color: Theme.muted
        wrapMode: Text.Wrap
    }
    GridLayout {
        width: parent.width
        visible: chosen.count > 0
        columns: width < Theme.px(590) ? 3 : 4
        PreferenceSelect {
            id: chosen
            objectName: "capture-picker"
            Accessible.name: "Select a screenshot"
            Layout.columnSpan: parent.columns === 3 ? 3 : 1
            Layout.fillWidth: true
            Layout.minimumWidth: 75
            model: Array.from(panel.history?.items || []).map(item => item.name)
            onModelChanged: currentIndex = model?.length ? 0 : -1
            onCurrentTextChanged: panel.status = ""
        }
        QuickButton { text: "Open"; primary: true; onClicked: panel.perform("open") }
        QuickButton { text: "Copy path"; framed: true; onClicked: panel.perform("copy") }
        QuickButton { text: "Show in Files"; framed: true; onClicked: panel.perform("reveal") }
    }
}
