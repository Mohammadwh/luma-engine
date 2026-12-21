pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore
import Qt.labs.folderlistmodel

DesktopWindow {
    id: root
    width: 920
    height: 650
    minimumWidth: 460
    minimumHeight: 325
    title: viewing ? fileLabel(current) + "    ·    Photos" : "Photos"
    iconName: "image"

    readonly property url pictures: StandardPaths.writableLocation(StandardPaths.PicturesLocation)
    // Match the file associations in FileModel::openEntry.
    readonly property var formats: ["*.jpg", "*.jpeg", "*.jfif", "*.png", "*.gif", "*.bmp", "*.webp", "*.tif", "*.tiff", "*.svg", "*.svgz", "*.ico", "*.avif", "*.heic", "*.heif"]
    property url directory: pictures
    property url current
    readonly property bool viewing: current.toString().length > 0
    property real zoom: 1
    // FolderListModel silently falls back to the working directory when Pictures is missing.
    readonly property bool validFolder: library.status === FolderListModel.Ready && library.folder.toString() === directory.toString()
    readonly property int firstImage: {
        if (!validFolder || library.status !== FolderListModel.Ready)
            return library.count;
        let n = 0;
        while (n < library.count && library.get(n, "fileIsDir"))
            n++;
        return n;
    }
    readonly property int position: viewing && validFolder && library.status === FolderListModel.Ready && library.count > 0 ? library.indexOf(current) : -1
    readonly property int photos: library.count - firstImage

    AppMenu {
        id: photoMenu
    }
    function galleryMenu(target, x, y) {
        const url = directory;
        const rows = [
            ["folder", "Open image…", () => chooser.open(), "Ctrl+O"],
            ["home", "Pictures", () => browse(pictures)]
        ];
        if (validFolder) {
            rows.push(["folder", "Open folder in Files", () => reveal(url)]);
            rows.push(["copy", "Copy folder path", () => appActions.copyPath(url)]);
        }
        photoMenu.showAt(target, x, y, rows);
    }
    function imageMenu(target, x, y, url, folder) {
        const rows = [];
        if (!viewing)
            rows.push([folder ? "folder" : "image", "Open", () => folder ? browse(url) : openPhoto(url)]);
        else
            rows.push(["grid", "Back to gallery", () => back(), "Esc"]);
        if (!folder)
            rows.push(["copy", "Copy image", () => appActions.copyImage(url), viewing ? "Ctrl+C" : ""]);
        rows.push(["clipboard", "Copy as path", () => appActions.copyPath(url)]);
        rows.push(["folder", folder ? "Open in Files" : "Open file location", () => reveal(url)]);
        if (!folder && Theme.store)
            rows.push(["monitor", "Set as background", () => notice(Theme.store.setWallpaper(url) ? "Desktop background updated" : Theme.store.error)]);
        if (viewing) {
            rows.push(["plus", "Zoom in", () => magnify(1.25), "Ctrl+=", zoom < 8 && photo.status === Image.Ready]);
            rows.push(["minus", "Zoom out", () => magnify(.8), "Ctrl+-", zoom > 1]);
            rows.push(["square", "Fit to window", () => resetZoom(), "Ctrl+0"]);
        }
        photoMenu.showAt(target, x, y, rows);
    }
    function reveal(url) {
        if (!appActions.showInFiles(url))
            notice("Unable to open the folder.");
    }
    function notice(text) {
        message.text = text;
        dismiss.restart();
    }
    Connections {
        target: typeof appActions !== "undefined" ? appActions : null
        function onImageCopied(success) {
            root.notice(success ? "Image copied" : "Unable to copy this image. Check its size and format.");
        }
    }
    Timer {
        id: dismiss
        interval: 2400
    }
    Rectangle {
        visible: dismiss.running
        z: 2
        width: Math.min(parent.width - 24, message.implicitWidth + 36)
        height: message.height + 18
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 62
        radius: 9
        color: Theme.glass
        GlassPane {}
        border.color: Theme.rim
        Caption {
            id: message
            width: parent.width - 30
            horizontalAlignment: Text.AlignHCenter
            anchors.centerIn: parent
            wrapMode: Text.WordWrap
        }
    }
    MouseArea {
        id: previewArea
        anchors.fill: parent
        acceptedButtons: Qt.RightButton
        onClicked: mouse => {
            if (root.viewing)
                root.imageMenu(previewArea, mouse.x, mouse.y, root.current, false);
            else
                root.galleryMenu(previewArea, mouse.x, mouse.y);
        }
    }

    function fileLabel(url) {
        const text = url.toString();
        const part = text.substring(text.lastIndexOf("/") + 1);
        try {
            return decodeURIComponent(part) || "/";
        } catch (e) {
            return part;
        }
    }
    function browse(url) {
        current = "";
        directory = url;
        grid.positionViewAtBeginning();
    }
    function openPhoto(url) {
        const path = url.toString();
        if (!path.startsWith("file:///"))
            return;
        const parent = path.substring(0, Math.max(8, path.lastIndexOf("/")));
        if (directory.toString() !== parent)
            directory = parent;
        current = url;
        resetZoom();
    }
    function step(delta) {
        const next = position + delta;
        if (position >= firstImage && next >= firstImage && next < library.count)
            openPhoto(library.get(next, "fileUrl"));
    }
    function back() {
        if (viewing) {
            const index = position;
            current = "";
            if (index >= 0)
                grid.positionViewAtIndex(index, GridView.Contain);
        } else if (validFolder && library.parentFolder.toString().length) {
            browse(library.parentFolder);
        }
    }
    function resetZoom() {
        zoom = 1;
        view.contentX = 0;
        view.contentY = 0;
    }
    function magnify(factor) {
        const next = Math.max(1, Math.min(8, zoom * factor));
        const x = (view.contentX + view.width / 2) / view.contentWidth;
        const y = (view.contentY + view.height / 2) / view.contentHeight;
        zoom = next;
        view.contentX = x * view.contentWidth - view.width / 2;
        view.contentY = y * view.contentHeight - view.height / 2;
        view.returnToBounds();
    }
    Component.onCompleted: if (typeof initialPhoto !== "undefined" && initialPhoto.toString())
        openPhoto(initialPhoto)

    FolderListModel {
        id: library
        folder: root.directory
        nameFilters: root.formats
        showDirs: true
        showDirsFirst: true
        showOnlyReadable: true
        showDotAndDotDot: false
        caseSensitive: false
        sortField: FolderListModel.Name
        sortCaseSensitive: false
    }
    LumaPicker {
        id: chooser
        title: "Open image"
        currentFolder: root.validFolder ? root.directory : StandardPaths.writableLocation(StandardPaths.HomeLocation)
        nameFilters: ["Images (" + root.formats.join(" ") + ")"]
        onAccepted: root.openPhoto(selectedFile)
    }
    Shortcut {
        sequence: "Ctrl+O"
        enabled: !chooser.visible && !photoMenu.visible
        onActivated: chooser.open()
    }
    Shortcut {
        sequence: "Escape"
        enabled: root.viewing && !chooser.visible && !photoMenu.visible
        onActivated: root.back()
    }
    Shortcut {
        sequence: "Backspace"
        enabled: !chooser.visible && !photoMenu.visible
        onActivated: root.back()
    }
    Shortcut {
        sequence: "Left"
        enabled: root.viewing && !chooser.visible && !photoMenu.visible
        onActivated: root.step(-1)
    }
    Shortcut {
        sequence: "Right"
        enabled: root.viewing && !chooser.visible && !photoMenu.visible
        onActivated: root.step(1)
    }
    Shortcut {
        sequence: "Ctrl+0"
        enabled: root.viewing && !chooser.visible && !photoMenu.visible
        onActivated: root.resetZoom()
    }
    Shortcut {
        sequence: "Ctrl+="
        enabled: root.viewing && !chooser.visible && !photoMenu.visible
        onActivated: root.magnify(1.25)
    }
    Shortcut {
        sequence: "Ctrl+-"
        enabled: root.viewing && !chooser.visible && !photoMenu.visible
        onActivated: root.magnify(0.8)
    }

    Shortcut {
        sequence: "Ctrl+C"
        enabled: root.viewing && !chooser.visible && !photoMenu.visible
        onActivated: appActions.copyImage(root.current)
    }
    Shortcut {
        sequences: ["Shift+F10", "Menu"]
        enabled: !chooser.visible && !photoMenu.visible
        onActivated: {
            if (root.viewing)
                root.imageMenu(view, view.width / 2, view.height / 2, root.current, false);
            else if (grid.currentItem) {
                const tile = grid.currentItem;
                root.imageMenu(tile, tile.width / 2, tile.height / 2, tile.fileUrl, tile.fileIsDir);
            } else
                root.galleryMenu(grid, 10, 10);
        }
    }
    component Caption: Text {
        textFormat: Text.PlainText
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
        color: Theme.text
    }
    component ActionButton: AbstractButton {
        id: button
        property string symbol: ""
        property bool compact: false
        property bool main: false
        hoverEnabled: true
        padding: 8
        implicitHeight: 34
        implicitWidth: compact ? 34 : body.implicitWidth + 24
        opacity: enabled ? 1 : 0.35
        ToolTip.text: text
        ToolTip.visible: compact && hovered
        ToolTip.delay: 450
        Accessible.name: text
        background: Rectangle {
            radius: 7
            color: button.main ? button.hovered ? Qt.lighter(Theme.selection, 1.1) : Theme.selection : button.hovered || button.down ? Theme.hover : "transparent"
            border.color: button.visualFocus ? Theme.tint : "transparent"
        }
        contentItem: Item {
            Row {
                id: body
                anchors.centerIn: parent
                spacing: 8
                Icon {
                    visible: button.symbol !== ""
                    name: button.symbol
                    size: 18
                    anchors.verticalCenter: parent.verticalCenter
                }
                Caption {
                    visible: !button.compact
                    text: button.text
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 1
        spacing: 0
        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 57
            Layout.leftMargin: 12
            Layout.rightMargin: 14
            spacing: 5
            ActionButton {
                objectName: "photos-back"
                symbol: root.viewing ? "grid" : "arrow-up"
                text: root.viewing ? "Gallery" : "Parent folder"
                compact: true
                enabled: root.viewing || (root.validFolder && library.parentFolder.toString().length > 0)
                onClicked: root.back()
            }
            ActionButton {
                symbol: "home"
                text: "Pictures"
                compact: true
                visible: !root.viewing
                onClicked: root.browse(root.pictures)
            }
            Caption {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.leftMargin: 5
                text: root.fileLabel(root.directory)
                font.pixelSize: Theme.px(16)
                font.weight: Font.DemiBold
            }
            Caption {
                visible: !root.viewing && root.width > 560
                Layout.rightMargin: 12
                color: Theme.muted
                text: root.photos + (root.photos === 1 ? " image" : " images")
            }
            RowLayout {
                visible: root.viewing
                spacing: 1
                ActionButton {
                    objectName: "photos-minus"
                    text: "Zoom out"
                    compact: true
                    symbol: "minus"
                    enabled: root.zoom > 1
                    onClicked: root.magnify(0.8)
                }
                ActionButton {
                    objectName: "photos-fit"
                    text: root.zoom === 1 ? "Fit" : Math.round(root.zoom * 100) + "%"
                    Layout.preferredWidth: 68
                    ToolTip.visible: hovered
                    ToolTip.text: "Fit to window"
                    onClicked: root.resetZoom()
                }
                ActionButton {
                    objectName: "photos-plus"
                    text: "Zoom in"
                    compact: true
                    symbol: "plus"
                    enabled: root.zoom < 8 && photo.status === Image.Ready
                    onClicked: root.magnify(1.25)
                }
            }
            ActionButton {
                objectName: "photos-open"
                Layout.leftMargin: 10
                main: true
                text: "Open"
                symbol: "folder"
                onClicked: chooser.open()
            }
        }
        Rectangle {
            Layout.fillWidth: true
            height: 1
            color: Theme.line
        }
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            GridView {
                id: grid
                objectName: "photos-grid"
                anchors.fill: parent
                anchors.margins: 14
                visible: !root.viewing
                clip: true
                cellWidth: Math.floor(width / Math.max(2, Math.floor(width / 188)))
                cellHeight: Math.round(cellWidth * 0.75) + 36
                model: root.validFolder ? library : null
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                delegate: AbstractButton {
                    id: tile
                    required property int index
                    required property string fileName
                    required property url fileUrl
                    required property bool fileIsDir
                    objectName: "photo-tile-" + index
                    width: grid.cellWidth
                    height: grid.cellHeight
                    hoverEnabled: true
                    Accessible.name: fileName
                    onActiveFocusChanged: if (activeFocus)
                        grid.currentIndex = index
                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.RightButton
                        onClicked: mouse => {
                            grid.currentIndex = tile.index;
                            root.imageMenu(tile, mouse.x, mouse.y, tile.fileUrl, tile.fileIsDir);
                        }
                    }
                    onClicked: fileIsDir ? root.browse(fileUrl) : root.openPhoto(fileUrl)
                    background: Rectangle {
                        anchors.fill: parent
                        anchors.margins: 6
                        color: tile.hovered ? Qt.tint(Theme.panel, Theme.hover) : Theme.panel
                        border.color: tile.hovered || tile.visualFocus ? Theme.tint : Theme.line
                        radius: 9
                    }
                    contentItem: Item {
                        Rectangle {
                            anchors.fill: parent
                            anchors.margins: 11
                            anchors.bottomMargin: 44
                            color: Theme.base
                            radius: 5
                            clip: true
                            Image {
                                id: thumb
                                anchors.centerIn: parent
                                width: parent.width * (tile.fileIsDir ? 0.5 : 1)
                                height: parent.height * (tile.fileIsDir ? 0.7 : 1)
                                source: tile.fileIsDir ? Theme.icon("folder") : tile.fileUrl
                                asynchronous: true
                                autoTransform: true
                                sourceSize: Qt.size(512, 512)
                                fillMode: tile.fileIsDir ? Image.PreserveAspectFit : Image.PreserveAspectCrop
                            }
                            Icon {
                                visible: thumb.status === Image.Error
                                anchors.centerIn: parent
                                name: "image"
                                size: 32
                            }
                        }
                        Caption {
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: 18
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: parent.width - 34
                            text: tile.fileName
                            horizontalAlignment: Text.AlignHCenter
                        }
                    }
                }
            }
            Column {
                visible: !root.viewing && (!root.validFolder || library.count === 0)
                anchors.centerIn: parent
                spacing: 13
                Image {
                    source: Theme.icon("photos")
                    width: 65
                    height: 65
                    anchors.horizontalCenter: parent.horizontalCenter
                }
                Caption {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: library.status === FolderListModel.Loading ? "Loading photos…" : root.validFolder ? "No images in this folder" : "Folder unavailable"
                    font.pixelSize: Theme.px(20)
                    font.weight: Font.DemiBold
                }
                Caption {
                    anchors.horizontalCenter: parent.horizontalCenter
                    color: Theme.muted
                    text: "Choose Open to view an image from another folder."
                }
            }
            Rectangle {
                anchors.fill: parent
                visible: root.viewing
                color: "#0b0b16"
                Flickable {
                    id: view
                    anchors.fill: parent
                    anchors.margins: 6
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    interactive: root.zoom > 1
                    contentWidth: width * root.zoom
                    contentHeight: height * root.zoom
                    Image {
                        id: photo
                        objectName: "photos-image"
                        width: view.contentWidth
                        height: view.contentHeight
                        asynchronous: true
                        source: root.current
                        sourceSize: Qt.size(4096, 4096)
                        fillMode: Image.PreserveAspectFit
                        autoTransform: true
                        cache: false
                        TapHandler {
                            onDoubleTapped: root.zoom === 1 ? root.magnify(2) : root.resetZoom()
                        }
                    }
                }
                BusyIndicator {
                    anchors.centerIn: parent
                    running: photo.status === Image.Loading
                }
                Caption {
                    anchors.centerIn: parent
                    visible: photo.status === Image.Error
                    text: "Can’t read this image. Check the file or image format."
                    color: Theme.muted
                }
            }
        }
        RowLayout {
            visible: root.viewing
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredHeight: 56
            spacing: 18
            ActionButton {
                objectName: "photos-previous"
                text: "Previous"
                compact: true
                symbol: "chevron-left"
                enabled: root.position > root.firstImage
                onClicked: root.step(-1)
            }
            Caption {
                color: Theme.muted
                text: root.position >= root.firstImage ? (root.position - root.firstImage + 1) + "   /   " + root.photos : "Single image"
                horizontalAlignment: Text.AlignHCenter
            }
            ActionButton {
                objectName: "photos-next"
                text: "Next"
                compact: true
                symbol: "chevron-right"
                enabled: root.position >= root.firstImage && root.position + 1 < library.count
                onClicked: root.step(1)
            }
        }
    }
}
