pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Column {
    id: page
    spacing: 9
    readonly property var catalog: desk.layoutCatalog()
    property var codes: Array.from(desk.inputLayouts)
    readonly property var choices: Object.keys(catalog).filter(k =>
        !codes.includes(k) && (catalog[k] + " " + k).toLowerCase().includes(search.text.trim().toLowerCase()))
        .sort((a,b) => catalog[a].localeCompare(catalog[b]))
    function edit(index, direction) {
        if (index < 0 || index >= codes.length || index + direction < 0 || index + direction >= codes.length || (!direction && codes.length === 1)) return
        const next = codes.slice()
        const code = next.splice(index, 1)[0]
        if (direction) next.splice(index + direction, 0, code)
        codes = next
        result.text = ""
    }
    component Card: Rectangle {
        default property alias contents: body.data
        width: page.width
        implicitHeight: body.implicitHeight + 22
        radius: Math.min(Theme.radius, 8)
        color: "#0cffffff"
        border.color: Theme.line
        Column {
            id: body
            x: 13; y: 11
            width: Math.max(1, parent.width - 26)
            spacing: 9
        }
    }
    component Heading: QuickLabel {
        font.weight: Font.DemiBold
        font.pixelSize: Theme.px(15)
    }
    component Caption: QuickLabel {
        width: parent.width
        wrapMode: Text.Wrap
        elide: Text.ElideNone
        color: Theme.muted
        font.pixelSize: Theme.px(13)
    }
    Card {
        RowLayout {
            width: parent.width
            spacing: 9
            Icon { name: "keyboard"; color: Theme.tint; size: 20 }
            Heading { text: "Keyboard layouts"; Layout.fillWidth: true }
            QuickLabel { text: page.codes.length + " / 4"; color: Theme.muted }
        }
        Caption { text: "The first layout is the default. Switch layouts with Alt+Shift or Super+Space." }
        Repeater {
            model: page.codes
            delegate: Column {
                id: row
                required property int index
                required property string modelData
                readonly property string title: page.catalog[modelData] || modelData
                width: parent.width
                spacing: 9
                Rectangle { width: parent.width; height: 1; color: Theme.line }
                RowLayout {
                    width: parent.width
                    spacing: 4
                    Rectangle {
                        visible: row.width > 320
                        implicitWidth: Math.max(38, code.implicitWidth + 14)
                        implicitHeight: Math.max(27, code.implicitHeight + 8)
                        radius: 5
                        color: row.index === 0 ? Theme.selection : Theme.hover
                        Layout.rightMargin: 7
                        QuickLabel {
                            id: code
                            anchors.centerIn: parent
                            font.pixelSize: Theme.px(12)
                            font.weight: Font.DemiBold
                            text: row.modelData.toUpperCase()
                        }
                    }
                    Column {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Layout.preferredWidth: 1
                        spacing: 2
                        QuickLabel {
                            width: parent.width
                            text: row.title
                            wrapMode: Text.Wrap
                            elide: Text.ElideNone
                        }
                        Caption { visible: row.index === 0; text: "Default"; color: Theme.tint }
                    }
                    QuickButton {
                        glyph: "arrow-up"; text: "Move " + row.title + " up"
                        enabled: row.index > 0
                        onClicked: page.edit(row.index,-1)
                    }
                    QuickButton {
                        glyph: "arrow-down"; text: "Move " + row.title + " down"
                        enabled: row.index + 1 < page.codes.length
                        onClicked: page.edit(row.index,1)
                    }
                    QuickButton {
                        glyph: "trash"; text: "Remove " + row.title
                        enabled: page.codes.length > 1
                        onClicked: page.edit(row.index,0)
                    }
                }
            }
        }
    }
    Card {
        RowLayout {
            width: parent.width
            Heading { text: "Smart Language"; Layout.fillWidth: true }
            QuickButton {
                objectName: "language-smart"
                readonly property bool active: Theme.options.smartLanguage ?? true
                text: active ? "On" : "Off"
                primary: active
                framed: !active
                Accessible.name: "Remember the keyboard layout for each app"
                Accessible.checked: active
                onClicked: Theme.store.apply({smartLanguage: !active})
            }
        }
        Caption { text: "Remember the last keyboard layout for each app until sign-out. Changing the layout list clears these choices." }
        Rectangle { width: parent.width; height: 1; color: Theme.line }
        Heading { width: parent.width; text: "Fix a keyboard mix-up" }
        Caption { text: "Select text and press Win+Ctrl+K to switch between English and Persian characters. The corrected text replaces your clipboard. For apps without selection support, copy the text and right-click it in Win+V." }
    }
    Card {
        Heading { width: parent.width; text: "Add a layout" }
        TextField {
            id: search
            objectName: "layout-search"
            width: parent.width
            height: Math.max(38, implicitHeight)
            color: Theme.text
            font.family: Theme.fontFamily
            font.pixelSize: Theme.px(14)
            selectionColor: Theme.selection
            selectedTextColor: Theme.text
            placeholderText: "Find a language or layout code"
            placeholderTextColor: Theme.muted
            Accessible.name: placeholderText
            leftPadding: 36
            rightPadding: 36
            background: Rectangle {
                radius: 6; color: Theme.base
                border.color: search.activeFocus ? Theme.tint : Theme.line
            }
            Icon { x: 11; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 16; color: Theme.muted }
            QuickButton {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                visible: search.text.length > 0
                glyph: "x"; text: "Clear search"; iconSize: 15
                onClicked: { search.clear(); search.forceActiveFocus() }
            }
        }
        RowLayout {
            width: parent.width
            spacing: 8
            PreferenceSelect {
                id: picker
                objectName: "layout-picker"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                model: page.choices.map(k => page.catalog[k] + " (" + k + ")")
                onModelChanged: currentIndex = model.length ? 0 : -1
                enabled: count > 0
                displayText: count ? currentText : "No matching layouts"
                Accessible.name: "Available layouts"
            }
            QuickButton {
                objectName: "layout-add"
                text: "Add"; framed: true
                enabled: page.codes.length < 4 && picker.currentIndex >= 0 && picker.currentIndex < page.choices.length
                onClicked: {
                    page.codes = page.codes.concat([page.choices[picker.currentIndex]])
                    search.clear()
                    result.text = ""
                }
            }
        }
        Caption { visible: page.codes.length >= 4; text: "Remove a layout to add another." }
    }
    RowLayout {
        spacing: 8
        QuickButton {
            objectName: "layout-apply"
            text: "Apply"; primary: true
            onClicked: result.text = desk.saveLayouts(page.codes) ? "Keyboard preferences saved." : "Could not save layouts."
        }
        QuickButton {
            objectName: "layout-reset"
            text: "Reset"; framed: true
            onClicked: { page.codes = ["us","ir"]; search.clear(); result.text = "Press Apply to save defaults." }
        }
    }
    Caption { id: result; visible: text.length > 0; color: Theme.tint }
}
