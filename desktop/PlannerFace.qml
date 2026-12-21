pragma ComponentBehavior: Bound
import QtQuick

// Desktop checkbox actions use original list indices even after sorting.
Item {
    id: face
    required property var spec
    signal taskToggled(int row)
    required property color accent
    required property color bright
    property bool preview: false
    implicitWidth: 288
    implicitHeight: 150

    readonly property string kind: spec?.kind || ""
    readonly property bool water: spec?.faceId==="water_reminder"
    readonly property var provider: typeof widgetData !== "undefined" ? widgetData : null
    Loader {
        active: face.water
        anchors.fill: parent
        sourceComponent: WaterTracker { provider: face.provider; preview: face.preview; bright: face.bright }
    }
    Timer {
        running: !face.preview && face.visible && face.agenda && !!face.provider
        triggeredOnStart: true
        repeat: true
        interval: 30000
        onTriggered: face.provider.refreshCalendar(false)
    }
    readonly property bool clear: spec?.style === 2 && !Theme.contrast
    property double now: Date.now()
    readonly property double until: spec?.until ?? 0
    readonly property int duration: spec?.duration || 1500
    readonly property int remaining: until ? Math.max(0, Math.ceil((until-now)/1000))
                                           : spec?.seconds ?? duration
    readonly property var tasks: Array.from(spec?.tasks || []).map((task,i) => ({title:task.title,done:task.done,slot:i}))
    readonly property var openTasks: tasks.filter(t => !t.done)
    readonly property var events: Array.from(spec?.events || [])
        .concat(agenda && !preview ? Array.from(provider?.onlineEvents || []) : [])
        .filter(e => e.allDay ? new Date(e.at).toDateString()===new Date(now).toDateString() || e.at>now
                              : e.at >= Math.floor(now/60000)*60000)
        .filter(e => face.spec.faceId !== "calendar_upcoming_3days" || e.at < now+3*86400000)
        .sort((a,b) => a.at-b.at)
    readonly property bool agenda: kind === "events"
    readonly property var rows: agenda ? events.slice(0,spec.faceId==="calendar_next_event" ? 1:2)
        : openTasks.concat(tasks.filter(t => t.done)).slice(0,3)
    onVisibleChanged: if (visible) now = Date.now()
    onUntilChanged: now = Date.now()
    Timer {
        running: !face.water && face.visible && (face.agenda || (face.kind === "timer" && face.until > face.now))
        interval: face.agenda ? 15000 : 1000
        repeat: true
        onTriggered: face.now = Date.now()
    }
    component Ink: QuickLabel {
        font.pixelSize: 14
        style: face.clear ? Text.Outline : Text.Normal
        styleColor: "#99010309"
    }
    Ink {
        visible: !face.water
        x: 18; y: 13; height: 20
        text: face.agenda ? "UPCOMING" : face.kind === "todo" ? "TO DO" : "TIMER"
        font.pixelSize: 11
        font.weight: Font.DemiBold
        font.letterSpacing: 1.6
        color: face.bright
    }
    Ink {
        visible: !face.water
        anchors.right: parent.right
        anchors.rightMargin: 18
        y: 13; height: 20
        color: Theme.muted
        font.pixelSize: 12
        text: face.agenda ? Qt.formatDate(new Date(face.now),"ddd, d MMM")
              : face.kind === "todo" ? face.openTasks.length + " left"
              : !face.remaining ? "Time’s up" : face.until ? "Running"
              : face.remaining < face.duration ? "Paused" : "Ready"
    }
    Ink {
        visible: face.kind !== "timer" && !face.rows.length
        x: 18; y: 55; height: 60; width: parent.width-36
        text: face.agenda ? "No upcoming events" : "No tasks yet"
        color: Theme.muted
        font.pixelSize: 17
    }
    Repeater {
        model: face.rows
        Item {
            id: row
            required property int index
            required property var modelData
            readonly property date when: new Date(modelData.at || 0)
            x: 18
            width: parent.width-36
            height: face.agenda ? 48 : 33
            y: 38 + height*index
            Rectangle {
                visible: face.agenda
                width: 3; height: 34; radius: 2; y: 7
                color: face.bright; opacity: row.index ? .52 : 1
            }
            Ink {
                visible: face.agenda
                x: 13; y: 3
                width: parent.width-14; height: 19
                color: face.bright
                font.pixelSize: 12
                text: row.modelData.allDay ? Qt.formatDate(row.when,"ddd d MMM")+"   All day" : Qt.formatDateTime(row.when, Theme.options.clock12 ? "ddd d MMM   h:mm AP" : "ddd d MMM   hh:mm")
            }
            Rectangle {
                visible: !face.agenda
                y: 8; width: 17; height: width; radius: 5
                color: row.modelData.done ? face.bright : "transparent"
                border.color: face.bright
                Icon {
                    anchors.centerIn: parent
                    visible: !!row.modelData.done
                    name: "check"; size: 12; color: Theme.base
                }
            }
            MouseArea {
                objectName: "widget-check-" + row.index
                enabled: visible
                visible: !face.preview && face.kind === "todo"
                x: -5; width: 30; height: row.height
                cursorShape: Qt.PointingHandCursor
                Accessible.role: Accessible.CheckBox
                Accessible.name: row.modelData.title
                Accessible.checked: !!row.modelData.done
                Accessible.onPressAction: if (enabled) face.taskToggled(row.modelData.slot)
                onClicked: face.taskToggled(row.modelData.slot)
            }
            Ink {
                x: face.agenda ? 13 : 26
                width: parent.width-x
                y: face.agenda ? 21 : 0
                height: face.agenda ? 22 : 33
                text: row.modelData.title
                color: row.modelData.done ? Theme.muted : Theme.text
                font.strikeout: !!row.modelData.done
                font.weight: Font.Medium
            }
        }
    }
    Rectangle {
        visible: face.kind === "todo"
        x: 18; height: 3; radius: 2; width: parent.width-36; y: 137
        color: Theme.line
        Rectangle {
            height: parent.height; radius: 2
            color: face.bright
            width: face.tasks.length ? parent.width*(1-face.openTasks.length/face.tasks.length) : 0
        }
    }
    Loader {
        active: face.kind === "timer" && !face.water
        anchors.fill: parent
        sourceComponent: Item {
            Item {
                x: 16; y: 43; width: 88; height: 88
                Repeater {
                    model: 40
                    Item {
                        required property int index
                        anchors.fill: parent
                        rotation: index*9
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 1; width: 3; height: 9; radius: 2
                            color: parent.index * face.duration < face.remaining*40 ? face.bright : Theme.line
                        }
                    }
                }
                Icon {
                    anchors.centerIn: parent
                    name: face.remaining ? "clock" : "check"
                    color: face.bright; size: 30
                }
            }
            Ink {
                x: 113; y: 47; width: parent.width-126; height: 58
                text: {
                    const s = face.remaining;
                    const pad = n => String(n).padStart(2,"0");
                    return (s >= 3600 ? pad(Math.floor(s/3600))+":" : "") + pad(Math.floor(s/60)%60)+":"+pad(s%60);
                }
                font.pixelSize: 46
                font.weight: Font.Medium
                font.letterSpacing: -1
                fontSizeMode: Text.Fit
                minimumPixelSize: 20
            }
            Ink {
                x: 116; y: 104; height: 20
                color: Theme.muted
                font.pixelSize: 13
                text: !face.remaining ? "Complete" : face.until ? "Ends " +
                      Qt.formatTime(new Date(face.until),Theme.options.clock12 ? "h:mm AP" : "hh:mm") : "Countdown"
            }
        }
    }
}
