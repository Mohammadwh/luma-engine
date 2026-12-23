pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: picker
    objectName: "accent-dialog"
    property color selectedColor: Theme.accent
    property color draft: Theme.accent
    property real saturation: 0
    property real brightness: 0
    readonly property bool valid: isHex(hex.text)
    readonly property bool compact: height < 390 || width < 360
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(414, parent ? parent.width - 20 : 414)
    height: Math.min(424, parent ? parent.height - 20 : 424)
    padding: compact ? 14 : 21
    title: "Choose an accent color"
    header: null
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    background: Rectangle {
        radius: Math.min(12, Theme.radius)
        color: Theme.panel
        border.color: Theme.rim
    }

    function isHex(value: string): bool {
        return /^#?[0-9a-fA-F]{6}$/.test(value);
    }

    function readColor(c: color) {
        draft = c;
        // Preserve the last hue when the user enters black, white or gray.
        if (c.hsvHue >= 0)
            hue.value = c.hsvHue * 360;
        saturation = c.hsvSaturation;
        brightness = c.hsvValue;
    }

    function updateColor(s: real, v: real) {
        saturation = Math.max(0, Math.min(1, s));
        brightness = Math.max(0, Math.min(1, v));
        draft = Qt.hsva(hue.value / 360, saturation, brightness, 1);
        hex.text = draft.toString().toUpperCase();
    }

    function confirm() {
        if (!valid)
            return;
        selectedColor = draft;
        accept();
    }

    onAboutToShow: {
        readColor(selectedColor);
        hex.text = draft.toString().toUpperCase();
    }
    onOpened: {
        hex.forceActiveFocus();
        hex.selectAll();
    }

    component Label: Text {
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(13)
        color: Theme.muted
        textFormat: Text.PlainText
    }
    component Swatch: ColumnLayout {
        required property string caption
        required property color sample
        spacing: 5
        Layout.fillWidth: true
        Label {
            text: parent.caption
        }
        Rectangle {
            Layout.fillWidth: true
            implicitWidth: 60
            implicitHeight: 33
            color: parent.sample
            radius: Math.min(6, Theme.radius)
            border.color: "#55ffffff"
        }
    }
    component Action: AbstractButton {
        id: button
        property bool primary: false
        implicitWidth: picker.compact ? 85 : 99
        implicitHeight: 34
        hoverEnabled: true
        opacity: enabled ? 1 : .45
        Accessible.name: text
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()
        background: Rectangle {
            radius: Math.min(6, Theme.radius)
            color: button.primary ? button.hovered ? Qt.lighter(Theme.tint, 1.1) : Theme.tint : button.hovered ? Theme.hover : "#12ffffff"
            opacity: button.down ? .75 : 1
            border.color: button.visualFocus ? Theme.text : button.primary ? "transparent" : Theme.rim
            border.width: button.visualFocus ? 2 : 1
        }
        contentItem: Label {
            text: button.text
            font.weight: Font.Medium
            color: button.primary ? Theme.tintInk : Theme.panelText
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }
    component Marker: Rectangle {
        width: 16
        height: width
        radius: width / 2
        color: "transparent"
        border.width: 2
        border.color: "white"
        Rectangle {
            anchors.fill: parent
            anchors.margins: -1
            radius: width / 2
            color: "transparent"
            border.color: "#99000000"
        }
    }

    contentItem: ColumnLayout {
        spacing: picker.compact ? 9 : 14
        Label {
            text: picker.title
            color: Theme.text
            font.pixelSize: Theme.px(18)
            font.weight: Font.DemiBold
        }
        Rectangle {
            id: field
            objectName: "accent-field"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.topMargin: 3
            activeFocusOnTab: true
            radius: Math.min(7, Theme.radius)
            Accessible.role: Accessible.Slider
            Accessible.name: "Saturation and brightness"
            Accessible.description: "Use Left and Right for saturation, Up and Down for brightness. " + Math.round(picker.saturation * 100) + "% saturation, " + Math.round(picker.brightness * 100) + "% brightness"
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop {
                    position: 0
                    color: "white"
                }
                GradientStop {
                    position: 1
                    color: Qt.hsva(hue.value / 360, 1, 1, 1)
                }
            }
            Rectangle {
                anchors.fill: parent
                radius: field.radius
                gradient: Gradient {
                    GradientStop {
                        position: 0
                        color: "#00000000"
                    }
                    GradientStop {
                        position: 1
                        color: "black"
                    }
                }
            }
            Rectangle {
                anchors.fill: parent
                anchors.margins: -3
                radius: field.radius + 3
                color: "transparent"
                border.color: Theme.tint
                visible: field.activeFocus
            }
            Marker {
                x: picker.saturation * field.width - width / 2
                y: (1 - picker.brightness) * field.height - height / 2
                color: picker.draft
            }
            MouseArea {
                anchors.fill: parent
                preventStealing: true
                cursorShape: Qt.CrossCursor
                onPressed: event => {
                    field.forceActiveFocus();
                    picker.updateColor(event.x / width, 1 - event.y / height);
                }
                onPositionChanged: event => {
                    if (pressed)
                        picker.updateColor(event.x / width, 1 - event.y / height);
                }
            }
            Keys.onPressed: event => {
                const step = event.modifiers & Qt.ShiftModifier ? .1 : .01;
                let s = picker.saturation, v = picker.brightness;
                switch (event.key) {
                case Qt.Key_Left:
                    s -= step;
                    break;
                case Qt.Key_Right:
                    s += step;
                    break;
                case Qt.Key_Up:
                    v += step;
                    break;
                case Qt.Key_Down:
                    v -= step;
                    break;
                case Qt.Key_Enter:
                case Qt.Key_Return:
                    picker.confirm();
                    event.accepted = true;
                    return;
                default:
                    return;
                }
                picker.updateColor(s, v);
                event.accepted = true;
            }
        }
        Slider {
            id: hue
            objectName: "accent-hue"
            Layout.fillWidth: true
            Layout.preferredHeight: 24
            Accessible.name: "Hue in degrees"
            from: 0
            to: 360
            stepSize: 1
            padding: 0
            onMoved: picker.updateColor(picker.saturation, picker.brightness)
            Keys.onReturnPressed: picker.confirm()
            Keys.onEnterPressed: picker.confirm()
            background: Rectangle {
                y: 6
                width: hue.width
                height: 12
                radius: 6
                border.color: hue.visualFocus ? Theme.text : "transparent"
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop {
                        position: 0
                        color: "#ff0000"
                    }
                    GradientStop {
                        position: 1 / 6
                        color: "#ffff00"
                    }
                    GradientStop {
                        position: 2 / 6
                        color: "#00ff00"
                    }
                    GradientStop {
                        position: 3 / 6
                        color: "#00ffff"
                    }
                    GradientStop {
                        position: 4 / 6
                        color: "#0000ff"
                    }
                    GradientStop {
                        position: 5 / 6
                        color: "#ff00ff"
                    }
                    GradientStop {
                        position: 1
                        color: "#ff0000"
                    }
                }
            }
            handle: Marker {
                x: hue.visualPosition * (hue.width - width)
                y: (hue.height - height) / 2
                width: 19
                color: Qt.hsva(hue.value / 360, 1, 1, 1)
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Swatch {
                caption: "Current"
                sample: picker.selectedColor
            }
            Swatch {
                caption: "New"
                sample: picker.draft
            }
            ColumnLayout {
                spacing: 5
                Label {
                    text: picker.valid ? "Hex" : "Use #RRGGBB"
                    color: picker.valid ? Theme.panelMuted : (Theme.panelLight ? "#a1172c" : "#ffb8ac")
                }
                TextField {
                    id: hex
                    objectName: "accent-hex"
                    Accessible.name: "Hex color, #RRGGBB"
                    Layout.preferredWidth: picker.compact ? 112 : 132
                    Layout.preferredHeight: 33
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.px(14)
                    leftPadding: 10
                    rightPadding: 10
                    color: Theme.text
                    selectByMouse: true
                    selectionColor: Theme.selection
                    selectedTextColor: Theme.text
                    placeholderText: "#RRGGBB"
                    placeholderTextColor: Theme.muted
                    background: Rectangle {
                        color: Theme.base
                        radius: Math.min(6, Theme.radius)
                        border.color: !picker.valid ? (Theme.light ? "#a1172c" : "#ffb8ac") : hex.activeFocus ? Theme.tint : Theme.rim
                    }
                    onTextChanged: {
                        // Don't quantize the HSV controls when they update this field.
                        const rgb = "#" + text.slice(-6).toLowerCase();
                        if (picker.isHex(text) && rgb !== picker.draft.toString()) {
                            picker.draft = rgb;
                            picker.readColor(picker.draft);
                        }
                    }
                    onAccepted: picker.confirm()
                    EditMenu {
                        field: hex
                    }
                }
            }
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: Theme.line
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            spacing: 9
            Action {
                objectName: "accent-ok"
                text: "OK"
                primary: true
                enabled: picker.valid
                onClicked: picker.confirm()
            }
            Action {
                objectName: "accent-cancel"
                text: "Cancel"
                onClicked: picker.reject()
            }
        }
    }
}
