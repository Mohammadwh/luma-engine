pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Column {
    id: options
    required property var spec
    signal patch(var changes)
    readonly property string kind: spec?.kind || ""
    readonly property var choices: ({
        shape: ["Orbit","Bloom","Ripple","Prism","Eclipse","Fan"],
        date: ["Week strip","Date stamp"],
        editorial: ["Classic serif","Italic serif","Modern"],
        japanese: ["Morning","Sunset","Moonlight"],
        day: ["Time elapsed","Time remaining"]
    })[kind] || []
    spacing: 7

    RowLayout {
        width: parent.width
        visible: options.choices.length > 0
        QuickLabel {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: options.kind === "shape" ? "Shape" : options.kind === "day" ? "Show" : "Design"
        }
        PreferenceSelect {
            objectName: "widget-decor-variant"
            Accessible.name: "Widget design"
            Layout.preferredWidth: Math.min(options.width * .66,250)
            model: options.choices
            currentIndex: (options.spec?.variant ?? 0) % Math.max(1,count)
            onActivated: index => options.patch({variant:index})
        }
    }

    TextField {
        id: custom
        objectName: "widget-decor-text"
        visible: options.kind === "japanese" || options.kind === "editorial"
        Accessible.name: options.kind === "japanese" ? "Custom lettering" : "Headline"
        width: parent.width
        height: 39
        maximumLength: 120
        placeholderText: options.kind === "japanese" ? "Custom lettering or leave blank for the scene title"
                                                     : "Custom headline or leave blank for the weekday"
        text: options.spec?.text || ""
        color: Theme.text
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        placeholderTextColor: Theme.muted
        leftPadding: 12
        rightPadding: 12
        selectByMouse: true
        background: Rectangle {
            color: Theme.panel
            radius: 6
            border.color: custom.activeFocus ? Theme.tint : Theme.line
        }
        onEditingFinished: {
            if (visible && options.spec && text !== options.spec.text)
                options.patch({text:text.trim()});
        }
    }
}
