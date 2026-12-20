pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

Column {
    id: picker
    objectName: "appearance-cursorTheme"
    spacing: 9
    readonly property var themes: typeof Theme.store?.cursorThemes === "function" ? Theme.store.cursorThemes() : []
    readonly property string current: Theme.options.cursorTheme || ""
    readonly property var filtered: themes.filter(t => t.name.toLowerCase().includes(search.text.trim().toLowerCase()))
    Row {
        width: parent.width; spacing: 8
        TextField {
            id: search
            width: Math.max(70,parent.width-reset.width-8)
            height: 36; leftPadding: 11
            placeholderText: "Find a cursor theme"
            Accessible.name: placeholderText
            color: Theme.text; placeholderTextColor: Theme.muted
            selectByMouse: true
            background: Rectangle { radius: 7; color: Theme.panel; border.color: search.activeFocus?Theme.tint:Theme.line }
            onTextChanged: choices.offset=0
        }
        QuickButton {
            id: reset
            text: "System default"; framed: true; enabled: !!picker.current
            onClicked: Theme.store.apply({cursorTheme:"",pointerSize:24})
        }
    }
    DesignShelf {
        id: choices
        width: parent.width
        category: "cursor"
        heading: "Cursor themes ("+entries.length+")   ·   "+(picker.current || "System default")
        entries: picker.filtered.map(t => ({name:t.name.replace(/-cursors$/,"").replace(/-/g," "),key:t.name,icon:t.icon}))
        selected: picker.current
        onPick: entry => Theme.store.apply({cursorTheme:entry.key})
    }
    QuickLabel {
        width: parent.width; color: Theme.muted; wrapMode: Text.Wrap; elide: Text.ElideNone
        text: !picker.themes.length ? "No cursor themes detected. Install an Xcursor theme and reopen this page."
            : "Select a set to apply it. Some apps need to reopen to pick up a new pointer."
    }
}
