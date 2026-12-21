pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

// The background layer has no keyboard focus. Use an independent window so
// typing never steals focus from a client while the widget is idle.
DesktopWindow {
    id: editor
    objectName: "desktop-widget-actions"
    required property int slot
    required property var original
    readonly property var spec: WidgetCatalog.resolved(original)
    readonly property string category: WidgetCatalog.family(original.kind)
    readonly property bool isNote: spec.kind === "text"
    readonly property string caption: WidgetCatalog.byKey[original.kind]?.name ||
        WidgetCatalog.entries.find(e => e.kind === original.kind)?.name || "Widget"
    property string problem: ""
    transientParent: null
    visible: false
    title: caption
    iconName: isNote ? "edit" : spec.kind === "todo" ? "check" : "grid"
    minimumWidth: 360
    minimumHeight: 215
    width: Math.min(Screen.width-24, Math.max(456,Theme.px(510)))
    height: Math.min(Screen.height-40, Math.max(minimumHeight, titleHeight + contentsArea.implicitHeight + 44))
    Shortcut { sequence: "Escape"; enabled: editor.active; onActivated: editor.close() }

    function patch(changes) {
        const entries = Array.from(Theme.options.desktopWidgets || [])
        // There are no persistent instance IDs. Do not modify a replacement
        // card when the layout is changed in Settings during an edit.
        if (JSON.stringify(entries[slot]) !== JSON.stringify(original)) {
            problem = "This widget changed. Close this window and open the widget again."
            return false
        }
        entries[slot] = Object.assign({}, original, changes)
        if (!Theme.store?.apply({desktopWidgets:entries})) {
            problem = Theme.store?.error || "Could not save changes."
            return false
        }
        original = Theme.options.desktopWidgets[slot]
        problem = ""
        return true
    }
    function saveNote() {
        if (patch({text:note.text})) close()
    }

    Flickable {
        anchors.fill: parent
        anchors.margins: 18
        clip: true
        contentHeight: contentsArea.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        Column {
            id: contentsArea
            width: parent.width-6
            spacing: 12
            QuickLabel {
                width: parent.width
                visible: !!text
                text: editor.problem
                color: "#ffbe9e"
                wrapMode: Text.Wrap
            }
            TextField {
                id: note
                objectName: "widget-direct-note"
                visible: editor.isNote
                width: parent.width
                height: Math.max(44,Theme.px(40))
                maximumLength: 120
                placeholderText: "Write a note"
                Accessible.name: "Note"
                text: editor.original.text || ""
                color: Theme.text
                placeholderTextColor: Theme.muted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.px(16)
                leftPadding: 12
                rightPadding: 12
                selectByMouse: true
                background: Rectangle {
                    color: Theme.panel; radius: 7
                    border.color: note.activeFocus ? Theme.tint : Theme.line
                }
                onAccepted: editor.saveNote()
            }
            Loader {
                width: parent.width
                active: !editor.isNote
                sourceComponent: ({Capture: captures, Media: music, System: system, Planner: planner,
                                   Feed: feed, Photo: photo, Decor: decoration})[editor.category] || null
            }
            Row {
                anchors.right: parent.right
                spacing: 9
                QuickLabel {
                    text: note.length + " / 120"
                    visible: editor.isNote
                    color: Theme.muted
                    height: end.height
                }
                QuickButton {
                    id: end
                    text: editor.isNote ? "Cancel" : "Done"
                    framed: true
                    onClicked: editor.close()
                }
                QuickButton {
                    objectName: "widget-direct-save"
                    visible: editor.isNote
                    text: "Save"
                    primary: true
                    onClicked: editor.saveNote()
                }
            }
        }
    }
    Component { id: planner; PlannerOptions { spec: WidgetCatalog.plannerSpec(editor.spec); onPatch: changes => editor.patch(changes) } }
    Component { id: system; SystemOptions { spec: editor.spec; onPatch: changes => editor.patch(changes) } }
    Component { id: captures; CaptureOptions { spec: editor.spec } }
    Component { id: music; MediaOptions { spec: editor.spec } }
    Component { id: feed; FeedOptions { spec: editor.spec; onPatch: changes => editor.patch(changes) } }
    Component { id: photo; PhotoOptions { spec: editor.spec; onPatch: changes => editor.patch(changes) } }
    Component { id: decoration; DecorOptions { spec: editor.spec; onPatch: changes => editor.patch(changes) } }
    onVisibleChanged: if (visible && isNote) {
        note.forceActiveFocus()
        note.cursorPosition = note.length
    }
}
