pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: row
    required property var field
    readonly property string key: field.key
    readonly property var current: Theme.options[key]
    readonly property bool narrow: width < 425
    readonly property bool stacked: narrow && field.kind !== "toggle"
    readonly property bool changed: current !== Theme.store.defaults[key]
    readonly property var fontNames: field.kind === "font" && typeof lumaFonts !== "undefined" ? ["System default"].concat(Array.from(lumaFonts.families)) : ["System default"]
    readonly property color paint: {
        if (current) return current;
        if (key === "baseColor") return Theme.base;
        if (key === "panelColor") return Theme.panel;
        if (key === "barColor") return Theme.barColor;
        return Theme.accent;
    }
    signal editColor(string setting, string label, color value)
    function change(value) {
        if (current !== value) {
            const patch = {};
            patch[key] = value;
            if (key === "barAppearance" && value) {
                patch.barColor = "";
                patch.barInk = "";
                patch.barPillColor = "";
                patch.barActiveColor = "";
            }
            Theme.store.apply(patch);
        }
    }
    function reset() { Theme.store.resetKeys([key]); }

    objectName: "row-" + key
    height: stacked ? 82 : 56
    radius: 8
    color: hit.hovered ? Theme.hover : Theme.light ? "#90ffffff" : "#0cffffff"
    border.color: Theme.line
    HoverHandler { id: hit }
    MouseArea {
        anchors.fill: parent
        enabled: row.field.kind === "toggle"
        onClicked: row.change(!row.current)
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: event => menu.showAt(row, event.position.x, event.position.y, [
            ["restore", "Reset this setting", () => row.reset(), "", row.changed],
            ["copy", "Copy setting name", () => appActions.copyText(row.key)]
        ])
    }
    AppMenu { id: menu }
    Text {
        x: 15
        y: row.stacked ? 6 : 0
        width: (row.stacked ? undo.x : input.x) - 23
        height: row.stacked ? 28 : parent.height
        text: row.field.label
        textFormat: Text.PlainText
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        color: Theme.text
    }
    AbstractButton {
        id: undo
        objectName: "reset-" + row.key
        visible: row.changed
        x: parent.width - width - 7
        y: row.stacked ? 4 : (parent.height - height) / 2
        width: 30
        height: 30
        text: "Reset " + row.field.label
        Accessible.name: text
        hoverEnabled: true
        ToolTip.visible: hovered
        ToolTip.text: text
        onClicked: row.reset()
        background: Rectangle {
            color: undo.hovered ? Theme.hover : "transparent"
            border.color: undo.visualFocus ? Theme.tint : "transparent"
            radius: 6
        }
        contentItem: Item {
            Icon { anchors.centerIn: parent; size: 16; name: "refresh-cw"; color: Theme.muted }
        }
    }
    Loader {
        id: input
        x: row.stacked ? 14 : undo.x - width - 8
        y: row.stacked ? 36 : (row.height - height) / 2
        width: row.stacked ? row.width - 28 : row.field.kind === "toggle" ? 42 :
            row.field.kind === "color" ? 130 : Math.min(305, Math.round(row.width * .43))
        height: 34
        sourceComponent: {
            switch (row.field.kind) {
            case "toggle": return flag;
            case "slider": return adjust;
            case "choice": case "font": return choose;
            case "color": return colorPick;
            default: return null;
            }
        }
    }

    Component {
        id: flag
        AbstractButton {
            id: sw
            objectName: "appearance-" + row.key
            Accessible.role: Accessible.CheckBox
            Accessible.name: row.field.label
            Accessible.checked: !!row.current
            onClicked: row.change(!row.current)
            background: Item {
                Rectangle {
                    anchors.centerIn: parent
                    width: 41; height: 22; radius: 11
                    color: row.current ? (Theme.light ? Theme.tint : Theme.selection) : Theme.base
                    border.color: sw.visualFocus ? Theme.text : row.current ? Theme.tint : Theme.muted
                    Rectangle {
                        x: row.current ? 23 : 4
                        y: 4; height: 14; width: 14; radius: 7
                        color: row.current ? (Theme.light ? Theme.tintInk : "#ffffff") : Theme.muted
                        Behavior on x { NumberAnimation { duration: Theme.ms(105) } }
                    }
                }
            }
        }
    }
    Component {
        id: choose
        PreferenceSelect {
            id: chooser
            objectName: "appearance-" + row.key
            Accessible.name: row.field.label
            readonly property bool isFont: row.field.kind === "font"
            model: isFont ? row.fontNames : row.field.items
            currentIndex: isFont ? Math.max(0, row.fontNames.indexOf(row.current)) : Number(row.current)
            onActivated: index => row.change(isFont ? (index ? row.fontNames[index] : "") : row.field.binary ? !!index : index)
        }
    }
    Component {
        id: colorPick
        AbstractButton {
            id: colorBtn
            objectName: "appearance-" + row.key
            Accessible.name: row.field.label
            hoverEnabled: true
            onClicked: row.editColor(row.key, row.field.label, row.paint)
            background: Rectangle {
                color: colorBtn.hovered ? Theme.hover : "#10ffffff"
                radius: 6
                border.color: colorBtn.visualFocus ? Theme.tint : Theme.line
            }
            contentItem: RowLayout {
                spacing: 8
                Rectangle {
                    Layout.leftMargin: 10
                    width: 18; height: 18; radius: 5
                    color: row.paint; border.color: Qt.alpha(Theme.text,.35)
                }
                Text {
                    text: row.current ? row.paint.toString().toUpperCase() : "Automatic"
                    color: Theme.text
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.px(13)
                }
            }
        }
    }
    Component {
        id: adjust
        RowLayout {
            spacing: 9
            Slider {
                id: level
                Layout.fillWidth: true
                Layout.minimumWidth: 48
                objectName: "appearance-" + row.key
                Accessible.name: row.field.label
                from: row.field.low
                to: row.field.high
                stepSize: row.key === "hoverDelay" ? 10 : 1
                snapMode: Slider.SnapAlways
                value: row.current
                onMoved: if (!pressed) row.change(Math.round(value))
                onPressedChanged: if (!pressed && row.current !== undefined) row.change(Math.round(value))
                background: Rectangle {
                    x: level.leftPadding
                    y: (level.height - height) / 2
                    width: level.availableWidth
                    height: 5; radius: 3
                    color: Qt.alpha(Theme.text,.27)
                    Rectangle {
                        width: level.visualPosition * parent.width
                        height: parent.height
                        color: Theme.tint
                        radius: 3
                    }
                }
                handle: Rectangle {
                    x: level.leftPadding + level.visualPosition * (level.availableWidth - width)
                    y: (level.height - height) / 2
                    implicitWidth: 19; implicitHeight: 19; radius: 10
                    color: "#fff"
                    border.color: level.visualFocus ? Theme.tint : "#aaa8bd"
                    Rectangle {
                        anchors.centerIn: parent
                        height: level.pressed ? 8 : 11
                        width: height; radius: 6; color: Theme.light ? Theme.tint : Theme.selection
                    }
                }
            }
            Text {
                Layout.preferredWidth: Theme.px(63)
                horizontalAlignment: Text.AlignRight
                text: Math.round(level.value) + row.field.unit
                font.family: Theme.fontFamily
                font.pixelSize: Theme.px(13)
                color: Theme.muted
            }
        }
    }
}
