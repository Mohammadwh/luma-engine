pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: face
    required property bool preview
    required property color bright
    required property bool clear
    readonly property var history: typeof lumaCaptures === "undefined" ? null : lumaCaptures
    readonly property bool observing: visible && !preview && !!history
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
    readonly property var captures: preview
        ? [{name:"Screenshot-091831.png",time:"16 Dec  09:18"},
           {name:"Screenshot-090547.png",time:"16 Dec  09:05"},
           {name:"Screenshot-212618.png",time:"15 Dec  21:26"}]
        : history?.items || []
    component Ink: QuickLabel {
        style: face.clear ? Text.Outline : Text.Normal
        styleColor: "#99060b14"
        font.pixelSize: 11
    }
    Icon { name: "camera"; x: 16; y: 12; color: face.bright; size: 16 }
    Ink {
        x: 40; y: 11; height: 18
        text: face.preview ? "CAPTURES  ·  PREVIEW" : "RECENT CAPTURES"
        font.weight: Font.DemiBold
        font.letterSpacing: 1.4
        color: face.bright
    }
    Ink {
        anchors.centerIn: parent
        visible: !face.captures.length
        text: "Take a screenshot to start"
        color: Theme.muted
        font.pixelSize: 14
    }
    Column {
        x: 16; y: 35; width: parent.width-32
        Repeater {
            model: face.captures
            Item {
                required property var modelData
                required property int index
                width: parent.width; height: 17
                Ink {
                    text: parent.modelData.name
                    width: parent.width-88; height: 17
                    elide: Text.ElideMiddle
                    color: parent.index ? Theme.text : face.bright
                }
                Ink {
                    text: parent.modelData.time
                    color: Theme.muted
                    anchors.right: parent.right
                    height: 17
                }
            }
        }
    }
}
