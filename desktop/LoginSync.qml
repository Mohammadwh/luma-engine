pragma ComponentBehavior: Bound
import QtQuick

// Settings keeps one sender alive even when the user is on another page.
// The editor gets the same resolved colors, with sending turned off.
QtObject {
    id: sync
    property bool autoSync: true
    readonly property var service: typeof lumaLogin !== "undefined" ? lumaLogin : null
    readonly property var options: Theme.options
    readonly property bool follow: options.loginFollow ?? true
    // A file picked by the user or a Store theme always takes precedence.
    readonly property int templateId: !options.loginPicture && [1,2,3].includes(options.loginTemplate)
                                     ? options.loginTemplate : 0
    readonly property color accent: follow ? Theme.accent : (options.loginAccent || "#2aabee")
    readonly property color surface: follow ? Theme.panel : Theme.surface(options.loginSurface || "#172533")
    readonly property color ink: follow ? Theme.text : "#f4f2ff"
    readonly property int layout: options.loginLayout ?? 0
    readonly property int style: options.loginStyle ?? 0
    readonly property int dim: options.loginDim ?? 24
    readonly property bool clockVisible: options.loginClock ?? true
    readonly property bool twelveHour: options.loginClock12 ?? false
    readonly property bool powerVisible: options.loginPower ?? true
    readonly property bool avatarVisible: options.loginAvatar ?? true

    // A portable profile, Undo or an unrelated change cannot publish a file.
    // Wallpaper is added only by the editor's explicit Apply button.
    readonly property string signature: JSON.stringify({
        Accent: accent.toString(), Surface: surface.toString(), Text: ink.toString(),
        Template: templateId, Animated: options.loginMotion ?? true, Layout: layout, Style: style, Dimming: dim, ShowClock: clockVisible,
        Clock12: twelveHour, ShowPower: powerVisible, ShowAvatar: avatarVisible
    })
    readonly property bool canSync: autoSync && !!service && service.active && service.owner && !service.busy
    property string lastSent: ""
    function send() {
        if (!canSync || lastSent === signature) return;
        lastSent = signature;
        service.sync(JSON.parse(signature));
    }
    readonly property Timer delay: Timer {
        interval: 170
        onTriggered: sync.send()
    }
    onSignatureChanged: if (canSync && delay) delay.restart()
    onCanSyncChanged: {
        if (canSync && delay) delay.restart();
        if (!service?.owner) lastSent = "";
    }
    Component.onCompleted: if (canSync) delay.restart()
    Component.onDestruction: if (delay?.running) send()
}
