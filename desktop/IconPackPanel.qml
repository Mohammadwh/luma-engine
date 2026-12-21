pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtCore as Core

Column {
    id: panel
    objectName: "appearance-iconPack"
    spacing: 12
    readonly property int count: Theme.store?.customIconCount ?? 0
    readonly property string customName: Theme.store?.customIconName || "Custom icons"
    readonly property bool missing: !count && (!!Theme.options.customIconPack || Theme.options.iconPack === 2)
    readonly property int selected: !count && Theme.options.iconPack === 2 ? 0 : (Theme.options.iconPack ?? 0)
    readonly property bool canImport: typeof Theme.store?.importIconPack === "function"
    readonly property bool wide: width >= Math.max(590, Theme.px(590))
    readonly property var names: ["Microsoft Fluent", "Luma Original", "Custom Icon Pack"]

    LumaPicker {
        id: picker
        objectName: "icon-pack-picker"
        title: "Choose your icon folder"
        foldersOnly: true
        currentFolder: Core.StandardPaths.writableLocation(Core.StandardPaths.DownloadLocation)
        acceptLabel: "Import and apply"
        onAccepted: Theme.store.importIconPack(selectedFolder)
    }
    component Caption: QuickLabel {
        color: Theme.muted
        font.pixelSize: Theme.px(13)
        elide: Text.ElideNone
        wrapMode: Text.Wrap
    }
    Caption {
        width: parent.width
        text: "Choose a pack for Luma’s controls, folders and built-in apps. Changes appear immediately."
    }
    Grid {
        width: parent.width
        columns: panel.wide ? 3 : 1
        spacing: 9
        Repeater {
            model: panel.names
            delegate: AbstractButton {
                id: card
                required property string modelData
                required property int index
                readonly property bool empty: index === 2 && !panel.count
                readonly property bool selected: index === panel.selected
                readonly property bool vertical: panel.wide || panel.width < Theme.px(365)
                objectName: "icon-pack-" + index
                width: panel.wide ? Math.floor((panel.width - 18) / 3) : panel.width
                height: vertical ? 118 + description.height : Math.max(98, description.height + 28)
                padding: 0
                text: modelData
                enabled: !!Theme.store && (!empty || panel.canImport)
                activeFocusOnTab: true
                hoverEnabled: true
                Accessible.name: modelData
                Accessible.description: subtitle.text
                Accessible.selected: selected
                Keys.onReturnPressed: clicked()
                Keys.onEnterPressed: clicked()
                onClicked: {
                    if (empty) picker.open();
                    else Theme.store.apply({iconPack: index});
                }
                background: Rectangle {
                    radius: Math.min(12, Theme.radius)
                    color: card.selected ? Qt.tint(Theme.panel, Qt.alpha(Theme.tint, .12))
                           : card.hovered ? Theme.hover : Theme.panel
                    border.width: card.selected || card.visualFocus ? 2 : 1
                    border.color: card.visualFocus ? Theme.text : card.selected ? Theme.tint : Theme.line
                    Behavior on color { ColorAnimation { duration: Theme.ms(120) } }
                }
                contentItem: Item {
                    Item {
                        id: sample
                        x: card.vertical ? 12 : 8
                        width: card.vertical ? parent.width - 24 : Math.min(174, card.width * .42)
                        height: 72
                        y: card.vertical ? 17 : Math.round((parent.height - height) / 2)
                        Column {
                            visible: !card.empty
                            anchors.centerIn: parent
                            spacing: 10
                            Row {
                                anchors.horizontalCenter: parent.horizontalCenter
                                spacing: 9
                                Repeater {
                                    model: card.empty ? [] : ["folder", "photos", "gear"]
                                    Image {
                                        required property string modelData
                                        width: Math.max(1, Math.min(39, Math.floor((sample.width - 20) / 3)))
                                        height: width
                                        sourceSize: Qt.size(80, 80)
                                        source: Theme.packIcon(modelData, card.index)
                                        fillMode: Image.PreserveAspectFit
                                        mipmap: true
                                    }
                                }
                            }
                            Row {
                                anchors.horizontalCenter: parent.horizontalCenter
                                spacing: 12
                                Repeater {
                                    model: card.empty ? [] : ["search", "wifi", "volume-2", "bell"]
                                    Icon {
                                        required property string modelData
                                        name: modelData
                                        pack: card.index
                                        size: 18
                                    }
                                }
                            }
                        }
                        Rectangle {
                            visible: card.empty
                            anchors.centerIn: parent
                            width: 54; height: 54
                            radius: Math.min(12, Theme.radius)
                            color: Theme.base
                            border.color: Theme.line
                            Icon { anchors.centerIn: parent; name: "plus"; pack: 1; size: 24; color: Theme.tint }
                        }
                    }
                    Column {
                        id: description
                        x: card.vertical ? 10 : sample.x + sample.width + 8
                        width: Math.max(1, parent.width - x - (card.vertical ? 10 : 36))
                        y: card.vertical ? 100 : Math.round((parent.height - height) / 2)
                        spacing: 3
                        QuickLabel {
                            width: parent.width
                            horizontalAlignment: card.vertical ? Text.AlignHCenter : Text.AlignLeft
                            font.weight: Font.DemiBold
                            wrapMode: Text.Wrap
                            text: card.modelData
                        }
                        QuickLabel {
                            id: subtitle
                            width: parent.width
                            horizontalAlignment: card.vertical ? Text.AlignHCenter : Text.AlignLeft
                            color: card.selected ? Theme.tint : Theme.muted
                            font.pixelSize: Theme.px(12)
                            text: card.index === 0 ? "Default" : card.index === 1 ? "Classic Luma"
                                  : panel.count ? panel.customName : panel.missing ? "Import again" : "Choose a folder…"
                        }
                    }
                    Rectangle {
                        visible: card.selected
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 9
                        width: 19; height: 19; radius: 10
                        color: Theme.tint
                        Icon { anchors.centerIn: parent; pack: 1; name: "check"; size: 13; color: Theme.base }
                    }
                }
            }
        }
    }
    Rectangle {
        width: parent.width
        height: instructions.height + 28
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.line
        Column {
            id: instructions
            x: 14; y: 14
            width: parent.width - 28
            spacing: 9
            QuickLabel {
                width: parent.width
                font.weight: Font.DemiBold
                text: "Import a custom pack"
            }
            Caption {
                objectName: "icon-pack-status"
                width: parent.width
                visible: !!text
                color: panel.missing ? "#ffc291" : Theme.tint
                text: !panel.canImport ? "Import is unavailable in this preview."
                      : panel.missing ? "The custom pack is missing. Choose its folder again."
                      : panel.count ? panel.customName + "  ·  " + panel.count + (panel.count === 1 ? " icon" : " icons") : ""
            }
            Caption {
                width: parent.width
                text: "Place files like folder.svg, gear.png, search.svg and bell.svg in one folder. Use lowercase names. Microsoft Fluent fills in any missing icons."
            }
            QuickButton {
                objectName: "icon-pack-import"
                text: panel.count ? "Import another folder…" : "Choose folder…"
                primary: !panel.count
                framed: true
                enabled: panel.canImport
                width: Math.min(implicitWidth, parent.width)
                onClicked: picker.open()
            }
        }
    }
}
