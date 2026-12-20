pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: page
    spacing: 12
    readonly property var catalog: desk.layoutCatalog()
    property var codes: Array.from(desk.inputLayouts)
    readonly property var choices: Object.keys(catalog).filter(k =>
        !codes.includes(k) && (catalog[k] + " " + k).toLowerCase().includes(search.text.trim().toLowerCase()))
        .sort((a,b) => catalog[a].localeCompare(catalog[b]))
    function edit(index, direction) {
        const next = codes.slice()
        const code = next.splice(index, 1)[0]
        if (direction) next.splice(index + direction, 0, code)
        codes = next
        result.text = ""
    }
    component Note: Text {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        color: Theme.text
        font.pixelSize: Theme.px(14)
        textFormat: Text.PlainText
    }
    Note { text: "Keyboard layouts"; font.bold: true; font.pixelSize: Theme.px(19) }
    Note { text: "The first layout is the default. Switch with Alt+Shift or Super+Space. Choose up to four layouts." }
    Repeater {
        model: page.codes
        delegate: RowLayout {
            id: row
            required property int index
            required property string modelData
            Layout.fillWidth: true
            Note { text: (row.index + 1) + ". " + page.catalog[row.modelData] + "  (" + row.modelData + ")" }
            Button { text: "↑"; Accessible.name: "Move up"; enabled: row.index > 0; onClicked: page.edit(row.index,-1) }
            Button { text: "↓"; Accessible.name: "Move down"; enabled: row.index + 1 < page.codes.length; onClicked: page.edit(row.index,1) }
            Button { text: "×"; Accessible.name: "Remove"; enabled: page.codes.length > 1; onClicked: page.edit(row.index,0) }
        }
    }
    TextField { id: search; Layout.fillWidth: true; placeholderText: "Find a language or layout code" }
    RowLayout {
        Layout.fillWidth: true
        ComboBox {
            id: picker
            Layout.fillWidth: true
            model: page.choices.map(k => page.catalog[k] + " (" + k + ")")
            onCountChanged: currentIndex = count ? 0 : -1
            Accessible.name: "Available layouts"
        }
        Button {
            text: "Add"
            enabled: picker.currentIndex >= 0 && page.codes.length < 4 && page.choices.length > 0
            onClicked: {
                page.codes = page.codes.concat([page.choices[picker.currentIndex]])
                search.clear()
                result.text = ""
            }
        }
    }
    RowLayout {
        Button {
            text: "Apply"
            onClicked: result.text = desk.saveLayouts(page.codes) ? "Keyboard preferences saved." : "Could not save layouts."
        }
        Button { text: "Reset"; onClicked: { page.codes = ["us","ir"]; result.text = "Press Apply to save defaults." } }
    }
    Note { id: result }
}
