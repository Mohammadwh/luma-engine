// Standalone example: qs -p /path/to/Workspace.qml, with luma on PATH.
// Click the indicator to quit. No space is reserved and no WM state is changed.
import QtQuick
import Quickshell
import Quickshell.Io

PanelWindow {
    id: root
    anchors {
        top: true
        right: true
    }
    margins {
        top: 12
        right: 12
    }
    implicitWidth: pluginText ? 344 : 216
    implicitHeight: 36
    exclusiveZone: 0
    color: "transparent"

    property var prefs: ({})
    property var desktop: ({})
    property bool warning: false
    property string failure: "Connecting…"
    property string pluginText: ""
    property string timeText: Qt.formatTime(new Date(), "hh:mm")

    function updateFromLine(line: string): void {
        if (!line.trim())
            return;
        try {
            const event = JSON.parse(line);
            if (!event.runtime || !event.values)
                throw new Error("Missing fields");
            desktop = event.runtime;
            prefs = event.values;
            warning = !!event.error || !!event.pluginError;
            pluginText = (event.plugins || []).map(widget => widget.text).join("   ·   ");
            failure = "";
        } catch (error) {
            failure = "Invalid Luma data";
        }
    }

    Process {
        running: true
        command: ["luma", "--watch"]
        stdout: SplitParser {
            onRead: data => root.updateFromLine(data)
        }
        onExited: root.failure = "Luma disconnected"
        onRunningChanged: if (!running)
            root.failure = "Luma unavailable"
    }

    // Only the clock needs local time updates. All Luma data is event-driven.
    Timer {
        interval: 1000
        repeat: true
        triggeredOnStart: true
        running: root.prefs.widget === "clock"
        onTriggered: root.timeText = Qt.formatTime(new Date(), "hh:mm")
    }
    Rectangle {
        anchors.fill: parent
        color: hit.containsMouse ? "#ffffff" : "#f5f8fbff"
        radius: Math.min(root.prefs.radius ?? 14, height / 2)
        border.color: root.warning ? "#d97706" : (root.prefs.accent || "#276EF1")
        Behavior on radius {
            enabled: root.prefs.animations ?? true
            NumberAnimation {
                duration: root.prefs.duration ?? 220
            }
        }
        Rectangle {
            x: 12
            anchors.verticalCenter: parent.verticalCenter
            width: 8
            height: 8
            radius: 4
            color: parent.border.color
        }
        Text {
            anchors.centerIn: parent
            width: parent.width - 56
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            color: "#1d3153"
            font.pixelSize: 13
            font.weight: Font.DemiBold
            textFormat: Text.PlainText
            text: {
                if (hit.containsMouse)
                    return "Click to exit";
                if (root.failure)
                    return root.failure;
                if (root.pluginText)
                    return root.pluginText;
                if (root.prefs.widget === "clock")
                    return root.timeText;
                const d = root.desktop;
                if (!d.connected)
                    return "Luma  ·  Preview";
                if (root.prefs.widget === "system")
                    return d.monitors + " screens  ·  " + d.windows + " windows";
                return "Workspace " + (d.workspace || "–") + "  ·  " + d.windows + " windows";
            }
        }
        Text {
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            text: "×"
            font.pixelSize: 18
            color: "#526584"
        }
        MouseArea {
            id: hit
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: Qt.quit()
        }
    }
}
