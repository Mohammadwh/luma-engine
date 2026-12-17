pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtCore as Core

Column {
    id: options
    required property var spec
    signal patch(var changes)
    readonly property var images: typeof widgetImages !== "undefined" ? widgetImages : null
    readonly property bool converter: spec?.kind === "converter"
    readonly property string picture: spec?.picture || ""
    readonly property var source: picture && images ? images.info(picture) : ({})
    readonly property bool busy: !!images?.busy
    property string message: ""
    property url destination: ""
    spacing: 7
    onPictureChanged: { message = ""; destination = ""; }
    onConverterChanged: { message = ""; destination = ""; }

    LumaPicker {
        id: select
        title: "Choose an image"
        currentFolder: Core.StandardPaths.writableLocation(Core.StandardPaths.PicturesLocation)
        nameFilters: ["Pictures (*.png *.jpg *.jpeg *.webp *.bmp *.PNG *.JPG *.JPEG *.WEBP *.BMP)"]
        onAccepted: {
            const result = options.images.selectImage(selectedFile);
            options.message = result.error || "";
            if (result.path) options.patch({picture:result.path});
        }
    }
    LumaPicker {
        id: folder
        title: "Save converted copies in"
        foldersOnly: true
        currentFolder: Core.StandardPaths.writableLocation(Core.StandardPaths.PicturesLocation)
        onAccepted: { options.destination = selectedFolder; options.message = ""; }
    }

    Connections {
        target: options.images
        function onFinished(source, output, error) {
            if (options.converter && options.picture === source) options.message = error || "Saved " + output;
        }
    }
    RowLayout {
        width: parent.width
        spacing: 7
        QuickButton {
            objectName: "widget-picture-choose"
            enabled: !!options.images && !options.busy
            text: "Choose image…"
            framed: true
            Layout.maximumWidth: parent.width * .46
            onClicked: select.open()
        }
        PreferenceSelect {
            id: variant
            objectName: "widget-picture-style"
            Accessible.name: options.converter ? "Output format" : "Image layout"
            model: options.converter ? (options.images?.formats || ["PNG","JPEG"]) : ["Fill","Fit","Instant print"]
            currentIndex: (options.spec?.variant ?? 0) < count ? (options.spec?.variant ?? 0) : 0
            Layout.fillWidth: true
            Layout.maximumWidth: 216
            Layout.minimumWidth: 70
            enabled: !options.busy
            onActivated: index => { options.message = ""; options.patch({variant:index}); }
        }
        QuickButton {
            glyph: "x"
            text: "Clear picture"
            enabled: !!options.picture && !options.busy
            framed: true
            onClicked: options.patch({picture:""})
        }
    }
    QuickLabel {
        width: parent.width
        color: Theme.muted
        font.pixelSize: Theme.px(12)
        text: !options.images ? "Image service unavailable." : options.source.error ||
              options.source.name || "PNG, JPEG, WebP or BMP  ·  Up to 24 MP and 40 MB"
    }
    RowLayout {
        visible: options.converter
        width: parent.width
        spacing: 7
        QuickButton {
            text: "Save in…"
            framed: true
            enabled: !options.busy
            onClicked: folder.open()
        }
        QuickButton {
            objectName: "widget-convert"
            text: options.busy ? "Converting…" : "Convert copy"
            primary: true
            enabled: !!options.source.url && !options.busy
            Layout.maximumWidth: parent.width * .54
            onClicked: {
                options.message = "";
                options.images.convert(options.picture,variant.currentIndex,options.destination);
            }
        }
    }
    QuickLabel {
        visible: options.converter
        width: parent.width
        font.pixelSize: Theme.px(12)
        color: Theme.muted
        wrapMode: Text.Wrap
        text: (options.destination.toString() ? "Destination  " + options.destination.toString() :
               "Saves a new file beside the original.") + (variant.currentIndex === 1 ? " JPEG uses a white background." : "")
    }
    QuickLabel {
        width: parent.width
        visible: !!text
        wrapMode: Text.Wrap
        color: Theme.tint
        text: options.message
    }
}
