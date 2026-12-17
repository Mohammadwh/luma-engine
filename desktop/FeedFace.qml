pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: face
    required property var spec
    required property bool preview
    required property color bright
    required property color accent
    readonly property var feeds: typeof widgetFeeds !== "undefined" ? widgetFeeds : null
    readonly property string source: spec?.text || ""
    readonly property bool weather: spec?.kind === "weather"
    readonly property bool live: !!feeds && !!source && !preview && visible
    readonly property var report: {
        if (!live) return {};
        const revision = feeds.revision;
        return feeds.snapshot(spec.kind,source);
    }
    readonly property var stories: report.titles || []
    property int story: 0
    onStoriesChanged: story = 0

    // A settings preview never requests data or reports made-up readings.
    Timer {
        interval: 15000
        triggeredOnStart: true
        repeat: true
        running: face.live
        onTriggered: face.feeds.refresh(face.spec.kind,face.source)
    }
    Timer {
        interval: 9000
        repeat: true
        running: face.live && face.stories.length > 1
        onTriggered: face.story = (face.story + 1) % face.stories.length
    }
    component Ink: QuickLabel {
        style: face.spec?.style === 2 ? Text.Outline : Text.Normal
        styleColor: "#88040610"
    }
    Icon {
        name: face.weather ? "sun" : "globe"
        size: 19
        color: face.bright
        x: 19; y: 17
    }
    Ink {
        x: 46; y: 15; width: parent.width - 64; height: 23
        text: face.weather ? face.report.place || face.source || "Weather"
                           : face.source || "News ticker"
        font.pixelSize: 15
        font.weight: Font.DemiBold
        color: face.bright
    }
    Ink {
        x: 19; y: 40; width: parent.width - 38; height: 74
        readonly property bool reading: face.report.temperature !== undefined
        font.pixelSize: reading ? 47 : 17
        minimumPixelSize: reading ? 32 : 14
        fontSizeMode: Text.Fit
        font.weight: Font.Medium
        maximumLineCount: 3
        wrapMode: Text.Wrap
        text: reading ? face.report.temperature + "°C"
              : face.stories[face.story] || face.report.message
              || (face.preview ? face.weather ? "Local conditions" : "Latest headlines"
                               : "Enable in Desktop widgets")
    }
    Ink {
        x: 19; y: 114; width: parent.width - 38; height: 21
        font.pixelSize: 12
        color: Theme.muted
        text: face.weather ? (face.report.condition ? face.report.condition + "   ·   " : "") + "Open-Meteo"
                           : face.stories.length ? (face.story+1) + " / " + face.stories.length : "RSS"
    }
}
