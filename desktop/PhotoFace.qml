pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: face
    required property var spec
    required property bool preview
    required property color bright
    required property color accent
    readonly property var images: typeof widgetImages !== "undefined" ? widgetImages : null
    readonly property bool converter: spec?.kind === "converter"
    readonly property int style: spec?.variant ?? 0
    readonly property bool printed: !converter && style === 2
    readonly property string path: spec?.picture || ""
    readonly property var photo: path && images ? images.info(path) : ({})
    readonly property string output: (images?.formats || ["PNG","JPEG"])[style] || "PNG"
    readonly property bool loaded: photoImage.status === Image.Ready

    Rectangle {
        id: frame
        width: face.converter ? 108 : face.printed ? 173 : parent.width-20
        height: face.converter ? 114 : face.printed ? 128 : parent.height-20
        x: face.converter ? 16 : (parent.width-width)/2
        y: (parent.height-height)/2
        rotation: face.printed ? -4 : 0
        radius: face.printed ? 4 : 12
        color: face.printed ? "#faf7ef" : face.loaded ? "#14000000" : Qt.alpha(face.accent,.16)
        border.color: face.printed ? "#faffffff" : Theme.line
        Rectangle {
            visible: face.printed
            width: 52; height: 15
            anchors.horizontalCenter: parent.horizontalCenter
            y: -7
            color: Qt.alpha(face.bright,.82)
            rotation: 7; z: 2
        }
        Image {
            id: photoImage
            objectName: "widget-picture"
            anchors.fill: parent
            anchors.margins: face.printed ? 7 : 3
            anchors.bottomMargin: face.printed ? 23 : 3
            clip: true
            autoTransform: true
            sourceSize: Theme.options.widgetSaver ? Qt.size(450,300) : Qt.size(900,600)
            cache: !Theme.options.widgetSaver
            fillMode: !face.converter && face.style === 1 ? Image.PreserveAspectFit : Image.PreserveAspectCrop
            asynchronous: true
            source: face.photo.url || ""
        }
        Column {
            anchors.centerIn: photoImage
            width: photoImage.width-4
            spacing: 7
            visible: !face.loaded
            Icon {
                name: "image"
                color: face.printed ? "#3d3a44" : WidgetCatalog.heading(face.bright)
                size: face.converter ? 27 : 36
                anchors.horizontalCenter: parent.horizontalCenter
            }
            QuickLabel {
                text: !face.path ? face.converter ? "Source" : "Choose a picture"
                                : photoImage.status === Image.Loading ? "Loading…" : "Unavailable"
                width: parent.width
                font.pixelSize: face.converter ? 12 : 14
                color: face.printed ? "#3d3a44" : Theme.text
                horizontalAlignment: Text.AlignHCenter
            }
        }
        QuickLabel {
            visible: face.printed
            text: face.photo.name || "Custom image"
            color: "#3d3a44"
            width: parent.width - 18
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 5
            font.pixelSize: 11
            horizontalAlignment: Text.AlignHCenter
        }
    }

    Column {
        visible: face.converter
        x: 138
        width: parent.width-x-12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 6
        QuickLabel {
            text: "IMAGE CONVERTER"
            color: WidgetCatalog.heading(face.bright)
            font.pixelSize: 11
            font.weight: Font.DemiBold
        }
        QuickLabel {
            text: (face.photo.format || "Image") + " → " + face.output
            font.pixelSize: 17
            font.weight: Font.DemiBold
            width: parent.width
        }
        QuickLabel {
            width: parent.width
            text: face.photo.name || "Choose in Settings"
            font.pixelSize: 12
        }
        QuickLabel {
            width: parent.width
            text: face.photo.url ? face.photo.width + " × " + face.photo.height : "Desktop widgets"
            color: Theme.muted
            font.pixelSize: 12
        }
    }
}
