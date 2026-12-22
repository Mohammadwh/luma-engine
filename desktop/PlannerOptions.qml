pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Column {
    id: editor
    required property var spec
    signal patch(var changes)
    spacing: 7
    readonly property string kind: spec?.kind || ""
    readonly property var provider: typeof widgetData !== "undefined" ? widgetData : null
    readonly property bool water: spec?.faceId==="water_reminder"
    readonly property bool agenda: kind === "events"
    readonly property bool countdown: kind === "timer"
    readonly property var entries: Array.from((agenda ? spec?.events : spec?.tasks) || [])
    readonly property double until: spec?.until ?? 0
    readonly property int duration: spec?.duration || 1500
    property double now: Date.now()
    readonly property bool running: countdown && until > now
    property string error: ""

    function pad(n) { return String(n).padStart(2,"0"); }
    function durationString(seconds) {
        return pad(Math.floor(seconds/3600))+":"+pad(Math.floor(seconds/60)%60)+":"+pad(seconds%60);
    }
    function parseDuration(text) {
        const parts = /^(?:(\d{1,2}):)?(\d{1,2}):(\d{2})$/.exec(text.trim());
        if (!parts || Number(parts[2]) > 59 || Number(parts[3]) > 59) return 0;
        const seconds = Number(parts[1] || 0)*3600 + Number(parts[2])*60 + Number(parts[3]);
        return seconds <= 86400 ? seconds : 0;
    }
    function parseDateTime(text) {
        const fields = /^(\d{4})-(\d{2})-(\d{2})\s+(\d{1,2}):(\d{2})$/.exec(text.trim());
        if (!fields) return 0;
        const [year,month,day,hour,minute] = fields.slice(1).map(n => Number(n));
        const date = new Date(year,month-1,day,hour,minute);
        // Reject calendar overflow and local times skipped by a DST change.
        if (date.getFullYear() !== year || date.getMonth() !== month-1 ||
            date.getDate() !== day || date.getHours() !== hour || date.getMinutes() !== minute) return 0;
        return date.getTime();
    }
    function toggleTimer() {
        now = Date.now();
        if (running) {
            patch({until:0, seconds:Math.ceil((until-now)/1000)});
            return;
        }
        const total = parseDuration(lengthInput.text);
        if (!total) { error = "Enter a duration from 00:00:01 to 24:00:00."; return; }
        const seconds = total === duration && !until && spec.seconds ? spec.seconds : total;
        error = "";
        patch({duration:total,seconds:seconds,until:now+seconds*1000});
    }
    function saveList(items) {
        if (agenda) patch({events:items.sort((a,b) => a.at-b.at)});
        else patch({tasks:items});
    }
    function addEntry() {
        const title = titleInput.text.trim();
        if (!title || entries.length >= 12) return;
        const at = agenda ? parseDateTime(dateInput.text) : 0;
        if (agenda && at <= Date.now()) {
            error = "Use a future local time in YYYY-MM-DD HH:MM format.";
            return;
        }
        error = "";
        saveList(entries.concat([agenda ? {title:title,at:at} : {title:title,done:false}]));
        titleInput.clear();
    }
    function changeEntry(index, remove) {
        const next = entries.slice();
        if (remove) next.splice(index,1);
        else next[index] = {title:next[index].title,done:!next[index].done};
        saveList(next);
    }
    onWaterChanged: error=""
    onKindChanged: {
        error = "";
        titleInput.clear();
    }
    onUntilChanged: now = Date.now()
    Timer {
        repeat: true; interval: 1000
        running: editor.visible && editor.running && !editor.water
        onTriggered: editor.now = Date.now()
    }

    component EntryField: TextField {
        color: Theme.text
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        placeholderTextColor: Theme.muted
        leftPadding: 10
        rightPadding: 10
        selectByMouse: true
        background: Rectangle {
            radius: 6
            color: Theme.panel
            border.color: parent.activeFocus ? Theme.tint : Theme.line
        }
        Layout.fillWidth: true
        Layout.preferredHeight: 36
        Layout.minimumWidth: 50
    }
    Column {
        visible: editor.water && !!editor.provider
        width: parent.width; spacing: 7
        RowLayout {
            width: parent.width
            QuickLabel {
                Layout.fillWidth: true
                text: (editor.provider?.water?.count ?? 0) + " / " + (editor.provider?.water?.goal || 8) + " glasses"
                font.weight: Font.DemiBold
            }
            QuickButton {
                objectName: "widget-water-undo"
                text: "Undo"
                framed: true
                enabled: !!editor.provider && (editor.provider.water?.count ?? 0) > 0
                onClicked: editor.provider.updateWater(-1,false)
            }
            QuickButton {
                objectName: "widget-water-log"
                text: "Log glass"
                primary: true
                enabled: !!editor.provider && (editor.provider.water?.count ?? 0) < 99
                onClicked: editor.provider.updateWater(1,false)
            }
        }
        QuickLabel {
            width: parent.width; text: "Daily goal and reminder interval"
            color: Theme.tint
        }
        QuickLabel {
            width: parent.width; wrapMode: Text.Wrap; color: Theme.muted
            text: "One tracker across all monitors. Enter glasses per day and minutes between reminders. Set minutes to 0 to turn notifications off."
        }
        RowLayout {
            width: parent.width
            EntryField {
                id: goal
                text: String(editor.provider?.water?.goal || 8)
                Accessible.name: "Glasses per day"
                validator: IntValidator { bottom: 1; top: 50 }
            }
            EntryField {
                id: every
                text: String(editor.provider?.water?.interval || 0)
                Accessible.name: "Interval in minutes"
                validator: IntValidator { bottom: 0; top: 1440 }
            }
            QuickButton {
                text: "Save"; primary: true
                enabled: goal.acceptableInput && every.acceptableInput
                onClicked: {
                    editor.provider.waterOptions(Number(goal.text),Number(every.text))
                    editor.error="Water reminder preferences saved."
                }
            }
        }
    }
    Column {
        visible: editor.agenda && !!editor.provider
        width: parent.width; spacing: 7
        QuickLabel { width: parent.width; text: "Online calendar"; color: Theme.tint }
        QuickLabel {
            width: parent.width; wrapMode: Text.Wrap; color: Theme.muted
            text: "Subscribe to one HTTPS iCalendar feed. Events refresh every 15 minutes while a calendar is visible. The private URL stays on this device."
        }
        RowLayout {
            width: parent.width
            EntryField {
                id: source
                placeholderText: editor.provider?.calendarEnabled ? "Replace calendar link" : "https://…/calendar.ics"
                Accessible.name: "iCalendar HTTPS link"
                maximumLength: 4096; echoMode: TextInput.Password; passwordMaskDelay: 0
                inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
                onAccepted: subscribe.clicked()
            }
            QuickButton {
                id: subscribe
                text: "Sync"; primary: true
                enabled: !!source.text.trim() || !!editor.provider?.calendarEnabled
                onClicked: {
                    editor.error=""
                    if (!source.text.trim()) editor.provider.refreshCalendar(true)
                    else if (editor.provider.setCalendar(source.text)) source.clear()
                    else editor.error="Use a valid HTTPS calendar link."
                }
            }
        }
        RowLayout {
            width: parent.width
            visible: !!editor.provider?.calendarEnabled
            QuickLabel {
                Layout.fillWidth: true; wrapMode: Text.Wrap
                text: editor.provider?.calendarStatus || "Calendar connected"
                color: Theme.muted
            }
            QuickButton {
                text: "Disconnect"; framed: true
                onClicked: {
                    if (!editor.provider.setCalendar("")) editor.error="Could not remove this subscription."
                    source.clear()
                }
            }
        }
        Repeater {
            model: editor.agenda ? Array.from(editor.provider?.onlineEvents || []).slice(0,6) : []
            QuickLabel {
                required property var modelData
                width: parent.width
                text: Qt.formatDateTime(new Date(modelData.at),modelData.allDay ? "ddd d MMM" : "ddd d MMM hh:mm")+"   ·   "+modelData.title
            }
        }
    }
    QuickLabel {
        width: parent.width
        visible: !editor.water
        font.pixelSize: Theme.px(13)
        color: Theme.muted
        wrapMode: Text.Wrap
        text: editor.countdown ? "Duration in hours, minutes and seconds"
            : editor.agenda ? "Upcoming events  ·  Local time  ·  YYYY-MM-DD HH:MM"
            : "Tasks  ·  " + editor.entries.filter(t => t.done).length + " of " + editor.entries.length + " complete"
    }
    RowLayout {
        width: parent.width
        visible: editor.countdown && !editor.water
        spacing: 6
        EntryField {
            id: lengthInput
            objectName: "widget-timer-length"
            Accessible.name: "Timer duration"
            text: editor.durationString(editor.duration)
            maximumLength: 8
            enabled: !editor.running
            onAccepted: editor.toggleTimer()
            onTextEdited: editor.error = ""
        }
        QuickButton {
            objectName: "widget-timer-toggle"
            primary: true
            text: editor.running ? "Pause" : editor.until ? "Restart"
                : editor.spec?.seconds && editor.spec.seconds < editor.duration &&
                  editor.parseDuration(lengthInput.text) === editor.duration ? "Resume" : "Start"
            onClicked: editor.toggleTimer()
        }
        QuickButton {
            objectName: "widget-timer-reset"
            text: "Reset"
            framed: true
            onClicked: {
                editor.error = "";
                lengthInput.text = Qt.binding(() => editor.durationString(editor.duration));
                editor.patch({until:0,seconds:editor.duration});
            }
        }
    }
    GridLayout {
        visible: !editor.countdown && editor.entries.length < 12
        width: parent.width
        columns: editor.agenda && width >= Theme.px(550) ? 3 : 2
        columnSpacing: 7
        rowSpacing: 6
        EntryField {
            id: titleInput
            objectName: "widget-planner-title"
            placeholderText: editor.agenda ? "Event title" : "New task"
            Accessible.name: placeholderText
            maximumLength: 100
            Layout.columnSpan: editor.agenda && parent.columns === 2 ? 2 : 1
            onAccepted: editor.addEntry()
        }
        EntryField {
            id: dateInput
            objectName: "widget-event-date"
            visible: editor.agenda
            Accessible.name: "Local event date and time"
            placeholderText: "YYYY-MM-DD HH:MM"
            text: Qt.formatDateTime(new Date(Date.now()+3600000),"yyyy-MM-dd HH:mm")
            maximumLength: 16
            Layout.preferredWidth: Theme.px(182)
            Layout.maximumWidth: Theme.px(210)
            onTextEdited: editor.error = ""
            onAccepted: editor.addEntry()
        }
        QuickButton {
            objectName: "widget-planner-add"
            text: "Add"
            enabled: titleInput.text.trim().length > 0
            primary: true
            onClicked: editor.addEntry()
        }
    }
    QuickLabel {
        width: parent.width
        visible: !!text
        text: editor.error || (!editor.countdown && editor.entries.length >= 12 ? "Remove an entry to add another." : "")
        color: Theme.tint
        wrapMode: Text.Wrap
    }
    Repeater {
        model: editor.countdown ? [] : editor.entries
        RowLayout {
            id: row
            required property int index
            required property var modelData
            width: editor.width
            spacing: 7
            QuickButton {
                objectName: "widget-task-toggle-" + row.index
                visible: !editor.agenda
                text: "Complete " + row.modelData.title
                Accessible.checkable: true
                Accessible.checked: !!row.modelData.done
                glyph: row.modelData.done ? "check" : "square"
                primary: !!row.modelData.done
                framed: true
                onClicked: editor.changeEntry(row.index,false)
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 40
                spacing: 2
                EntryField {
                    id: rowTitle
                    objectName: "widget-task-title-" + row.index
                    Accessible.name: editor.agenda ? "Event title" : "Task title"
                    maximumLength: 100
                    font.strikeout: !!row.modelData.done
                    color: row.modelData.done ? Theme.muted : Theme.text
                    text: row.modelData.title
                    onEditingFinished: {
                        const title = text.trim()
                        if (!title) { text = row.modelData.title; return }
                        if (title === row.modelData.title || row.index < 0) return
                        const next = editor.entries.slice()
                        if (next[row.index]?.title !== row.modelData.title) return
                        next[row.index] = Object.assign({}, next[row.index], {title:title})
                        editor.saveList(next)
                    }
                }
                QuickLabel {
                    visible: editor.agenda
                    Layout.fillWidth: true
                    font.pixelSize: Theme.px(12)
                    color: Theme.muted
                    text: editor.agenda ? Qt.formatDateTime(new Date(row.modelData.at),"ddd, d MMM yyyy   HH:mm") : ""
                }
            }
            QuickButton {
                objectName: "widget-planner-delete-" + row.index
                text: "Remove " + row.modelData.title
                glyph: "trash"
                onClicked: editor.changeEntry(row.index,true)
            }
        }
    }
}
