pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore as Core

Rectangle {
    id: editor
    objectName: "start-logo-editor"
    readonly property int style: Theme.options.barStart ?? 0
    readonly property bool narrow: width < 510
    readonly property bool custom: !!Theme.store?.startLogoUrl?.toString()
    readonly property bool hasColor: !!Theme.options.barStartColor
    readonly property var names: ["Windows","Orb","Start label","Luma","Custom"]
    signal editColor(color value)
    implicitHeight: content.height + 24
    color: "#0affffff"
    border.color: Theme.line
    radius: 9

    LumaPicker {
        id: picker
        title: "Choose a Start logo"
        acceptLabel: "Use logo"
        currentFolder: Core.StandardPaths.writableLocation(Core.StandardPaths.PicturesLocation)
        nameFilters: ["Pictures (*.jpg *.jpeg *.png *.webp *.JPG *.JPEG *.PNG *.WEBP)"]
        onAccepted: Theme.store.setStartLogo(selectedFile)
    }
    Column {
        id: content
        x: 13; y: 12
        width: Math.max(1,editor.width - 26)
        spacing: 7

        RowLayout {
            width: parent.width
            QuickLabel {
                text: "Start logo"
                font.weight: Font.DemiBold
                Layout.fillWidth: true
                Layout.minimumWidth: 0
            }
            QuickButton {
                objectName: "appearance-barStartPicture"
                text: editor.narrow ? "Browse…" : "Choose image…"
                framed: true
                onClicked: picker.open()
            }
            QuickButton {
                objectName: "reset-start-logo"
                text: "Reset logo"
                glyph: "refresh-cw"
                iconSize: 15
                onClicked: Theme.store.resetKeys(["barStart","barStartPicture","barStartColor","barStartScale"])
            }
        }
        Row {
            id: choices
            objectName: "appearance-barStart"
            width: parent.width
            spacing: 5
            Repeater {
                model: editor.names
                AbstractButton {
                    id: choice
                    required property int index
                    required property string modelData
                    readonly property bool chosen: editor.style === index
                    objectName: "start-logo-" + index
                    width: Math.max(1,(choices.width - 4*choices.spacing)/5)
                    height: editor.narrow ? 46 : 62
                    text: modelData
                    Accessible.name: text
                    Accessible.selected: chosen
                    hoverEnabled: true
                    ToolTip.visible: hovered && (editor.narrow || label.truncated)
                    ToolTip.text: text
                    onClicked: {
                        if (index === 4 && !editor.custom) picker.open();
                        else Theme.store.apply({barStart:index});
                    }
                    background: Rectangle {
                        radius: 7
                        color: choice.chosen ? Qt.alpha(Theme.selection,.46) : choice.hovered ? Theme.hover : "#0affffff"
                        border.color: choice.visualFocus ? Theme.text : choice.chosen ? Theme.tint : Theme.line
                    }
                    contentItem: Item {
                        StartLogo {
                            id: sample
                            width: Math.min(24,parent.width-6)
                            height: width
                            y: editor.narrow ? (parent.height-height)/2 : 8
                            anchors.horizontalCenter: parent.horizontalCenter
                            logoStyle: choice.index
                            visible: choice.index !== 4 || editor.custom
                        }
                        Icon {
                            visible: !sample.visible
                            name: "image"
                            size: 22
                            anchors.centerIn: sample
                            color: Theme.muted
                        }
                        QuickLabel {
                            id: label
                            visible: !editor.narrow
                            y: 34
                            height: 23
                            width: parent.width - 4
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: choice.text
                            font.pixelSize: Theme.px(13)
                            horizontalAlignment: Text.AlignHCenter
                        }
                    }
                }
            }
        }
        RowLayout {
            width: parent.width
            spacing: 7
            QuickLabel {
                text: editor.narrow ? "Size" : "Logo size"
                color: Theme.muted
            }
            QuickSlider {
                id: sizeControl
                objectName: "appearance-barStartScale"
                Accessible.name: "Start logo size"
                Layout.fillWidth: true
                Layout.minimumWidth: 32
                from: 65; to: 135
                reading: Theme.options.barStartScale ?? 100
                onCommit: percent => Theme.store.apply({barStartScale:percent})
            }
            QuickLabel {
                text: Math.round(sizeControl.value) + "%"
                Layout.preferredWidth: Theme.px(42)
                horizontalAlignment: Text.AlignRight
            }
            QuickButton {
                objectName: "appearance-barStartColor"
                visible: editor.style < 3
                text: editor.narrow ? "Color" : "Logo color"
                framed: true
                onClicked: editor.editColor(Theme.options.barStartColor || Theme.tint)
            }
            QuickButton {
                visible: editor.style < 3 && editor.hasColor
                text: "Restore automatic color"
                glyph: "refresh-cw"; iconSize: 14
                onClicked: Theme.store.resetKeys(["barStartColor"])
            }
        }
        QuickLabel {
            width: parent.width
            visible: editor.style === 4 && !editor.custom
            color: Theme.muted
            text: "Image unavailable. Choose a new image or use the default Windows logo."
            wrapMode: Text.Wrap
        }
    }
}
