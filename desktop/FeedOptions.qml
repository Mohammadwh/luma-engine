pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Column {
    id: panel
    required property var spec
    signal patch(var patch)
    spacing: 7
    readonly property var feeds: typeof widgetFeeds !== "undefined" ? widgetFeeds : null
    readonly property bool github: spec?.kind === "github"
    readonly property bool weather: spec?.kind === "weather"
    readonly property string saved: spec?.text || ""
    readonly property string candidate: weather || github ? city.text.trim().replace(/\s+/g," ") : channel.currentText
    readonly property bool approved: {
        if (!feeds || !saved) return false;
        const revision = feeds.revision;
        return feeds.allowed(spec.kind,saved);
    }
    property string problem: ""
    property bool initialized: false
    Component.onCompleted: initialized = true
    onSavedChanged: {
        if (!initialized) return;
        city.text = saved;
        channel.currentIndex = Math.max(0,channel.find(saved));
        problem = "";
    }

    RowLayout {
        width: parent.width
        spacing: 8
        TextField {
            id: city
            objectName: "widget-weather-city"
            visible: panel.weather || panel.github
            Layout.fillWidth: true
            Layout.minimumWidth: 40
            Layout.preferredHeight: 36
            maximumLength: 100
            placeholderText: panel.github ? "GitHub username" : "Enter a city"
            Accessible.name: placeholderText
            text: panel.saved
            selectByMouse: true
            color: Theme.text
            placeholderTextColor: Theme.muted
            font.family: Theme.fontFamily
            font.pixelSize: Theme.px(14)
            leftPadding: 11
            rightPadding: 11
            background: Rectangle {
                radius: 6
                color: Theme.panel
                border.color: city.activeFocus ? Theme.tint : Theme.line
            }
        }
        PreferenceSelect {
            id: channel
            objectName: "widget-news-channel"
            visible: !panel.weather && !panel.github
            Accessible.name: "News source"
            Layout.fillWidth: true
            Layout.minimumWidth: 40
            model: ["ISNA Persian","Arch Linux"]
            currentIndex: Math.max(0,model.indexOf(panel.saved))
        }
        QuickButton {
            objectName: "widget-feed-permission"
            readonly property bool revoke: panel.approved && panel.candidate === panel.saved
            text: revoke ? "Disable" : "Enable"
            enabled: !!panel.feeds && panel.candidate.length >= (panel.github ? 1 : 2)
            primary: !revoke
            framed: true
            onClicked: {
                const value = panel.candidate;
                if (!panel.feeds.approve(panel.spec.kind,value,!revoke)) {
                    panel.problem = "Check your source and try again.";
                    return;
                }
                panel.problem = "";
                if (value !== panel.saved) panel.patch({text:value});
            }
        }
    }
    QuickLabel {
        width: parent.width
        wrapMode: Text.Wrap
        color: Theme.muted
        font.pixelSize: Theme.px(12)
        text: panel.problem || (!panel.feeds ? "Online feeds are unavailable."
            : panel.github ? "Enable to fetch the latest 50 public GitHub events for this username every 20 minutes."
            : panel.weather ? "Enable to send this city to Open-Meteo for weather updates. Your device location stays private."
                            : "Enable to fetch headlines from this source every 20 minutes.")
    }
}
