pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

DesktopWindow {
    id: root
    title: filesModel.name + " — Files"
    width: 966
    height: 645
    minimumWidth: 520
    minimumHeight: 365
    readonly property bool compact: width < 800
    readonly property string computer: "computer:///"
    readonly property bool pc: filesModel.thisPc
    function focusContent() {
        if (pc) computerView.forceActiveFocus();
        else listing.forceActiveFocus();
    }
    property bool editing: false
    property var selected: []
    property int pivot: -1

    property int cursorIndex: -1
    readonly property var selection: new Set(selected)
    readonly property bool dialogOpen: peek.visible || pcMenu.visible || archiveDialog.visible || chooser.visible || transferMenu.visible || folderPicker.visible || operation.visible || context.visible || overflow.visible || viewMenu.visible || sortMenu.visible || newMenu.visible || info.visible || tabMenu.visible || locationMenu.visible || columnMenu.visible || address.editMenuOpen || search.editMenuOpen
    readonly property int mode: filesModel.viewMode
    readonly property var viewNames: ["Folders and details", "Extra large icons", "Large icons", "Medium icons", "Small icons", "List", "Details", "Tiles", "Content"]
    readonly property var sortNames: ["Name", "Date modified", "Size", "Type"]
    // A View command affects only this window. Changing the corresponding
    // preference later should update it without disturbing other local choices.
    readonly property bool previewDefault: Theme.options.filesPreview ?? false
    readonly property bool navigationDefault: Theme.options.filesNavigation ?? true
    property bool previewEnabled: previewDefault
    property bool navigationPane: navigationDefault
    onPreviewDefaultChanged: previewEnabled = previewDefault
    onNavigationDefaultChanged: navigationPane = navigationDefault
    readonly property bool singleClick: Theme.options.filesSingleClick ?? false
    readonly property bool checkboxes: Theme.options.filesCheckboxes ?? false
    readonly property bool thumbnails: Theme.options.filesThumbnails ?? true
    readonly property real scrollScale: (Theme.options.filesScrollSpeed ?? 100) / 100
    property bool compactRows: false
    property bool dateColumn: true
    property bool typeColumn: true
    property bool sizeColumn: true

    // File operations, the Preview pane and tooltips always use the real name.
    function displayLabel(entry) {
        const name = entry.label;
        if (entry.folder || (Theme.options.filesExtensions ?? true))
            return name;
        const suffix = name.lastIndexOf(".");
        return suffix > 0 && suffix < name.length - 1 ? name.slice(0, suffix) : name;
    }

    component PlaceIcon: Item {
        id: placeArt
        required property string name
        property int size: 22
        property color fallbackColor: Theme.text
        implicitWidth: size
        implicitHeight: size
        readonly property bool fluent: Theme.iconPack === 0 &&
            ["monitor", "grid", "download", "file", "image"].includes(name)
        Loader {
            anchors.fill: parent
            active: placeArt.fluent
            sourceComponent: ExplorerPlaceArt { symbol: placeArt.name }
        }
        Image {
            id: packArt
            anchors.fill: parent
            source: placeArt.fluent ? "" : Theme.placeIcon(placeArt.name)
            sourceSize: Qt.size(Math.ceil(width * Screen.devicePixelRatio), Math.ceil(height * Screen.devicePixelRatio))
            fillMode: Image.PreserveAspectFit
            visible: packArt.status === Image.Ready
        }
        Icon {
            anchors.centerIn: parent
            name: placeArt.name
            size: placeArt.size
            color: placeArt.fallbackColor
            visible: !placeArt.fluent && packArt.status !== Image.Ready
        }
    }

    component GroupHeading: AbstractButton {
        id: titleButton
        required property int amount
        width: sections.width
        height: 32
        checkable: true
        checked: true
        hoverEnabled: true
        background: Rectangle {
            color: titleButton.hovered ? Theme.hover : "transparent"
            radius: 5
            border.color: titleButton.visualFocus ? Theme.tint : "transparent"
        }
        contentItem: RowLayout {
            spacing: 9
            Icon { name: titleButton.checked ? "chevron-down" : "chevron-right"; size: 15; color: Theme.muted }
            LabelText { text: titleButton.text; font.weight: Font.DemiBold }
            LabelText { text: titleButton.amount; font.pixelSize: Theme.px(13); color: Theme.muted }
            Rectangle { Layout.fillWidth: true; height: 1; color: Theme.line }
        }
    }
    component PlaceTile: AbstractButton {
        id: tile
        required property var modelData
        required property int index
        required property bool disk
        readonly property bool local: !!modelData.path
        readonly property string key: modelData.path || modelData.device
        objectName: "files-pc-" + (disk ? "drive-" : "folder-") + key
        text: modelData.label
        Accessible.name: text + (disk ? "  " + modelData.space : "")
        width: (parent.width + parent.spacing) / parent.columns - parent.spacing
        height: disk ? 100 : 63
        hoverEnabled: true
        ToolTip.visible: hovered && !root.dialogOpen
        ToolTip.delay: 550
        ToolTip.text: modelData.label + "\n" + key + (disk && local ? "\n" + modelData.space : "")
        function open() {
            if (local) filesModel.navigate(modelData.path);
            else if (modelData.canMount && !filesModel.mounting) filesModel.mountDrive(modelData.device);
            else filesModel.notice(filesModel.mounting ? "Wait for the drive to finish mounting." : "Install UDisks to mount this drive.");
        }
        onClicked: {
            computerView.selectedKey = key;
            if (root.singleClick) open();
        }
        onDoubleClicked: if (!root.singleClick) open()
        Keys.onReturnPressed: open()
        Keys.onEnterPressed: open()
        Keys.onSpacePressed: open()
        Keys.onPressed: event => {
            let step = event.key === Qt.Key_Left ? -1 : event.key === Qt.Key_Right ? 1 :
                event.key === Qt.Key_Down ? parent.columns : event.key === Qt.Key_Up ? -parent.columns : 0;
            if (!step || event.modifiers) return;
            const relative = index + step;
            let next = (disk ? diskItems : folderItems).itemAt(relative);
            if (!next && !disk && step > 0 && driveHeading.checked) next = diskItems.itemAt(0);
            if (!next && disk && step < 0 && folderHeading.checked) next = folderItems.itemAt(folderItems.count-1);
            if (next) next.forceActiveFocus(Qt.TabFocusReason);
            event.accepted = true;
        }
        onVisualFocusChanged: if (visualFocus) {
            computerView.selectedKey = key;
            const top = mapToItem(computerView.contentItem,0,0).y;
            if (top < computerView.contentY) computerView.contentY = top;
            else if (top + height > computerView.contentY + computerView.height)
                computerView.contentY = top + height - computerView.height;
        }
        TapHandler {
            enabled: tile.local
            acceptedButtons: Qt.MiddleButton
            onTapped: filesModel.openTab(tile.modelData.path)
        }
        Destination { folder: tile.modelData.path }
        FolderTarget { enabled: tile.local; directory: tile.modelData.path }
        background: Rectangle {
            radius: ExplorerStyle.radius
            color: ExplorerStyle.fill(computerView.selectedKey === tile.key, tile.hovered)
            border.color: ExplorerStyle.outline(computerView.selectedKey === tile.key,tile.visualFocus)
        }
        contentItem: RowLayout {
            spacing: 13
            Item {
                Layout.leftMargin: 10
                Layout.preferredWidth: tile.disk ? 51 : 45
                Layout.preferredHeight: 46
                Image {
                    anchors.fill: parent
                    visible: !tile.disk
                    fillMode: Image.PreserveAspectFit
                    source: Theme.icon("folder")
                    sourceSize.width: 96
                }
                Icon {
                    visible: tile.disk
                    anchors.centerIn: parent
                    name: "hard-drive"
                    color: tile.local ? Theme.tint : Theme.muted
                    size: 44
                }
                Rectangle {
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    visible: !tile.disk && tile.modelData.icon !== "folder"
                    width: 21; height: 21; radius: 6
                    color: Theme.panel
                    Icon {
                        anchors.centerIn: parent
                        name: tile.modelData.icon || "folder"
                        color: Theme.tint; size: 15
                    }
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.rightMargin: 12
                spacing: 5
                LabelText {
                    Layout.fillWidth: true
                    text: tile.text
                    font.weight: Font.DemiBold
                }
                LabelText {
                    Layout.fillWidth: true
                    visible: tile.disk
                    color: Theme.muted
                    font.pixelSize: Theme.px(12)
                    text: tile.disk ? (tile.modelData.format || "").toUpperCase() + "   " +
                        tile.key + (tile.modelData.readOnly ? "  ·  Read-only" : "") : ""
                }
                Rectangle {
                    Layout.fillWidth: true
                    visible: tile.disk && tile.local
                    readonly property real fraction: tile.modelData.ratio ?? 0
                    height: 7
                    radius: Theme.options.filesDriveRadius ?? 4
                    color: ExplorerStyle.track
                    Accessible.role: Accessible.ProgressBar
                    Accessible.name: Math.round(fraction * 100) + "% used"
                    Rectangle {
                        width: parent.width * parent.fraction
                        height: parent.height
                        radius: parent.radius
                        color: ExplorerStyle.driveFill(parent.fraction)
                    }
                }
                LabelText {
                    Layout.fillWidth: true
                    visible: tile.disk
                    font.pixelSize: Theme.px(12)
                    color: tile.local ? Theme.muted : Theme.tint
                    text: tile.disk ? tile.modelData.space : ""
                }
            }
            QuickButton {
                visible: tile.disk && !tile.local
                enabled: !!tile.modelData.canMount && !filesModel.mounting
                text: "Mount"
                framed: true
                Layout.rightMargin: 6
                onClicked: tile.open()
            }
        }
    }
    component NavHighlight: Rectangle {
        required property bool selected
        required property bool hovered
        required property bool focused
        color: ExplorerStyle.fill(selected, hovered, true)
        border.color: ExplorerStyle.outline(selected, focused, true)
        radius: ExplorerStyle.navigation ? ExplorerStyle.radius : 6
        Rectangle {
            visible: parent.selected && ExplorerStyle.navigation
            anchors.verticalCenter: parent.verticalCenter
            x: 2
            width: 3
            height: parent.height * .52
            radius: 1.5
            color: ExplorerStyle.focus
        }
    }

    component SelectionBox: Rectangle {
        required property bool marked
        property bool partial: false
        width: 17
        height: 17
        radius: 4
        color: marked ? Theme.tint : ExplorerStyle.surface
        border.color: marked ? Theme.tint : Theme.muted
        Icon {
            anchors.centerIn: parent
            visible: parent.marked
            name: parent.partial ? "minus" : "check"
            color: Theme.tintInk
            size: 14
        }
    }

    // The keyboard menu belongs to the focused tab, place or column. A file
    // selection may remain highlighted while focus is outside the listing.
    function keyboardMenu() {
        for (let owner = activeFocusItem; owner && owner !== body; owner = owner.parent) {
            for (const child of owner.children) {
                if (child instanceof ContextTarget && child.visible && child.enabled) {
                    child.requested(child.mapToItem(root.contentItem, child.width / 2, child.height));
                    return;
                }
            }
        }
        if (pc) {
            pcMenu.present(computerView.mapToItem(root.contentItem,24,24));
            return;
        }
        const index = selection.has(cursorIndex) ? cursorIndex : selected[0];
        if (index === undefined) {
            context.present(input.mapToItem(root.contentItem, 24, 24));
            return;
        }
        reveal(index);
        const tile = index < filesModel.tileCount;
        const x = tile ? (index % browser.columns + .5) * listing.width / browser.columns : 48;
        const y = tile ? browser.tilePad + (Math.floor(index / browser.columns) + .5) * browser.tileRow
                       : browser.listStart + (index - filesModel.tileCount + .5) * browser.lineRow;
        context.present(input.mapToItem(root.contentItem, x + browser.pad, y - input.scroll));
    }

    function setView(mode) {
        if (mode === root.mode)
            return;
        const keep = selected, anchor = pivot, position = cursorIndex;
        const first = listing.indexAt(1, listing.contentY + 1);
        const start = first < 0 ? 0 : first < browser.tileRows ? first * browser.columns : filesModel.tileCount + Math.max(0, first - browser.tileRows - 1);
        filesModel.setViewMode(mode);
        selected = keep;
        pivot = anchor;
        cursorIndex = position;
        listing.forceActiveFocus();
        Qt.callLater(reveal, position >= 0 ? position : start);
    }
    function reveal(index) {
        if (index < 0 || index >= filesModel.count)
            return;
        glide.stop();
        const tiles = filesModel.tileCount;
        const y = index < tiles ? browser.tilePad + Math.floor(index / browser.columns) * browser.tileRow : browser.listStart + (index - tiles) * browser.lineRow;
        const top = index < tiles ? 0 : browser.headerHeight;
        const bottom = y + (index < tiles ? browser.tileRow : browser.lineRow);
        if (y - top < input.scroll)
            input.scrollBy(y - top - input.scroll);
        else if (bottom > input.scroll + listing.height)
            input.scrollBy(bottom - input.scroll - listing.height);
    }
    function readableSize(item) {
        return [item.type, item.bytes].filter(v => v).join("  ·  ");
    }
    readonly property bool canNavigate: !dialogOpen && !editing && !search.activeFocus
    readonly property bool canEditFiles: canNavigate && !pc
    readonly property bool one: selected.length === 1
    readonly property bool hasSelection: selected.length > 0
    readonly property bool singleFolder: one && filesModel.isFolder(selected[0])
    readonly property bool wideTools: width >= 935 && (!archiveStem || width >= 1100)
    readonly property string archiveStem: one ? filesModel.archiveName(selected[0]) : ""
    readonly property string pickedName: one ? filesModel.entryName(selected[0]) : ""
    readonly property bool singleFile: one && !singleFolder
    readonly property bool imageFile: singleFile && /\.(png|jpe?g|bmp|webp|tiff?|avif)$/i.test(pickedName)
    readonly property bool fontFiles: hasSelection && selected.length <= 32 && selected.every(i =>
        !filesModel.isFolder(i) && /\.(ttf|otf)$/i.test(filesModel.entryName(i)))

    function archive(mode) {
        if (filesModel.prepareArchive(mode, selected))
            archiveDialog.present();
    }
    function invertSelection() {
        const remaining = [];
        for (let i = 0; i < filesModel.count; ++i)
            if (!selection.has(i))
                remaining.push(i);
        selected = remaining;
        pivot = cursorIndex = remaining.length ? remaining[0] : -1;
    }
    function pickFolder(move) {
        folderPicker.sources = filesModel.selectionUrls(selected);
        folderPicker.moving = move;
        folderPicker.currentFolder = filesModel.directoryUrl;
        folderPicker.open();
    }
    onClosing: close => {
        if (filesModel.archives.busy) {
            close.accepted = false;
            filesModel.archives.cancel();
        }
    }

    ArchiveDialog {
        id: archiveDialog
        parent: root.contentItem
        job: filesModel.archives
        onClosed: listing.forceActiveFocus()
    }
    OpenWithDialog {
        id: chooser
        parent: root.contentItem
        onClosed: listing.forceActiveFocus()
    }
    LumaPicker {
        foldersOnly: true
        id: folderPicker
        property var sources: []
        property bool moving
        title: moving ? "Move to folder" : "Copy to folder"
        onAccepted: filesModel.transferTo(sources, selectedFolder, moving)
    }

    FilePeek {
        id: peek
        parent: root.contentItem
        model: filesModel
        onClosed: root.focusContent()
    }
    DropShelf {
        id: shelf
        model: filesModel
    }
    function collect() {
        filesModel.showDrop(filesModel.selectionUrls(root.selected));
    }

    function editPath() {
        editing = true;
        address.text = root.pc ? "This PC" : filesModel.path;
        address.forceActiveFocus();
        address.selectAll();
    }
    function clearSelection() {
        selected = [];
        pivot = cursorIndex = -1;
    }
    function choose(index, modifiers) {
        const control = modifiers & Qt.ControlModifier;
        if (index < 0) {
            if (!control)
                clearSelection();
            return;
        }
        cursorIndex = index;
        if ((modifiers & Qt.ShiftModifier) && pivot >= 0) {
            const range = new Set(control ? selected : []);
            for (let i = Math.min(pivot, index); i <= Math.max(pivot, index); ++i)
                range.add(i);
            selected = Array.from(range);
        } else {
            pivot = index;
            if (control)
                selected = selection.has(index) ? selected.filter(i => i !== index) : selected.concat([index]);
            else
                selected = [index];
        }
    }
    function selectAll() {
        selected = Array.from({
            length: filesModel.count
        }, (_, i) => i);
        pivot = cursorIndex = filesModel.count ? 0 : -1;
    }
    function openInTab(index) {
        if (!filesModel.isFolder(index))
            return;
        filesModel.openTab(filesModel.entryPath(index));
    }
    function switchTab(step) {
        const n = filesModel.tabs.length;
        if (n > 1)
            filesModel.switchTab((filesModel.currentTab + step + n) % n);
    }
    function closeTab(index) {
        if (filesModel.tabs.length > 1)
            filesModel.closeTab(index);
        else
            close();
    }
    function selectWithKey(event) {
        if (!filesModel.count || (event.modifiers & Qt.AltModifier))
            return;
        const index = cursorIndex;
        const tiles = filesModel.tileCount;
        const cols = browser.columns;
        let next;
        switch (event.key) {
        case Qt.Key_Left:
            next = index - 1;
            break;
        case Qt.Key_Right:
            next = index + 1;
            break;
        case Qt.Key_Up:
            next = index < tiles ? index - cols : index - 1;
            break;
        case Qt.Key_Down:
            next = index < tiles ? Math.min(tiles, index + cols) : index + 1;
            break;
        case Qt.Key_PageUp:
        case Qt.Key_PageDown:
            const direction = event.key === Qt.Key_PageUp ? -1 : 1;
            const lines = index < tiles ? Math.max(1, Math.floor(listing.height / browser.tileRow)) * cols : Math.max(1, Math.floor((listing.height - browser.headerHeight) / browser.lineRow));
            next = index + direction * lines;
            break;
        case Qt.Key_Home:
            next = 0;
            break;
        case Qt.Key_End:
            next = filesModel.count - 1;
            break;
        case Qt.Key_Space:
            if (!event.modifiers) {
                if (!event.isAutoRepeat) {
                    if (index < 0) choose(0, Qt.NoModifier);
                    peek.showItem(Math.max(index, 0));
                }
            } else choose(Math.max(index, 0), event.modifiers);
            event.accepted = true;
            return;
        default:
            return;
        }
        event.accepted = true;
        next = Math.max(0, Math.min(filesModel.count - 1, index < 0 && event.key !== Qt.Key_End ? 0 : next));
        if ((event.modifiers & Qt.ControlModifier) && !(event.modifiers & Qt.ShiftModifier))
            cursorIndex = next;
        else
            choose(next, event.modifiers);
        reveal(next);
    }

    Timer {
        id: pendingReveal
        property bool requested: false
        property bool properties: false
        // Wayland configures the window after loading the initial directory.
        // Position only after the first layout, when the column count is known.
        interval: 0
        running: requested && listing.width > 0 && listing.height > 0
        onTriggered: {
            requested = false;
            listing.forceLayout();
            const index = root.cursorIndex;
            const tiles = filesModel.tileCount;
            const row = index < tiles ? Math.floor(index / browser.columns)
                                    : browser.tileRows + 1 + index - tiles;
            if (index >= 0)
                listing.positionViewAtIndex(row, ListView.Center);
            if (properties)
                info.showProperties();
        }
    }
    Connections {
        target: filesModel
        function onItemsRequested(positions, properties) {
            root.selected = Array.from(positions);
            root.pivot = root.cursorIndex = root.selected.length ? root.selected[0] : -1;
            pendingReveal.properties = properties;
            pendingReveal.requested = true;
        }
        function onLocationChanged() {
            locationMenu.close();
            tabMenu.close();
            search.clear();
            root.editing = false;
            root.focusContent();
        }
        function onModelAboutToBeReset() {
            // Stale indices must never rename or trash the next row after a refresh.
            if (operation.visible && operation.mode !== "new")
                operation.close();
            info.close();
            context.close();
            transferMenu.close();
            input.resetPress();
            afterglow.clear();
            glide.stop();
        }
        function onViewChanged() {
            glide.stop();
            root.clearSelection();
            listing.positionViewAtBeginning();
        }
    }
    Shortcut {
        sequence: "Ctrl+Shift+D"
        enabled: root.canNavigate
        autoRepeat: false
        onActivated: root.collect()
    }
    Shortcut {
        sequences: ["Ctrl+L", "Alt+D", "F4"]
        enabled: !root.dialogOpen
        onActivated: root.editPath()
    }
    Shortcut {
        sequence: "Ctrl+N"
        enabled: !root.dialogOpen
        onActivated: filesModel.newWindow()
    }
    Shortcut {
        sequence: "Ctrl+T"
        enabled: !root.dialogOpen
        onActivated: filesModel.newTab()
    }
    Shortcut {
        sequence: "Ctrl+W"
        enabled: !root.dialogOpen
        onActivated: root.closeTab(filesModel.currentTab)
    }
    Shortcut {
        sequences: ["Ctrl+Tab", "Ctrl+PgDown"]
        enabled: !root.dialogOpen
        onActivated: root.switchTab(1)
    }
    Shortcut {
        sequences: ["Ctrl+Shift+Tab", "Ctrl+PgUp"]
        enabled: !root.dialogOpen
        onActivated: root.switchTab(-1)
    }
    Shortcut {
        sequence: "Alt+Left"
        enabled: !root.dialogOpen
        onActivated: filesModel.step(-1)
    }
    Shortcut {
        sequence: "Alt+Right"
        enabled: !root.dialogOpen
        onActivated: filesModel.step(1)
    }
    Shortcut {
        sequence: "Alt+Up"
        enabled: !root.dialogOpen
        onActivated: filesModel.up()
    }
    Shortcut {
        sequence: "Backspace"
        enabled: root.canNavigate
        onActivated: filesModel.step(-1)
    }
    Shortcut {
        sequences: ["Ctrl+F", "Ctrl+E"]
        enabled: !root.dialogOpen
        onActivated: {
            search.forceActiveFocus();
            search.selectAll();
        }
    }
    Shortcut {
        sequence: "Ctrl+H"
        enabled: !root.dialogOpen
        onActivated: filesModel.toggleHidden()
    }
    Shortcut {
        sequence: "F5"
        enabled: !root.dialogOpen
        onActivated: filesModel.refresh()
    }
    Shortcut {
        sequence: "Ctrl+C"
        enabled: root.canEditFiles && root.hasSelection
        onActivated: filesModel.copySelection(root.selected, false)
    }
    Shortcut {
        sequence: "Ctrl+Shift+C"
        enabled: root.canEditFiles
        onActivated: filesModel.copySelection(root.selected, true)
    }
    Shortcut {
        sequence: "Ctrl+X"
        enabled: root.canEditFiles && root.hasSelection && !filesModel.busy
        onActivated: filesModel.cutSelection(root.selected)
    }
    Shortcut {
        sequence: "Ctrl+V"
        enabled: root.canEditFiles && !filesModel.busy
        onActivated: filesModel.paste(filesModel.path)
    }
    Shortcut {
        sequence: "Ctrl+Shift+N"
        enabled: !root.pc && !root.dialogOpen && !filesModel.busy
        onActivated: operation.begin("new")
    }
    Shortcut {
        sequence: "F2"
        enabled: root.canEditFiles && root.one && !filesModel.busy
        onActivated: operation.begin("rename")
    }
    Shortcut {
        sequence: "Delete"
        enabled: root.canEditFiles && root.hasSelection && !filesModel.busy
        autoRepeat: false
        onActivated: operation.begin("trash")
    }
    Shortcut {
        sequence: "Ctrl+Shift+E"
        enabled: root.canEditFiles && !!root.archiveStem && !filesModel.busy
        onActivated: root.archive("extract")
    }
    Shortcut {
        sequence: "Ctrl+Shift+Z"
        enabled: root.canEditFiles && root.hasSelection && !filesModel.busy
        onActivated: root.archive("zip")
    }
    Shortcut {
        sequence: "Ctrl+A"
        enabled: root.canEditFiles
        onActivated: root.selectAll()
    }
    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: root.canEditFiles && root.one
        onActivated: filesModel.openEntry(root.selected[0])
    }
    Shortcut {
        sequence: "Escape"
        enabled: root.canEditFiles
        onActivated: root.clearSelection()
    }
    Shortcut {
        sequences: ["Menu", "Shift+F10"]
        enabled: root.canNavigate
        autoRepeat: false
        onActivated: root.keyboardMenu()
    }
    Shortcut {
        sequence: "Alt+P"
        enabled: !root.pc && !root.dialogOpen && !root.compact
        onActivated: root.previewEnabled = !root.previewEnabled
    }
    Shortcut {
        sequences: ["Alt+Return", "Alt+Enter"]
        enabled: root.canEditFiles
        onActivated: info.showProperties()
    }
    Shortcut {
        sequence: "Ctrl+Shift+F"
        enabled: !root.pc && !root.dialogOpen && !filesModel.busy
        onActivated: operation.begin("file")
    }
    Repeater {
        model: 9
        delegate: Item {
            id: viewKey
            required property int index
            Shortcut {
                sequence: "Ctrl+Shift+" + viewKey.index
                enabled: !root.pc && !root.dialogOpen
                onActivated: root.setView(viewKey.index)
            }
        }
    }
    // Only take the secondary button. Preserve normal clicks, middle clicks,
    // scrolling, pointer drags and drop targets underneath this layer.
    component ContextTarget: MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.RightButton
        signal requested(point pos)
        onClicked: mouse => requested(mapToItem(root.contentItem, mouse.x, mouse.y))
    }
    component FolderTarget: ContextTarget {
        required property string directory
        property bool addressPart: false
        onRequested: pos => {
            locationMenu.directory = directory;
            locationMenu.addressPart = addressPart;
            locationMenu.present(pos);
        }
    }
    component Destination: DropArea {
        id: destination
        required property string folder
        property bool browserArea: false
        function folderAtPoint(x, y) {
            const entry = browserArea ? input.entryAt(x, y) : null;
            return entry && entry.folder ? entry.path : folder;
        }
        readonly property string over: containsDrag ? folderAtPoint(drag.x, drag.y) : folder
        anchors.fill: parent
        enabled: folder.startsWith("/") && !filesModel.busy && !root.dialogOpen
        keys: ["text/uri-list"]
        onEntered: drag => {
            drag.accepted = !!(drag.supportedActions & Qt.CopyAction);
            if (drag.accepted)
                drag.accept(Qt.CopyAction);
        }
        onPositionChanged: drag => drag.accept(Qt.CopyAction)
        onDropped: drop => {
            // Negotiate Copy externally. Files owns the move and only moves a
            // verified, in-process source. No source should delete on receipt.
            const target = folderAtPoint(drop.x, drop.y);
            const type = "application/x-luma-uri-list";
            const urls = drop.formats.includes(type) ? filesModel.decodeTransfer(drop.getDataAsString(type)) : drop.urls;
            const modifiers = filesModel.dragModifiers();
            const move = filesModel.dragging && !(modifiers & Qt.ControlModifier) && ((modifiers & Qt.ShiftModifier) !== 0 || filesModel.sameVolume(urls, target));
            drop.accepted = false;
            if (urls.length && filesModel.dropUrls(urls, target, move))
                drop.accept(Qt.CopyAction);
        }
        Rectangle {
            anchors.fill: parent
            visible: destination.containsDrag && destination.over === destination.folder
            radius: 6
            color: Qt.alpha(Theme.accent, .18)
            border.width: 2
            border.color: Theme.tint
        }
    }
    component LabelText: Text {
        font.pixelSize: Theme.px(15)
        color: Theme.text
        textFormat: Text.PlainText
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
        Layout.minimumWidth: 0
    }
    component Divider: Rectangle {
        color: Theme.line
        height: 1
        width: parent.width
    }
    component Sep: Rectangle {
        Layout.preferredHeight: 22
        Layout.preferredWidth: 1
        color: Theme.line
    }
    component Tool: AbstractButton {
        id: btn
        required property string symbol
        required property string hint
        property bool active: false
        property bool dropdown: false
        property color ink: active ? Theme.tintInk : Theme.text
        implicitHeight: 35
        implicitWidth: contentItem.implicitWidth + 16
        hoverEnabled: true
        focusPolicy: Qt.TabFocus
        Accessible.name: hint
        ToolTip.visible: hovered && hint.length > 0 && !root.dialogOpen
        ToolTip.delay: 600
        ToolTip.text: hint
        opacity: enabled ? 1 : 0.42
        background: Rectangle {
            color: btn.active ? (btn.down ? Qt.darker(Theme.tint, 1.08) : Theme.tint)
                 : btn.down ? Qt.alpha(btn.ink,.14) : btn.hovered ? Theme.hover : "transparent"
            radius: 6
            border.color: btn.visualFocus ? (btn.active ? btn.ink : ExplorerStyle.focus) : "transparent"
        }
        contentItem: RowLayout {
            spacing: 9
            Icon {
                name: btn.symbol
                size: 19
                color: btn.ink
                Layout.alignment: Qt.AlignCenter
            }
            LabelText {
                visible: !!btn.text
                text: btn.text
                color: btn.ink
                font.pixelSize: Theme.px(14)
            }
            Icon {
                visible: btn.dropdown && root.width >= 610
                name: "chevron-down"
                size: 13
                color: btn.active ? btn.ink : Theme.muted
                Layout.alignment: Qt.AlignCenter
            }
        }
    }
    component Field: TextField {
        id: fieldControl
        readonly property bool editMenuOpen: editMenu.menuOpen
        property color fieldColor: ExplorerStyle.field
        EditMenu {
            id: editMenu
            field: fieldControl
        }
        color: Theme.text
        font.pixelSize: Theme.px(15)
        placeholderTextColor: Theme.muted
        selectionColor: Theme.tint
        selectedTextColor: Theme.tintInk
        selectByMouse: true
        leftPadding: 13
        rightPadding: 10
        background: Rectangle {
            color: fieldControl.fieldColor
            radius: 6
            border.color: parent.activeFocus ? Theme.tint : Theme.line
        }
    }
    headerContent: Component {
        Item {
            ListView {
                id: tabs
                objectName: "files-tabs"
                anchors.left: parent.left
                anchors.leftMargin: 16
                anchors.bottom: parent.bottom
                width: Math.min(parent.width - 74, count * 189)
                height: 39
                clip: true
                orientation: ListView.Horizontal
                boundsBehavior: Flickable.StopAtBounds
                model: filesModel.tabs
                currentIndex: filesModel.currentTab
                highlightRangeMode: ListView.ApplyRange
                delegate: AbstractButton {
                    id: tab
                    required property var modelData
                    required property int index
                    readonly property bool chosen: index === filesModel.currentTab
                    width: Math.max(108, Math.min(189, tabs.width / tabs.count))
                    height: 39
                    objectName: "files-tab-" + index
                    hoverEnabled: true
                    focusPolicy: Qt.TabFocus
                    ToolTip.visible: hovered && !tabDrop.containsDrag && !root.dialogOpen
                    ToolTip.delay: 650
                    ToolTip.text: modelData.path
                    onClicked: filesModel.switchTab(index)
                    TapHandler {
                        acceptedButtons: Qt.MiddleButton
                        onTapped: root.closeTab(tab.index)
                    }
                    Destination {
                        id: tabDrop
                        folder: tab.modelData.path
                    }
                    ContextTarget {
                        onRequested: pos => {
                            tabMenu.number = tab.index;
                            tabMenu.directory = tab.modelData.path;
                            tabMenu.present(pos);
                        }
                    }
                    background: Rectangle {
                        color: tab.chosen ? ExplorerStyle.chrome : tab.hovered ? Theme.hover : "transparent"
                        border.color: tab.chosen ? Theme.line : "transparent"
                        radius: 8
                        height: parent.height + 9
                    }
                    contentItem: RowLayout {
                        spacing: 9
                        Image {
                            visible: tab.modelData.path !== root.computer
                            Layout.leftMargin: 12
                            Layout.preferredWidth: 21
                            Layout.preferredHeight: 17
                            source: Theme.icon("folder")
                            sourceSize.width: 42
                            fillMode: Image.PreserveAspectFit
                        }
                        Icon {
                            visible: tab.modelData.path === root.computer
                            Layout.leftMargin: 12
                            name: "monitor"; color: Theme.tint; size: 20
                        }
                        LabelText {
                            text: tab.modelData.label
                            font.weight: tab.chosen ? Font.DemiBold : Font.Normal
                            Layout.fillWidth: true
                        }
                        Tool {
                            symbol: "x"
                            hint: "Close tab"
                            Layout.preferredWidth: 30
                            Layout.rightMargin: 5
                            onClicked: root.closeTab(tab.index)
                        }
                    }
                }
            }
            Tool {
                anchors.left: tabs.right
                anchors.leftMargin: 8
                anchors.verticalCenter: tabs.verticalCenter
                symbol: "plus"
                hint: "New tab   Ctrl+T"
                onClicked: filesModel.newTab()
            }
        }
    }
    Item {
        id: body
        anchors.fill: parent
        Rectangle {
            id: pathBar
            objectName: "files-pathbar"
            width: parent.width
            height: root.compact ? 50 : 62
            color: ExplorerStyle.chrome
            FolderTarget {
                directory: filesModel.path
                addressPart: true
            }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: root.compact ? 8 : 16
                anchors.rightMargin: anchors.leftMargin
                spacing: root.compact ? 4 : 9
                Tool {
                    symbol: "arrow-left"
                    hint: "Back"
                    enabled: filesModel.canBack
                    onClicked: filesModel.step(-1)
                }
                Tool {
                    symbol: "arrow-right"
                    hint: "Forward"
                    enabled: filesModel.canForward
                    onClicked: filesModel.step(1)
                }
                Tool {
                    symbol: "arrow-up"
                    hint: "Up"
                    enabled: !root.pc
                    onClicked: filesModel.up()
                }
                Item {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 35
                    Layout.leftMargin: root.compact ? 0 : 9
                    Layout.rightMargin: root.compact ? 0 : 10
                    Field {
                        id: address
                        anchors.fill: parent
                        objectName: "files-address"
                        visible: root.editing
                        onAccepted: {
                            if (filesModel.submit(text)) {
                                root.editing = false;
                                root.focusContent();
                            }
                        }
                        onActiveFocusChanged: if (!activeFocus && !editMenuOpen)
                            root.editing = false
                        Keys.onEscapePressed: root.editing = false
                    }
                    Rectangle {
                        anchors.fill: parent
                        visible: !root.editing
                        radius: 6
                        color: ExplorerStyle.field
                        border.color: Theme.line
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.IBeamCursor
                            onClicked: root.editPath()
                        }
                        FolderTarget {
                            objectName: "files-address-strip"
                            directory: filesModel.path
                            addressPart: true
                        }
                        Item {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 32
                            clip: true
                            Row {
                                anchors.verticalCenter: parent.verticalCenter
                                x: Math.min(0, parent.width - width)
                                spacing: 6
                                Repeater {
                                    model: filesModel.breadcrumbs
                                    Row {
                                        required property int index
                                        required property var modelData
                                        spacing: 7
                                        Icon {
                                            anchors.verticalCenter: parent.verticalCenter
                                            name: index ? "chevron-right" : parent.modelData.path === root.computer ? "monitor" : "home"
                                            size: index === 0 ? 18 : 13
                                            color: Theme.text
                                        }
                                        AbstractButton {
                                            id: crumb
                                            readonly property var part: parent.modelData
                                            text: part.label
                                            height: 28
                                            width: Math.min(152, contentItem.implicitWidth + 9)
                                            hoverEnabled: true
                                            contentItem: LabelText {
                                                text: crumb.text
                                                horizontalAlignment: Text.AlignHCenter
                                                font.weight: crumb.part.path === filesModel.path ? Font.DemiBold : Font.Normal
                                            }
                                            background: Rectangle {
                                                radius: 4
                                                color: crumb.hovered ? Theme.hover : "transparent"
                                            }
                                            onClicked: part.path === filesModel.path ? root.editPath() : filesModel.navigate(part.path)
                                            Destination {
                                                objectName: "files-breadcrumb-" + crumb.part.path
                                                folder: crumb.part.path
                                            }
                                            FolderTarget {
                                                directory: crumb.part.path
                                                addressPart: true
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                Field {
                    id: search
                    objectName: "files-search"
                    Layout.preferredWidth: root.compact ? 138 : Math.min(280, root.width * .29)
                    Layout.preferredHeight: 35
                    leftPadding: 40
                    rightPadding: text ? 34 : 10
                    Tool {
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        symbol: "x"
                        width: 30
                        height: 30
                        visible: search.text.length > 0
                        hint: "Clear search"
                        onClicked: {
                            search.clear();
                            root.focusContent();
                        }
                    }
                    placeholderText: root.compact ? "Search" : "Search " + filesModel.name
                    onTextChanged: if (!root.pc) filesModel.filter(text)
                    Keys.onEscapePressed: {
                        clear();
                        root.focusContent();
                    }
                    Icon {
                        x: 13
                        anchors.verticalCenter: parent.verticalCenter
                        name: "search"
                        size: 18
                        color: Theme.text
                    }
                }
            }
            Divider {
                anchors.bottom: parent.bottom
            }
        }
        Rectangle {
            id: toolbar
            objectName: "files-toolbar"
            anchors.top: pathBar.bottom
            width: parent.width
            height: root.compact ? 43 : 49
            color: ExplorerStyle.toolbar
            ContextTarget {
                objectName: "files-toolbar-context"
                onRequested: pos => root.pc ? pcMenu.present(pos) : overflow.present(pos)
            }
            RowLayout {
                visible: root.pc
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 10
                Icon { name: "monitor"; size: 20; color: Theme.tint }
                LabelText { text: "This PC"; font.weight: Font.DemiBold }
                Item { Layout.fillWidth: true }
                Tool {
                    symbol: "refresh-cw"
                    hint: "Refresh   F5"
                    text: filesModel.scanning ? "Scanning…" : "Refresh"
                    enabled: !filesModel.scanning
                    onClicked: filesModel.refresh()
                }
                Tool {
                    symbol: "ellipsis"
                    id: pcMore
                    hint: "More"
                    active: pcMenu.visible
                    onClicked: pcMenu.popup(pcMore,width-pcMenu.width,height+3)
                }
            }
            RowLayout {
                visible: !root.pc
                anchors.fill: parent
                anchors.leftMargin: root.compact ? 8 : 20
                anchors.rightMargin: anchors.leftMargin
                spacing: root.compact ? 3 : root.width < 1090 ? 6 : 10
                Tool {
                    id: newButton
                    objectName: "files-new"
                    symbol: "plus-circle"
                    hint: "New"
                    text: root.width < 600 ? "" : "New"
                    enabled: !filesModel.busy
                    dropdown: true
                    active: newMenu.visible
                    onClicked: newMenu.popup(newButton, 0, height + 3)
                }
                Sep {}
                Tool {
                    symbol: "scissors"
                    hint: "Cut   Ctrl+X"
                    text: root.wideTools ? "Cut" : ""
                    enabled: root.hasSelection && !filesModel.busy
                    onClicked: filesModel.cutSelection(root.selected)
                }
                Tool {
                    symbol: "copy"
                    hint: "Copy   Ctrl+C"
                    text: root.wideTools ? "Copy" : ""
                    enabled: root.hasSelection
                    onClicked: filesModel.copySelection(root.selected, false)
                }
                Tool {
                    symbol: "clipboard"
                    hint: "Paste   Ctrl+V"
                    text: root.wideTools ? "Paste" : ""
                    enabled: !filesModel.busy && filesModel.canPaste
                    onClicked: filesModel.paste(filesModel.path)
                }
                Tool {
                    symbol: "rename"
                    hint: "Rename   F2"
                    text: root.wideTools ? "Rename" : ""
                    enabled: root.one && !filesModel.busy
                    onClicked: operation.begin("rename")
                }
                Tool {
                    symbol: "trash"
                    hint: "Move to Trash   Del"
                    text: root.wideTools ? "Delete" : ""
                    enabled: root.hasSelection && !filesModel.busy
                    onClicked: operation.begin("trash")
                }
                Sep {}
                Tool {
                    id: sortButton
                    objectName: "files-sort"
                    symbol: "arrow-down-up"
                    hint: "Sort by " + root.sortNames[filesModel.sortColumn].toLowerCase()
                    text: root.width < 670 ? "" : "Sort"
                    dropdown: true
                    active: sortMenu.visible
                    onClicked: sortMenu.popup(sortButton, 0, height + 3)
                }
                Tool {
                    id: viewButton
                    objectName: "files-view"
                    symbol: root.mode === 5 || root.mode === 6 || root.mode === 8 ? "list" : "grid"
                    text: root.width < 560 ? "" : "View"
                    hint: "View  ·  " + root.viewNames[root.mode]
                    dropdown: true
                    active: viewMenu.visible
                    onClicked: viewMenu.popup(viewButton, 0, height + 3)
                }
                Tool {
                    objectName: "files-extract"
                    symbol: "extract"
                    visible: !!root.archiveStem && root.width >= 680
                    enabled: !filesModel.busy
                    text: root.width >= 790 ? "Extract all" : ""
                    hint: "Extract all   Ctrl+Shift+E"
                    onClicked: root.archive("extract")
                }
                Item {
                    Layout.fillWidth: true
                }
                Tool {
                    objectName: "files-drop"
                    symbol: "download"
                    text: root.width >= 960 ? "Drop" : ""
                    visible: root.width >= 770
                    hint: (root.hasSelection ? "Add to Luma Drop" : "Open Luma Drop") + "   Ctrl+Shift+D"
                    onClicked: root.collect()
                }
                Tool {
                    objectName: "files-preview"
                    symbol: "image"
                    text: root.width >= (root.archiveStem ? 1260 : 1150) ? "Preview" : ""
                    hint: "Preview pane   Alt+P"
                    visible: root.width >= 1020
                    active: root.previewEnabled
                    onClicked: root.previewEnabled = !root.previewEnabled
                }
                Tool {
                    symbol: "terminal"
                    hint: "Open terminal here"
                    visible: root.width > 562
                    onClicked: filesModel.terminal()
                }
                Tool {
                    symbol: "refresh-cw"
                    hint: "Refresh   F5"
                    onClicked: filesModel.refresh()
                }
                Tool {
                    id: more
                    symbol: "ellipsis"
                    hint: "More"
                    active: overflow.visible
                    onClicked: overflow.popup(more, width - overflow.width, height + 3)
                }
            }
            Divider {
                anchors.bottom: parent.bottom
            }
        }
        Rectangle {
            id: rail
            objectName: "files-sidebar"
            readonly property bool narrow: width < 205
            visible: root.navigationPane
            width: visible ? Math.min(Theme.options.filesSidebarWidth ?? 242, root.compact ? 164 : Math.floor(root.width * .32)) : 0
            anchors.top: toolbar.bottom
            anchors.bottom: statusBar.top
            color: ExplorerStyle.chrome
            ContextTarget {
                onRequested: pos => viewMenu.present(pos)
            }
            Rectangle {
                anchors.right: parent.right
                color: Theme.line
                width: 1
                height: parent.height
            }
            Flickable {
                id: locations
                anchors.fill: parent
                contentHeight: side.implicitHeight + 30
                SmoothWheel { view: locations }
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                Column {
                    id: side
                    x: 11
                    y: 15
                    width: parent.width - 22
                    spacing: 3
                    AbstractButton {
                        id: quickAccess
                        objectName: "files-quick-access"
                        width: side.width; height: 36
                        text: "Quick access"
                        checkable: true
                        checked: true
                        hoverEnabled: true
                        background: NavHighlight {
                            selected: false; focused: quickAccess.visualFocus; hovered: quickAccess.hovered
                        }
                        contentItem: RowLayout {
                            spacing: 6
                            Icon {
                                Layout.leftMargin: 3
                                name: quickAccess.checked ? "chevron-down" : "chevron-right"
                                size: 14; color: Theme.text
                            }
                            ExplorerPlaceArt { symbol: "star" }
                            LabelText { text: quickAccess.text; Layout.fillWidth: true }
                        }
                    }
                    Repeater {
                        model: filesModel.places
                        AbstractButton {
                            id: location
                            required property var modelData
                            readonly property bool active: filesModel.path === modelData.path
                            readonly property bool pinned: filesModel.pinnedPlaces.includes(modelData.path)
                            visible: quickAccess.checked
                            Accessible.name: modelData.label
                            width: side.width
                            height: 36
                            hoverEnabled: true
                            onClicked: filesModel.navigate(modelData.path)
                            TapHandler {
                                acceptedButtons: Qt.MiddleButton
                                onTapped: filesModel.openTab(location.modelData.path)
                            }
                            Destination {
                                objectName: "files-drop-" + location.modelData.path
                                folder: location.modelData.path
                            }
                            FolderTarget {
                                directory: location.modelData.path
                            }
                            background: NavHighlight {
                                objectName: "files-nav-mark-" + location.modelData.path
                                selected: location.active
                                focused: location.visualFocus
                                hovered: location.hovered
                            }
                            contentItem: RowLayout {
                                spacing: rail.narrow ? 4 : 8
                                PlaceIcon {
                                    objectName: "files-place-icon-" + location.modelData.path
                                    Layout.leftMargin: rail.narrow ? 6 : 35
                                    name: location.modelData.icon || "folder"
                                }
                                LabelText {
                                    text: location.modelData.label
                                    Layout.fillWidth: true
                                }
                                AbstractButton {
                                    id: pinPlace
                                    objectName: "files-pin-place-" + location.modelData.path
                                    Layout.preferredWidth: rail.narrow ? 16 : 26
                                    Layout.preferredHeight: 28
                                    Layout.rightMargin: rail.narrow ? 1 : 4
                                    hoverEnabled: true
                                    Accessible.name: (location.pinned ? "Unpin " : "Pin ") + location.modelData.label
                                    ToolTip.text: Accessible.name
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 450
                                    onClicked: filesModel.togglePlace(location.modelData.path)
                                    background: Rectangle {
                                        radius: 4
                                        color: pinPlace.hovered ? Theme.hover : "transparent"
                                        border.color: pinPlace.visualFocus ? Theme.tint : "transparent"
                                    }
                                    contentItem: Item {
                                        ExplorerPlaceArt {
                                            anchors.centerIn: parent
                                            width: 15; height: 15
                                            symbol: "pin"
                                            filled: location.pinned
                                            ink: pinPlace.hovered ? Theme.tint : Theme.muted
                                            opacity: location.pinned || pinPlace.visualFocus || pinPlace.hovered ? 1
                                                : location.hovered ? .9
                                                : ["grid","download","file","image"].includes(location.modelData.icon) ? .65 : 0
                                        }
                                    }
                                }
                            }
                        }
                    }
                    Item { width: 1; height: 4 }
                    Divider { width: side.width - 18; x: 9 }
                    Item { width: 1; height: 4 }
                    AbstractButton {
                        id: pcPlace
                        objectName: "files-this-pc"
                        width: side.width; height: 36
                        text: "This PC"
                        hoverEnabled: true
                        onClicked: filesModel.navigate(root.computer)
                        TapHandler {
                            acceptedButtons: Qt.MiddleButton
                            onTapped: filesModel.openTab(root.computer)
                        }
                        FolderTarget { directory: root.computer }
                        background: NavHighlight {
                            selected: root.pc; focused: pcPlace.visualFocus; hovered: pcPlace.hovered
                        }
                        contentItem: RowLayout {
                            spacing: 8
                            PlaceIcon {
                                objectName: "files-place-this-pc-icon"
                                Layout.leftMargin: rail.narrow ? 10 : 24
                                name: "monitor"
                                fallbackColor: root.pc ? Theme.text : Theme.tint
                            }
                            LabelText { text: pcPlace.text; Layout.fillWidth: true }
                        }
                    }
                    Repeater {
                        objectName: "files-sidebar-drives"
                        model: filesModel.drives
                        AbstractButton {
                            id: drive
                            required property var modelData
                            width: side.width
                            height: 67
                            hoverEnabled: true
                            onClicked: filesModel.navigate(modelData.path)
                            TapHandler {
                                acceptedButtons: Qt.MiddleButton
                                onTapped: filesModel.openTab(drive.modelData.path)
                            }
                            Destination {
                                objectName: "files-drop-" + drive.modelData.path
                                folder: drive.modelData.path
                            }
                            FolderTarget {
                                directory: drive.modelData.path
                            }
                            background: NavHighlight {
                                selected: filesModel.path === drive.modelData.path
                                focused: drive.visualFocus
                                hovered: drive.hovered
                            }
                            contentItem: RowLayout {
                                spacing: 11
                                PlaceIcon {
                                    objectName: "files-drive-icon-" + drive.modelData.path
                                    name: "hard-drive"
                                    size: rail.narrow ? 24 : 28
                                    Layout.leftMargin: rail.narrow ? 4 : 19
                                }
                                ColumnLayout {
                                    spacing: 7
                                    Layout.fillWidth: true
                                    Layout.rightMargin: 6
                                    LabelText {
                                        text: drive.modelData.label
                                        Layout.fillWidth: true
                                        font.pixelSize: Theme.px(14)
                                    }
                                    Rectangle {
                                        Layout.fillWidth: true
                                        height: 7
                                        color: ExplorerStyle.progress ? ExplorerStyle.track : "#2fc9c1ed"
                                        radius: ExplorerStyle.progress ? (Theme.options.filesDriveRadius ?? 4) : 4
                                        Accessible.role: Accessible.ProgressBar
                                        Accessible.name: Math.round(drive.modelData.ratio * 100) + "% used"
                                        Rectangle {
                                            width: parent.width * Math.max(0, Math.min(1, drive.modelData.ratio))
                                            height: parent.height
                                            radius: parent.radius
                                            color: ExplorerStyle.driveFill(drive.modelData.ratio)
                                        }
                                    }
                                    LabelText {
                                        text: drive.modelData.space
                                        color: Theme.muted
                                        Layout.fillWidth: true
                                        font.pixelSize: Theme.px(12)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        Rectangle {
            id: statusBar
            objectName: "files-status"
            ContextTarget {
                objectName: "files-status-context"
                onRequested: pos => viewMenu.present(pos)
            }
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            color: ExplorerStyle.toolbar
            height: root.height >= 440 && (Theme.options.filesStatus ?? true) ? 31 : 0
            visible: height > 0
            Divider {}
            Row {
                height: parent.height
                anchors.left: parent.left
                anchors.leftMargin: 18
                spacing: 18
                LabelText {
                    height: parent.height
                    text: root.pc ? computerView.summary : filesModel.count + (filesModel.count === 1 ? " item" : " items")
                    color: Theme.muted
                    font.pixelSize: Theme.px(13)
                }
                LabelText {
                    height: parent.height
                    text: root.hasSelection ? root.selected.length + " selected" : ""
                    color: Theme.muted
                    font.pixelSize: Theme.px(13)
                }
            }
            LabelText {
                anchors.right: parent.right
                anchors.rightMargin: 18
                height: parent.height
                color: Theme.tint
                font.pixelSize: Theme.px(13)
                text: filesModel.mounting ? "Mounting…" : filesModel.busy ? "Working…" : root.pc ? "" : filesModel.dragging ? "Ctrl to copy   ·   Shift to move" : root.compact ? "" : root.viewNames[root.mode]
            }
        }
        Rectangle {
            objectName: "files-canvas"
            anchors.left: rail.right
            anchors.top: toolbar.bottom
            anchors.bottom: statusBar.top
            anchors.right: preview.left
            color: ExplorerStyle.canvas
            opacity: Theme.liquid ? .12 : Theme.material ? .78 : 1
        }
        Flickable {
            id: computerView
            objectName: "files-pc-page"
            visible: root.pc
            anchors.left: rail.right
            anchors.right: parent.right
            anchors.top: toolbar.bottom
            anchors.bottom: statusBar.top
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentHeight: sections.implicitHeight + 34
            ScrollBar.vertical: ScrollBar {}
            SmoothWheel { view: computerView; step: 105*root.scrollScale }
            readonly property string query: search.text.trim().toLowerCase()
            function matches(v) {
                return !query || [v.label,v.path,v.format,v.device].join(" ").toLowerCase().includes(query);
            }
            readonly property var folders: visible ? filesModel.places.filter(v => matches(v)) : []
            readonly property var volumes: visible ? filesModel.volumes.filter(v => matches(v)) : []
            readonly property string summary: folders.length + (folders.length === 1 ? " folder" : " folders") +
                "    ·    " + volumes.length + (volumes.length === 1 ? " drive" : " drives")
            property string selectedKey: ""
            onQueryChanged: { contentY = 0; selectedKey = "" }
            onVisibleChanged: { contentY = 0; selectedKey = "" }
            Keys.onEscapePressed: selectedKey = ""
            Keys.onPressed: event => {
                if (event.modifiers || (event.key !== Qt.Key_Down && event.key !== Qt.Key_Right)) return;
                const first = folderHeading.checked && folderItems.count ? folderItems.itemAt(0)
                    : driveHeading.checked ? diskItems.itemAt(0) : null;
                if (first) first.forceActiveFocus(Qt.TabFocusReason);
                event.accepted = !!first;
            }
            ContextTarget {
                anchors.fill: undefined
                width: computerView.width
                height: Math.max(computerView.height, computerView.contentHeight)
                onRequested: pos => pcMenu.present(pos)
            }
            Column {
                id: sections
                x: root.compact ? 10 : 20; y: 12
                width: parent.width - 2*x
                spacing: 9
                GroupHeading {
                    id: folderHeading
                    text: "Folders"
                    visible: amount > 0
                    amount: computerView.folders.length
                }
                Grid {
                    width: parent.width
                    visible: folderHeading.checked && folderHeading.visible
                    columns: Math.max(1,Math.floor(width/198))
                    spacing: 6
                    Repeater {
                        id: folderItems
                        model: computerView.folders
                        PlaceTile { disk: false }
                    }
                }
                GroupHeading {
                    id: driveHeading
                    text: "Devices and drives"
                    amount: computerView.volumes.length
                }
                Grid {
                    width: parent.width
                    visible: driveHeading.checked && driveHeading.amount > 0
                    columns: Math.max(1,Math.floor(width/316))
                    spacing: 6
                    Repeater {
                        id: diskItems
                        model: computerView.volumes
                        PlaceTile { disk: true }
                    }
                }
                LabelText {
                    visible: driveHeading.checked && !driveHeading.amount
                    width: parent.width
                    height: 44
                    color: Theme.muted
                    horizontalAlignment: Text.AlignHCenter
                    text: filesModel.scanning ? "Looking for drives…" :
                        computerView.query ? "No matching drives" : "No local drives available"
                }
            }
        }
        Rectangle {
            visible: root.pc && filesModel.message.length > 0
            anchors.horizontalCenter: computerView.horizontalCenter
            anchors.bottom: computerView.bottom
            anchors.bottomMargin: 12
            width: Math.min(computerView.width - 20, pcMessage.implicitWidth + 30)
            height: 38
            radius: 7; color: Theme.panel; border.color: Theme.line
            LabelText {
                id: pcMessage
                color: Theme.panelText
                anchors.centerIn: parent
                width: parent.width - 20
                text: filesModel.message
                font.pixelSize: Theme.px(13)
            }
        }
        Item {
            id: browser
            visible: !root.pc
            anchors.left: rail.right
            anchors.top: toolbar.bottom
            anchors.right: preview.left
            anchors.bottom: statusBar.top
            clip: true
            readonly property bool vertical: root.mode <= 3
            readonly property bool secondary: root.mode === 7 || root.mode === 8
            // Resize the cell as well as the art. Marquee, hit-testing and
            // keyboard paging must all use the same geometry as the delegate.
            readonly property int nativeIcon: [110, 166, 94, 58, 23, 20, 24, 53, 59][root.mode]
            readonly property int iconSize: Math.round(nativeIcon * (Theme.options.filesIconScale ?? 100) / 100)
            readonly property int iconDelta: iconSize - nativeIcon
            readonly property int tileRow: Math.max(30, [168, 228, 154, 115, 37, 32, 39, 79, 86][root.mode] + iconDelta)
            readonly property int lineRow: root.compactRows ? 30 : (Theme.options.filesRowHeight ?? 39)
            readonly property int tilePad: vertical ? 16 : 8
            readonly property int headerHeight: 35
            readonly property int tileRows: Math.ceil(filesModel.tileCount / columns)
            readonly property int headerTop: tileRows ? tileRows * tileRow + tilePad : 0
            readonly property int listStart: headerTop + headerHeight
            readonly property int pad: root.compact || width < 620 ? 12 : 22
            readonly property int nativeCell: [146, 204, 132, 100, 165, 222, 0, 246, 0][root.mode]
            readonly property int minimumCell: nativeCell ? nativeCell + iconDelta + (!vertical && root.checkboxes ? 24 : 0) : 0
            readonly property int columns: minimumCell ? Math.max(1, Math.min(12, Math.floor((width - pad * 2) / minimumCell))) : 1
            readonly property real tileWidth: Math.min(listing.width / columns - 8, vertical ? minimumCell + (root.mode === 0 ? -5 : 2) : listing.width)
            readonly property int inset: vertical ? 8 : 2
            readonly property real tileHeight: tileRow - inset * 2
            readonly property bool hasDetails: filesModel.count > filesModel.tileCount
            readonly property bool showType: root.typeColumn && listing.width >= 610
            readonly property bool showDate: root.dateColumn && listing.width >= 415
            readonly property real typeWidth: showType ? Math.min(190, listing.width * .19) : 0
            readonly property real sizeWidth: root.sizeColumn ? Math.min(126, Math.max(73, listing.width * .13)) : 0
            readonly property real dateWidth: showDate ? Math.min(216, Math.max(137, listing.width * .225)) : 0
            readonly property real nameWidth: listing.width - sizeWidth - typeWidth - dateWidth
            readonly property real total: hasDetails ? listStart + (filesModel.count - filesModel.tileCount) * lineRow : headerTop
            // Reflow can push the item being previewed below the viewport.
            // Wait until the model and the preview pane agree on geometry.
            function revealPreview() {
                if (preview.visible && root.one && !input.pressed && !filesModel.dragging)
                    root.reveal(root.selected[0]);
            }
            onColumnsChanged: {
                filesModel.setColumns(columns);
                Qt.callLater(revealPreview);
            }
            onHeightChanged: Qt.callLater(revealPreview)
            Component.onCompleted: filesModel.setColumns(columns)
            ListView {
                id: listing
                objectName: "files-list"
                focus: true
                keyNavigationEnabled: false
                Keys.onPressed: event => root.selectWithKey(event)
                anchors.fill: parent
                anchors.leftMargin: browser.pad
                anchors.rightMargin: browser.pad
                model: filesModel
                interactive: false
                reuseItems: true
                cacheBuffer: Math.max(280, height / 2)
                currentIndex: -1
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {
                    parent: browser
                    z: 3
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                }
                delegate: Item {
                    id: row
                    required property string kind
                    required property var entries
                    required property int index
                    readonly property bool tiles: kind === "folders"
                    readonly property bool headings: kind === "headings"
                    readonly property int topPad: index === 0 && tiles ? browser.tilePad : 0
                    width: listing.width
                    height: topPad + (row.tiles ? browser.tileRow : row.headings ? browser.headerHeight : browser.lineRow)
                    function cellAt(point) {
                        for (let i = 0; i < cells.count; ++i) {
                            const cell = cells.itemAt(i);
                            if (!cell)
                                continue;
                            const area = cell.hitBox;
                            if (area.contains(area.mapFromItem(browser, point)))
                                return cell;
                        }
                        return null;
                    }
                    Repeater {
                        id: cells
                        model: row.entries
                        Item {
                            id: cell
                            required property int index
                            required property var modelData
                            readonly property bool selected: root.selection.has(modelData.position)
                            readonly property bool targeted: modelData.folder && fileDrop.containsDrag && fileDrop.over === modelData.path
                            readonly property Item hitBox: targetBox
                            readonly property Item checkBox: check
                            width: row.width / (row.tiles ? browser.columns : 1)
                            height: row.height - row.topPad
                            x: index * width
                            y: row.topPad
                            readonly property string ext: modelData.extension
                            readonly property bool picture: ["jpg", "jpeg", "gif", "webp", "png", "bmp", "tif", "tiff"].includes(ext)
                            readonly property bool vertical: row.tiles && browser.vertical
                            readonly property bool secondary: row.tiles && browser.secondary
                            readonly property int iconExtent: row.tiles ? browser.iconSize : Math.round(browser.lineRow * .64)
                            Rectangle {
                                id: targetBox
                                anchors.horizontalCenter: parent.horizontalCenter
                                y: row.tiles ? browser.inset : 2
                                width: row.tiles ? browser.tileWidth : parent.width
                                height: row.tiles ? browser.tileHeight : parent.height - 4
                                radius: ExplorerStyle.items ? ExplorerStyle.radius : 5
                                objectName: "files-entry-" + cell.modelData.position
                                color: ExplorerStyle.fill(cell.selected || cell.targeted, hover.hovered || cell.targeted)
                                border.width: cell.targeted ? 2 : 1
                                border.color: ExplorerStyle.outline(cell.selected, cell.targeted ||
                                    (root.cursorIndex === cell.modelData.position && listing.activeFocus))
                                HoverHandler {
                                    id: hover
                                }
                                ToolTip.visible: hover.hovered && !input.pressed && !filesModel.dragging && !root.dialogOpen && (entryName.truncated || entryName.text !== cell.modelData.label)
                                ToolTip.delay: 650
                                ToolTip.text: cell.modelData.label
                                Item {
                                    id: art
                                    objectName: "files-icon-" + cell.modelData.position
                                    x: cell.vertical ? (parent.width - width) / 2 : root.checkboxes ? 33 : 9
                                    y: cell.vertical ? 3 : (parent.height - height) / 2
                                    width: cell.iconExtent
                                    height: width
                                    Loader {
                                        id: folderCover
                                        anchors.fill: parent
                                        active: cell.modelData.folder && cell.iconExtent >= 44 && root.thumbnails
                                        sourceComponent: FolderArtwork {
                                            entryIndex: cell.modelData.position
                                            textEnabled: Theme.options.filesTextPreview ?? true
                                        }
                                    }
                                    Image {
                                        anchors.fill: parent
                                        visible: !folderCover.item || !folderCover.item.populated
                                        source: cell.modelData.folder ? Theme.icon("folder") : cell.modelData.archive ? Theme.icon("archive") : ""
                                        sourceSize.width: cell.iconExtent * 2
                                        fillMode: Image.PreserveAspectFit
                                    }
                                    Rectangle {
                                        id: documentIcon
                                        readonly property bool large: cell.iconExtent > 32 && !cell.modelData.folder && thumb.status !== Image.Ready
                                        visible: !cell.modelData.folder && !cell.modelData.archive
                                        anchors.centerIn: parent
                                        width: thumb.status === Image.Ready ? thumb.paintedWidth : parent.width * (large ? .73 : .85)
                                        height: thumb.status === Image.Ready ? thumb.paintedHeight : (large ? parent.height * .90 : parent.height)
                                        border.color: Theme.line
                                        color: large ? (Theme.light ? ExplorerStyle.canvas : Theme.text) : typeColor
                                        readonly property color typeColor: cell.ext === "pdf" ? "#c64359" : cell.picture ? "#344977" : ["mkv", "mov", "mp4", "webm"].includes(cell.ext) ? Theme.selection : ["docx", "doc", "odt", "txt", "md"].includes(cell.ext) ? "#345fb9" : ["xls", "xlsx", "ods", "csv"].includes(cell.ext) ? "#1f876c" : Qt.tint(Theme.panel, Qt.rgba(Theme.tint.r, Theme.tint.g, Theme.tint.b, .33))
                                        radius: Math.min(8, cell.iconExtent / 7)
                                        Loader {
                                            active: documentIcon.large
                                            anchors.fill: parent
                                            sourceComponent: Component {
                                                Item {
                                                    Repeater {
                                                        model: 3
                                                        Rectangle {
                                                            required property int index
                                                            x: parent.width * .15
                                                            y: parent.height * (.15 + index * .13)
                                                            width: parent.width * (index === 2 ? .46 : .7)
                                                            radius: height / 2
                                                            height: Math.max(2, parent.height * .045)
                                                            color: "#9897b1"
                                                        }
                                                    }
                                                    Rectangle {
                                                        y: parent.height * .575
                                                        x: -parent.width * .07
                                                        width: parent.width * .94
                                                        height: parent.height * .33
                                                        color: documentIcon.typeColor
                                                        radius: Math.max(3, height * .14)
                                                    }
                                                }
                                            }
                                        }
                                        LabelText {
                                            visible: thumb.status !== Image.Ready
                                            anchors.centerIn: parent
                                            anchors.horizontalCenterOffset: documentIcon.large ? -parent.width * .1 : 0
                                            anchors.verticalCenterOffset: documentIcon.large ? parent.height * .24 : 0
                                            text: cell.ext ? cell.ext.toUpperCase().slice(0, documentIcon.large ? 4 : 2) : "•"
                                            font.weight: Font.DemiBold
                                            font.pixelSize: Math.max(8, Math.min(28, cell.iconExtent * (documentIcon.large ? .19 : .38)))
                                            color: Theme.inkFor(documentIcon.typeColor)
                                        }
                                    }
                                    Image {
                                        id: thumb
                                        objectName: "files-thumbnail-" + cell.modelData.position
                                        anchors.fill: parent
                                        asynchronous: true
                                        source: root.thumbnails && cell.picture && !cell.modelData.folder ? cell.modelData.thumbnail : ""
                                        sourceSize: Qt.size(width * 2, height * 2)
                                        fillMode: Image.PreserveAspectFit
                                        autoTransform: true
                                    }
                                }
                                SelectionBox {
                                    id: check
                                    objectName: "files-check-" + cell.modelData.position
                                    visible: root.checkboxes
                                    x: 7
                                    y: cell.vertical ? 5 : Math.round((parent.height - height) / 2)
                                    marked: cell.selected
                                }
                                LabelText {
                                    id: entryName
                                    objectName: "files-label-" + cell.modelData.position
                                    x: cell.vertical ? 5 : art.x + art.width + 10
                                    y: cell.vertical ? art.y + art.height + 1 : cell.secondary ? (parent.height - 43) / 2 : 0
                                    height: cell.vertical ? parent.height - y - 2 : cell.secondary ? 22 : parent.height
                                    width: Math.max(0, (row.tiles ? parent.width : browser.nameWidth) - x - 6)
                                    horizontalAlignment: cell.vertical ? Text.AlignHCenter : Text.AlignLeft
                                    verticalAlignment: cell.vertical ? Text.AlignTop : Text.AlignVCenter
                                    text: root.displayLabel(cell.modelData)
                                    font.underline: root.singleClick && hover.hovered
                                    maximumLineCount: cell.vertical ? 2 : 1
                                    wrapMode: cell.vertical ? Text.Wrap : Text.NoWrap
                                    font.pixelSize: cell.vertical && root.mode < 3 ? 15 : 14
                                }
                                LabelText {
                                    visible: cell.secondary || (!row.tiles && browser.showType)
                                    x: cell.secondary ? entryName.x : browser.nameWidth + browser.dateWidth + 9
                                    y: cell.secondary ? entryName.y + 24 : 0
                                    width: cell.secondary ? entryName.width : browser.typeWidth - 12
                                    height: cell.secondary ? 19 : parent.height
                                    color: Theme.muted
                                    text: cell.secondary ? root.readableSize(cell.modelData) + (root.mode === 8 ? "  ·  " + cell.modelData.modified : "") : cell.modelData.type
                                    font.pixelSize: Theme.px(13)
                                }
                                LabelText {
                                    visible: !row.tiles && browser.showDate
                                    x: browser.nameWidth + 9
                                    width: browser.dateWidth - 12
                                    height: parent.height
                                    color: Theme.muted
                                    text: cell.modelData.modified
                                    font.pixelSize: Theme.px(13)
                                }
                                LabelText {
                                    visible: !row.tiles && root.sizeColumn
                                    x: parent.width - browser.sizeWidth
                                    width: browser.sizeWidth - 10
                                    height: parent.height
                                    color: Theme.muted
                                    horizontalAlignment: Text.AlignRight
                                    text: cell.modelData.bytes
                                    font.pixelSize: Theme.px(13)
                                }
                            }
                        }
                    }
                }
            }
            // A single sticky header shares exact column boundaries with all rows.
            Rectangle {
                id: headings
                objectName: "files-headings"
                z: 2
                x: browser.pad
                y: Math.max(0, browser.headerTop - input.scroll)
                width: listing.width
                height: browser.headerHeight
                visible: browser.hasDetails
                color: ExplorerStyle.surface
                Row {
                    Repeater {
                        model: [0, 1, 3, 2]
                        AbstractButton {
                            id: sortColumn
                            required property int index
                            required property int modelData
                            objectName: "files-column-" + modelData
                            readonly property bool sorted: filesModel.sortColumn === modelData
                            width: [browser.nameWidth, browser.dateWidth, browser.typeWidth, browser.sizeWidth][index]
                            visible: width > 0
                            height: headings.height
                            hoverEnabled: true
                            text: root.sortNames[modelData]
                            ContextTarget {
                                onRequested: pos => {
                                    columnMenu.number = sortColumn.modelData;
                                    columnMenu.present(pos);
                                }
                            }
                            onClicked: {
                                filesModel.sortOn(modelData);
                                listing.forceActiveFocus();
                            }
                            background: Rectangle {
                                color: sortColumn.hovered ? Theme.hover : "transparent"
                                Rectangle {
                                    visible: sortColumn.index > 0
                                    color: Theme.line
                                    width: 1
                                    height: parent.height - 12
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }
                            contentItem: RowLayout {
                                spacing: 4
                                AbstractButton {
                                    objectName: "files-check-all-" + sortColumn.index
                                    visible: sortColumn.index === 0 && root.checkboxes
                                    Layout.leftMargin: 7
                                    Layout.preferredWidth: 17
                                    Layout.preferredHeight: 24
                                    padding: 0
                                    Accessible.name: "Select all items"
                                    onClicked: {
                                        if (root.selected.length === filesModel.count)
                                            root.clearSelection();
                                        else
                                            root.selectAll();
                                        listing.forceActiveFocus();
                                    }
                                    contentItem: Item {
                                        SelectionBox {
                                            anchors.centerIn: parent
                                            marked: root.hasSelection
                                            partial: root.selected.length !== filesModel.count
                                        }
                                    }
                                }
                                LabelText {
                                    text: sortColumn.text
                                    Layout.leftMargin: 9
                                    Layout.fillWidth: true
                                    color: sortColumn.sorted ? Theme.text : Theme.muted
                                    font.pixelSize: Theme.px(13)
                                    horizontalAlignment: sortColumn.modelData === 2 ? Text.AlignRight : Text.AlignLeft
                                }
                                Icon {
                                    visible: sortColumn.sorted
                                    name: filesModel.descending ? "chevron-down" : "chevron-up"
                                    size: 13
                                    color: Theme.tint
                                }
                                Item {
                                    Layout.preferredWidth: 6
                                }
                            }
                        }
                    }
                }
                Divider {
                    anchors.bottom: parent.bottom
                }
            }
            LabelText {
                visible: !filesModel.count
                anchors.centerIn: parent
                color: Theme.muted
                text: search.text ? "No matching items" : "This folder is empty"
            }
            MouseArea {
                id: input
                objectName: "files-input"
                // Wayland delivers the final button release to the drag grab,
                // not necessarily this window. Release MouseArea's local grab
                // as the native drag starts. Destination stays active beside it.
                visible: !filesModel.dragging
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton | Qt.BackButton | Qt.ForwardButton
                preventStealing: true
                property point origin
                property int pressedIndex: -1
                property bool tracking: false
                property bool openOnRelease: false
                readonly property bool holdingFiles: (tracking && pressedIndex >= 0) || filesModel.dragging
                onHoldingFilesChanged: filesModel.holdDirectoryRefresh(holdingFiles)
                property bool marquee: false
                property bool deferred: false
                property var before: []
                readonly property real scroll: listing.contentY - listing.originY
                readonly property rect box: Qt.rect(Math.min(origin.x, mouseX), Math.min(origin.y, mouseY + scroll), Math.abs(mouseX - origin.x), Math.abs(mouseY + scroll - origin.y))
                function rowAt(x, y) {
                    const p = mapToItem(listing.contentItem, x, y);
                    return listing.itemAt(p.x, p.y);
                }
                function cellAt(x, y) {
                    const row = rowAt(x, y);
                    return row ? row.cellAt(Qt.point(x, y)) : null;
                }
                function entryAt(x, y) {
                    const cell = cellAt(x, y);
                    return cell ? cell.modelData : null;
                }
                function onCheck(cell, x, y) {
                    if (!root.checkboxes || !cell)
                        return false;
                    const check = cell.checkBox;
                    const local = check.mapFromItem(input, x, y);
                    return local.x >= -3 && local.y >= -3 && local.x < check.width + 3 && local.y < check.height + 3;
                }
                function resetPress() {
                    openOnRelease = false;
                    tracking = false;
                    marquee = false;
                    deferred = false;
                    pressedIndex = -1;
                    before = [];
                }
                function scrollBy(delta) {
                    glide.stop();
                    listing.contentY = listing.originY + Math.max(0, Math.min(browser.total - listing.height, scroll + delta));
                }
                function updateMarquee() {
                    // Evaluate the content rectangle, including rows scrolled out of view.
                    const left = box.x - browser.pad;
                    const right = left + Math.max(1, box.width);
                    const bottom = box.y + Math.max(1, box.height);
                    const next = new Set(before);
                    if (left < listing.width && right > 0) {
                        const cell = listing.width / browser.columns;
                        const tile = browser.tileWidth;
                        const start = Math.max(0, Math.floor((box.y - browser.tilePad) / browser.tileRow));
                        for (let r = start; r < browser.tileRows; ++r) {
                            const y = browser.tilePad + r * browser.tileRow + browser.inset;
                            if (y >= bottom)
                                break;
                            if (y + browser.tileHeight <= box.y)
                                continue;
                            for (let c = 0; c < browser.columns; ++c) {
                                const i = r * browser.columns + c;
                                const x = c * cell + (cell - tile) / 2;
                                if (i < filesModel.tileCount && x < right && x + tile > left)
                                    next.add(i);
                            }
                        }
                        const first = Math.max(0, Math.floor((box.y - browser.listStart) / browser.lineRow));
                        for (let r = first; r < filesModel.count - filesModel.tileCount; ++r) {
                            const y = browser.listStart + r * browser.lineRow;
                            if (y + 2 >= bottom)
                                break;
                            if (y + browser.lineRow - 2 > box.y)
                                next.add(r + filesModel.tileCount);
                        }
                    }
                    root.selected = Array.from(next);
                    if (root.selected.length > 0) {
                        root.pivot = root.selected[0];
                        root.cursorIndex = root.selected[root.selected.length - 1];
                    }
                }
                onPressed: mouse => {
                    afterglow.clear();
                    resetPress();
                    listing.forceActiveFocus();
                    if (mouse.button === Qt.BackButton || mouse.button === Qt.ForwardButton) {
                        filesModel.step(mouse.button === Qt.BackButton ? -1 : 1);
                        return;
                    }
                    const cell = cellAt(mouse.x, mouse.y);
                    const entry = cell ? cell.modelData : null;
                    const index = entry ? entry.position : -1;
                    glide.stop();
                    if (mouse.button === Qt.RightButton) {
                        if (index < 0 || !root.selection.has(index))
                            root.choose(index, 0);
                        return;
                    }
                    if (mouse.button === Qt.MiddleButton) {
                        if (entry && entry.folder)
                            root.openInTab(index);
                        return;
                    }
                    if (onCheck(cell, mouse.x, mouse.y)) {
                        root.choose(index, mouse.modifiers | Qt.ControlModifier);
                        return;
                    }
                    origin = Qt.point(mouse.x, mouse.y + scroll);
                    tracking = true;
                    pressedIndex = index;
                    before = (mouse.modifiers & Qt.ControlModifier) ? root.selected : [];
                    // Preserve a multi-selection until a click ends without a drag.
                    deferred = index >= 0 && root.selection.has(index) && !(mouse.modifiers & Qt.ShiftModifier);
                    if (!deferred)
                        root.choose(index, mouse.modifiers);
                }
                onPositionChanged: mouse => {
                    if (!tracking || !pressed || !(pressedButtons & Qt.LeftButton))
                        return;
                    const distance = Math.abs(mouse.x - origin.x) + Math.abs(mouse.y + scroll - origin.y);
                    if (!marquee && distance < Qt.styleHints.startDragDistance)
                        return;
                    if (pressedIndex >= 0) {
                        resetPress();
                        if (!filesModel.busy && root.hasSelection)
                            filesModel.startDrag(root.selected, root, Theme.panel, Theme.tint);
                        return;
                    }
                    marquee = true;
                    updateMarquee();
                }
                onReleased: mouse => {
                    if (marquee && mouse.button === Qt.LeftButton)
                        afterglow.fade(box);
                    if (mouse.button === Qt.RightButton) {
                        context.present(mapToItem(root.contentItem, mouse.x, mouse.y));
                    } else if (mouse.button === Qt.LeftButton && tracking && !marquee) {
                        if (deferred)
                            root.choose(pressedIndex, mouse.modifiers);
                        // Modifier clicks, checkbox presses and drag releases
                        // must never open a file, even in single-click mode.
                        if ((root.singleClick || openOnRelease) && !mouse.modifiers && pressedIndex >= 0) {
                            const entry = entryAt(mouse.x, mouse.y);
                            if (entry && entry.position === pressedIndex)
                                filesModel.openEntry(pressedIndex);
                        }
                    }
                    resetPress();
                }
                onCanceled: resetPress()
                onDoubleClicked: mouse => {
                    if (mouse.button !== Qt.LeftButton)
                        return;
                    // Preserve the second release. A rapid select-then-drag
                    // cancels activation as soon as the drag threshold is met.
                    mouse.accepted = false;
                    openOnRelease = !root.singleClick && !mouse.modifiers;
                }
                onWheel: wheel => {
                    const angle = wheel.angleDelta.y;
                    const pixel = wheel.pixelDelta.y;
                    if (!angle && !pixel)
                        return;
                    if (wheel.modifiers & Qt.ControlModifier) {
                        const levels = [6, 5, 4, 3, 2, 1];
                        const current = root.mode === 0 ? 4 : Math.max(0, levels.indexOf(root.mode));
                        root.setView(levels[Math.max(0, Math.min(levels.length - 1, current + ((angle || pixel) > 0 ? 1 : -1)))]);
                        return;
                    }
                    glide.scroll(wheel, marquee);
                    if (marquee)
                        updateMarquee();
                }
                SmoothWheel {
                    id: glide
                    view: listing
                    automatic: false
                    extent: browser.total
                    step: 180 * root.scrollScale
                }
                Rectangle {
                    objectName: "files-marquee"
                    visible: input.marquee
                    x: input.box.x
                    y: input.box.y - input.scroll
                    width: input.box.width
                    height: input.box.height
                    color: afterglow.color
                    border.color: afterglow.border.color
                }
                // Freeze the content-space rectangle at release. The live
                // marquee can immediately start a new selection or file drag.
                Rectangle {
                    id: afterglow
                    objectName: "files-marquee-fade"
                    property rect region
                    readonly property color tint: Theme.options.marqueeColor || Theme.accent
                    color: Qt.alpha(tint, .24)
                    border.color: Theme.options.marqueeColor ? tint : Theme.tint
                    x: region.x
                    y: region.y - input.scroll
                    width: region.width
                    height: region.height
                    visible: opacity > 0
                    opacity: 0
                    function clear() {
                        dissolve.stop();
                        opacity = 0;
                    }
                    function fade(box) {
                        if (!Theme.animations || !(Theme.options.marqueeFade ?? true))
                            return;
                        region = box;
                        opacity = 1;
                        dissolve.duration = Theme.ms(Theme.options.marqueeDuration ?? 220);
                        dissolve.start();
                    }
                    NumberAnimation {
                        id: dissolve
                        target: afterglow
                        property: "opacity"
                        to: 0
                        easing.type: Easing.OutQuad
                    }
                    Connections {
                        target: root
                        function onActiveChanged() {
                            if (!root.active && dissolve.running && (Theme.options.marqueeInactive ?? true)) {
                                dissolve.stop();
                                dissolve.duration = Math.round(dissolve.duration * Math.sqrt(afterglow.opacity) / 4);
                                dissolve.start();
                            }
                        }
                    }
                }
                Timer {
                    interval: 30
                    repeat: true
                    readonly property real y: fileDrop.containsDrag ? fileDrop.drag.y : input.mouseY
                    running: (fileDrop.containsDrag || input.marquee) && (y < 20 || y > input.height - 20)
                    onTriggered: {
                        input.scrollBy(y < 20 ? -13 : 13);
                        if (input.marquee)
                            input.updateMarquee();
                    }
                }
            }
            Destination {
                id: fileDrop
                objectName: "files-drop-area"
                folder: filesModel.path
                browserArea: true
            }
            Rectangle {
                visible: filesModel.message.length > 0
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 12
                width: Math.min(parent.width - 20, msg.implicitWidth + 30)
                height: 38
                radius: 7
                color: Theme.panel
                border.color: Theme.line
                LabelText {
                    id: msg
                    color: Theme.panelText
                    anchors.centerIn: parent
                    width: parent.width - 20
                    text: filesModel.message
                    font.pixelSize: Theme.px(13)
                }
            }
        }
        Rectangle {
            id: preview
            objectName: "files-preview-pane"
            readonly property var entry: visible && root.one ? filesModel.properties(root.selected[0]) : ({})
            readonly property bool textEnabled: Theme.options.filesTextPreview ?? true
            property int request: 0
            property var sample: ({})
            readonly property bool textReady: typeof sample.text === "string"
            anchors.top: toolbar.bottom
            anchors.bottom: statusBar.top
            anchors.right: parent.right
            visible: !root.pc && root.previewEnabled && !root.compact
            width: visible ? Math.min(352, root.width * .28) : 0
            color: Qt.alpha(ExplorerStyle.preview, ExplorerStyle.previewLight !== Theme.light ? .97 : Theme.liquid ? .47 : .80)
            clip: true

            function refresh() {
                if (!content || !delay) return;
                request = 0;
                sample = {};
                scrollPreview.stop();
                content.contentY = 0;
                delay.stop();
                if (textEnabled && entry.path && !entry.folder && !entry.thumbnail)
                    delay.start();
            }
            onEntryChanged: refresh()
            onTextEnabledChanged: refresh()
            onVisibleChanged: if (visible) Qt.callLater(browser.revealPreview)
            Component.onCompleted: refresh()
            Timer {
                id: delay
                // Rapid keyboard selection should only read the final item.
                interval: 95
                onTriggered: if (preview.visible && root.one)
                    preview.request = filesModel.previewText(root.selected[0])
            }
            Connections {
                target: filesModel
                function onPreviewReady(token, data) {
                    if (preview.request === token && preview.visible && preview.textEnabled)
                        preview.sample = data;
                }
            }
            Rectangle {
                width: 1
                height: parent.height
                color: ExplorerStyle.previewLine
            }
            LabelText {
                x: 17
                height: 44
                text: "Preview"
                color: ExplorerStyle.previewText
                font.weight: Font.DemiBold
            }
            Tool {
                anchors.right: parent.right
                anchors.rightMargin: 8
                y: 5
                symbol: "x"
                hint: "Close preview"
                ink: ExplorerStyle.previewText
                onClicked: root.previewEnabled = false
            }
            Flickable {
                id: content
                anchors.fill: parent
                anchors.topMargin: 44
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                contentWidth: width
                contentHeight: stack.height + 20
                ScrollBar.vertical: ScrollBar {}
                SmoothWheel { id: scrollPreview; view: content }
                Column {
                    id: stack
                    x: 16; y: 3
                    width: Math.max(1, content.width - 32)
                    spacing: 8
                    Rectangle {
                        visible: !preview.textReady
                        width: parent.width
                        height: Math.max(88, Math.min(260, preview.height * .39))
                        color: Qt.alpha(ExplorerStyle.previewText, .045)
                        radius: 8
                        border.color: ExplorerStyle.previewLine
                        Image {
                            id: previewImage
                            objectName: "files-preview-image"
                            anchors.fill: parent
                            anchors.margins: preview.entry.folder ? 18 : 7
                            source: preview.entry.thumbnail || (preview.entry.folder ? Theme.icon("folder") : "")
                            sourceSize: Qt.size(660, 600)
                            asynchronous: true
                            autoTransform: true
                            fillMode: Image.PreserveAspectFit
                            visible: previewImage.status === Image.Ready
                        }
                        Icon {
                            visible: !previewImage.visible
                            anchors.centerIn: parent
                            name: !root.hasSelection ? "image" : !root.one ? "copy" :
                                  preview.entry.archive ? "archive" :
                                  ["wav","mp3","flac"].includes(preview.entry.extension) ? "music" : "file"
                            size: 46
                            color: root.hasSelection && ExplorerStyle.previewLight === Theme.light ? Theme.tint : ExplorerStyle.previewMuted
                        }
                    }
                    LabelText {
                        topPadding: 5
                        color: ExplorerStyle.previewText
                        width: parent.width
                        font.weight: Font.DemiBold
                        text: preview.entry.label || (root.hasSelection ? root.selected.length + " selected" : "Select a file to preview")
                        wrapMode: Text.Wrap
                        maximumLineCount: 3
                    }
                    LabelText {
                        width: parent.width
                        text: root.readableSize(preview.entry)
                        color: ExplorerStyle.previewMuted
                        font.pixelSize: Theme.px(13)
                        visible: !!text
                        wrapMode: Text.Wrap
                    }
                    LabelText {
                        width: parent.width
                        text: preview.entry.modified || ""
                        color: ExplorerStyle.previewMuted
                        font.pixelSize: Theme.px(13)
                        visible: !!text
                    }
                    Rectangle {
                        visible: preview.textReady
                        width: parent.width
                        height: bodyText.implicitHeight + 24
                        radius: 7
                        border.color: ExplorerStyle.previewLine
                        color: Qt.alpha(ExplorerStyle.previewText, .05)
                        Text {
                            id: bodyText
                            objectName: "files-preview-text"
                            x: 12; y: 12
                            width: Math.max(1, parent.width - 24)
                            color: ExplorerStyle.previewText
                            font.family: typeof lumaFonts !== "undefined" ? lumaFonts.monoFamily : "monospace"
                            font.pixelSize: Theme.px(13)
                            lineHeight: 1.28
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            text: preview.sample.text || (preview.textReady ? "Empty file" : "")
                        }
                    }
                    LabelText {
                        width: parent.width
                        text: "Preview limited to 12 KiB"
                        visible: !!preview.sample.truncated
                        color: ExplorerStyle.previewMuted
                        font.pixelSize: Theme.px(12)
                    }
                }
            }
            ContextTarget {
                anchors.topMargin: 44
                onRequested: pos => context.present(pos)
            }
        }
        Commands {
            id: newMenu
            Command {
                objectName: "files-new-folder"
                symbol: "folder"
                text: "Folder"
                keys: "Ctrl+Shift+N"
                onTriggered: operation.begin("new")
            }
            Command {
                objectName: "files-new-file"
                symbol: "file"
                text: "Text document"
                keys: "Ctrl+Shift+F"
                onTriggered: operation.begin("file")
            }
        }
        Commands {
            id: sortMenu
            objectName: "files-sort-menu"
            Command {
                objectName: "files-sort-0"
                symbol: filesModel.sortColumn === 0 ? "check" : ""
                text: root.sortNames[0]
                onTriggered: filesModel.setSort(0, filesModel.descending)
            }
            Command {
                objectName: "files-sort-1"
                symbol: filesModel.sortColumn === 1 ? "check" : ""
                text: root.sortNames[1]
                onTriggered: filesModel.setSort(1, filesModel.descending)
            }
            Command {
                objectName: "files-sort-3"
                symbol: filesModel.sortColumn === 3 ? "check" : ""
                text: root.sortNames[3]
                onTriggered: filesModel.setSort(3, filesModel.descending)
            }
            Command {
                objectName: "files-sort-2"
                symbol: filesModel.sortColumn === 2 ? "check" : ""
                text: root.sortNames[2]
                onTriggered: filesModel.setSort(2, filesModel.descending)
            }
            MenuDivider {}
            Command {
                objectName: "files-ascending"
                symbol: !filesModel.descending ? "check" : ""
                text: "Ascending"
                onTriggered: filesModel.setSort(filesModel.sortColumn, false)
            }
            Command {
                objectName: "files-descending"
                symbol: filesModel.descending ? "check" : ""
                text: "Descending"
                onTriggered: filesModel.setSort(filesModel.sortColumn, true)
            }
        }
        Commands {
            id: viewMenu
            objectName: "files-view-menu"
            width: 282
            ModeChoice {
                number: 1
            }
            ModeChoice {
                number: 2
            }
            ModeChoice {
                number: 3
            }
            ModeChoice {
                number: 4
            }
            ModeChoice {
                number: 5
            }
            ModeChoice {
                number: 6
            }
            ModeChoice {
                number: 7
            }
            ModeChoice {
                number: 8
            }
            ModeChoice {
                number: 0
            }
            MenuDivider {}
            Command {
                objectName: "files-toggle-compact"
                symbol: root.compactRows ? "check" : ""
                text: "Compact rows"
                enabled: root.mode === 0 || root.mode === 6
                onTriggered: root.compactRows = !root.compactRows
            }
            MenuDivider {}
            Command {
                objectName: "files-toggle-preview"
                symbol: preview.visible ? "check" : ""
                text: "Preview pane"
                keys: "Alt+P"
                enabled: !root.compact
                onTriggered: root.previewEnabled = !root.previewEnabled
            }
            Command {
                objectName: "files-toggle-navigation"
                symbol: root.navigationPane ? "check" : ""
                text: "Navigation pane"
                onTriggered: root.navigationPane = !root.navigationPane
            }
            Command {
                symbol: filesModel.showHidden ? "check" : ""
                text: "Hidden items"
                keys: "Ctrl+H"
                onTriggered: filesModel.toggleHidden()
            }
        }
        Commands {
            id: pcMenu
            Command {
                text: "Open in new tab"
                symbol: "plus"
                onTriggered: filesModel.openTab(root.computer)
            }
            Command {
                text: "Refresh"
                keys: "F5"
                symbol: "refresh-cw"
                onTriggered: filesModel.refresh()
            }
            Command {
                text: "Navigation pane"
                symbol: root.navigationPane ? "check" : ""
                onTriggered: root.navigationPane = !root.navigationPane
            }
        }
        Commands {
            id: overflow
            Command {
                objectName: "files-overflow-drop"
                symbol: "download"
                text: "Luma Drop"
                keys: "Ctrl+Shift+D"
                onTriggered: filesModel.showDrop([])
            }
            Command {
                objectName: "files-overflow-pc"
                symbol: "monitor"
                text: "This PC"
                onTriggered: filesModel.navigate(root.computer)
            }
            Command {
                objectName: "files-overflow-view"
                symbol: "grid"
                text: "View"
                keys: "›"
                onTriggered: Qt.callLater(() => viewMenu.popup(viewButton, 0, viewButton.height + 3))
            }
            Command {
                objectName: "files-overflow-sort"
                symbol: "arrow-down-up"
                text: "Sort by"
                keys: "›"
                onTriggered: Qt.callLater(() => sortMenu.popup(sortButton, 0, sortButton.height + 3))
            }
            MenuDivider {}
            Command {
                symbol: "file"
                text: "Properties"
                keys: "Alt+Enter"
                enabled: root.selected.length <= 1
                onTriggered: info.showProperties()
            }
            Command {
                symbol: "folder"
                text: "Copy as path"
                keys: "Ctrl+Shift+C"
                onTriggered: filesModel.copySelection(root.selected, true)
            }
            Command {
                symbol: "list"
                text: "Select all"
                keys: "Ctrl+A"
                onTriggered: root.selectAll()
            }
            Command {
                symbol: "grid"
                text: "Invert selection"
                enabled: filesModel.count > 0
                onTriggered: root.invertSelection()
            }
            Command {
                symbol: "x"
                text: "Select none"
                keys: "Esc"
                enabled: root.hasSelection
                onTriggered: root.clearSelection()
            }
            Command {
                symbol: filesModel.showHidden ? "check" : "file"
                text: "Show hidden files"
                keys: "Ctrl+H"
                onTriggered: filesModel.toggleHidden()
            }
            Command {
                symbol: "terminal"
                text: "Open in Terminal"
                onTriggered: filesModel.terminal()
            }
        }
        Commands {
            id: tabMenu
            property int number: -1
            property string directory
            Command {
                objectName: "files-tab-duplicate"
                symbol: "restore"
                text: "Duplicate tab"
                onTriggered: filesModel.duplicateTab(tabMenu.number)
            }
            Command {
                symbol: "square"
                text: "Open in new window"
                onTriggered: filesModel.openWindow(tabMenu.directory)
            }
            Command {
                objectName: "files-tab-copy"
                symbol: "copy"
                text: "Copy path"
                onTriggered: filesModel.copyPath(tabMenu.directory)
            }
            MenuDivider {}
            Command {
                objectName: "files-tab-close"
                symbol: "x"
                text: "Close tab"
                keys: tabMenu.number === filesModel.currentTab ? "Ctrl+W" : ""
                onTriggered: root.closeTab(tabMenu.number)
            }
            Command {
                objectName: "files-tab-close-others"
                symbol: ""
                text: "Close other tabs"
                enabled: filesModel.tabs.length > 1
                onTriggered: filesModel.closeAdjacentTabs(tabMenu.number, false)
            }
            Command {
                objectName: "files-tab-close-right"
                symbol: ""
                text: "Close tabs to the right"
                enabled: tabMenu.number + 1 < filesModel.tabs.length
                onTriggered: filesModel.closeAdjacentTabs(tabMenu.number, true)
            }
        }
        Commands {
            id: locationMenu
            property string directory
            readonly property bool local: directory !== root.computer
            property bool addressPart: false
            Command {
                objectName: "files-location-open"
                symbol: "arrow-right"
                text: "Open"
                onTriggered: filesModel.navigate(locationMenu.directory)
            }
            Command {
                objectName: "files-location-tab"
                symbol: "plus"
                text: "Open in new tab"
                onTriggered: filesModel.openTab(locationMenu.directory)
            }
            Command {
                symbol: "square"
                text: "Open in new window"
                onTriggered: filesModel.openWindow(locationMenu.directory)
            }
            Command {
                objectName: "files-location-edit"
                visible: locationMenu.addressPart
                symbol: "rename"
                text: "Edit address"
                keys: "Alt+D"
                onTriggered: Qt.callLater(root.editPath)
            }
            MenuDivider { visible: locationMenu.local }
            Command {
                objectName: "files-location-copy"
                symbol: "copy"
                text: "Copy path"
                onTriggered: filesModel.copyPath(locationMenu.directory)
            }
            Command {
                visible: locationMenu.local
                objectName: "files-location-paste"
                symbol: "clipboard"
                text: "Paste into folder"
                enabled: !filesModel.busy && filesModel.canPaste
                onTriggered: filesModel.paste(locationMenu.directory)
            }
            PinCommand {
                visible: locationMenu.local
                objectName: "files-location-pin"
                directory: locationMenu.directory
            }
            MenuDivider { visible: locationMenu.local }
            Command {
                visible: locationMenu.local
                symbol: "terminal"
                text: "Open in Terminal"
                onTriggered: filesModel.terminalAt(locationMenu.directory)
            }
            Command {
                visible: locationMenu.local
                objectName: "files-location-properties"
                symbol: "file"
                text: "Properties"
                onTriggered: info.showFolder(locationMenu.directory)
            }
        }
        Commands {
            id: columnMenu
            property int number: 0
            Command {
                objectName: "files-column-asc"
                symbol: "arrow-up"
                text: "Sort ascending"
                onTriggered: filesModel.setSort(columnMenu.number, false)
            }
            Command {
                objectName: "files-column-desc"
                symbol: "arrow-down"
                text: "Sort descending"
                onTriggered: filesModel.setSort(columnMenu.number, true)
            }
            MenuDivider {}
            Command {
                objectName: "files-column-date"
                symbol: root.dateColumn ? "check" : ""
                text: "Date modified"
                enabled: listing.width >= 415
                onTriggered: root.dateColumn = !root.dateColumn
            }
            Command {
                objectName: "files-column-type"
                symbol: root.typeColumn ? "check" : ""
                text: "Type"
                enabled: listing.width >= 610
                onTriggered: root.typeColumn = !root.typeColumn
            }
            Command {
                objectName: "files-column-size"
                symbol: root.sizeColumn ? "check" : ""
                text: "Size"
                onTriggered: root.sizeColumn = !root.sizeColumn
            }
            MenuDivider {}
            Command {
                objectName: "files-column-reset"
                symbol: "refresh-cw"
                text: "Restore columns"
                enabled: !root.dateColumn || !root.typeColumn || !root.sizeColumn
                onTriggered: root.dateColumn = root.typeColumn = root.sizeColumn = true
            }
        }
        Commands {
            id: transferMenu
            objectName: "files-transfer-menu"
            width: 258
            Command {
                objectName: "files-copy-to"
                symbol: "copy"
                text: "Copy to folder…"
                onTriggered: root.pickFolder(false)
            }
            Command {
                objectName: "files-move-to"
                symbol: "arrow-right"
                text: "Move to folder…"
                onTriggered: root.pickFolder(true)
            }
            Command {
                objectName: "files-duplicate"
                symbol: "restore"
                text: "Duplicate"
                onTriggered: filesModel.transferTo(filesModel.selectionUrls(root.selected), filesModel.directoryUrl, false)
            }
            Command {
                objectName: "files-shortcut"
                symbol: "link"
                text: "Create shortcut"
                visible: root.one
                onTriggered: filesModel.createShortcut(root.selected[0])
            }
        }
        Commands {
            id: context
            objectName: "files-context"
            width: root.archiveStem ? 320 : 294
            readonly property string directory: root.singleFolder ? filesModel.entryPath(root.selected[0]) : filesModel.path
            Command {
                objectName: "files-context-view"
                symbol: "grid"
                text: "View"
                keys: "›"
                visible: !root.hasSelection
                onTriggered: Qt.callLater(() => viewMenu.present(context.position))
            }
            Command {
                objectName: "files-context-sort"
                symbol: "arrow-down-up"
                text: "Sort by"
                keys: "›"
                visible: !root.hasSelection
                onTriggered: Qt.callLater(() => sortMenu.present(context.position))
            }
            Command {
                objectName: "files-context-open"
                symbol: "arrow-right"
                text: "Open"
                keys: "Enter"
                visible: root.one
                onTriggered: filesModel.openEntry(root.selected[0])
            }
            Command {
                objectName: "files-context-peek"
                symbol: "image"
                text: "Luma Peek"
                keys: "Space"
                visible: root.one
                onTriggered: peek.showItem(root.selected[0])
            }
            Command {
                objectName: "files-context-drop"
                symbol: "download"
                text: "Add to Luma Drop"
                keys: "Ctrl+Shift+D"
                visible: root.hasSelection
                onTriggered: root.collect()
            }
            Command {
                objectName: "files-context-extract"
                symbol: "extract"
                text: "Extract all…"
                keys: "Ctrl+Shift+E"
                visible: !!root.archiveStem
                enabled: !filesModel.busy
                onTriggered: root.archive("extract")
            }
            Command {
                objectName: "files-context-here"
                symbol: "download"
                text: "Extract here"
                visible: !!root.archiveStem
                enabled: !filesModel.busy
                onTriggered: root.archive("here")
            }
            Command {
                objectName: "files-context-quick"
                symbol: "folder"
                text: "Extract to “" + root.archiveStem + "”"
                visible: !!root.archiveStem
                enabled: !filesModel.busy
                onTriggered: root.archive("quick")
            }
            Command {
                objectName: "files-context-open-with"
                symbol: "grid"
                text: "Open with…"
                visible: root.singleFile
                onTriggered: chooser.choose(filesModel.entryPath(root.selected[0]), root.pickedName)
            }
            Command {
                objectName: "files-context-background"
                symbol: "image"
                text: "Set as desktop background"
                visible: root.imageFile
                onTriggered: filesModel.notice(lumaAppearance.setWallpaper(filesModel.selectionUrls(root.selected)[0])
                    ? "Desktop background updated." : lumaAppearance.error)
            }
            Command {
                objectName: "files-context-font"
                symbol: "font"
                text: root.one ? "Install font for me" : "Install fonts for me"
                visible: root.fontFiles
                onTriggered: filesModel.notice(lumaFonts.importFiles(filesModel.selectionUrls(root.selected)))
            }
            Command {
                objectName: "files-context-tab"
                symbol: "plus"
                text: "Open in new tab"
                visible: root.singleFolder
                onTriggered: root.openInTab(root.selected[0])
            }
            Command {
                symbol: "square"
                text: "Open in new window"
                visible: root.singleFolder
                onTriggered: filesModel.newWindowAt(root.selected[0])
            }
            Command {
                objectName: "files-context-refresh"
                symbol: "refresh-cw"
                text: "Refresh"
                keys: "F5"
                visible: !root.hasSelection
                onTriggered: filesModel.refresh()
            }
            MenuDivider {
                visible: root.selected.length <= 1
            }
            Command {
                objectName: "files-context-cut"
                symbol: "scissors"
                text: "Cut"
                keys: "Ctrl+X"
                visible: root.hasSelection
                enabled: !filesModel.busy
                onTriggered: filesModel.cutSelection(root.selected)
            }
            Command {
                objectName: "files-context-copy"
                symbol: "copy"
                text: "Copy"
                keys: "Ctrl+C"
                visible: root.hasSelection
                onTriggered: filesModel.copySelection(root.selected, false)
            }
            Command {
                objectName: "files-context-paste"
                symbol: "clipboard"
                text: root.singleFolder ? "Paste into folder" : "Paste"
                keys: root.singleFolder ? "" : "Ctrl+V"
                visible: !root.hasSelection || root.singleFolder
                enabled: !filesModel.busy && filesModel.canPaste
                onTriggered: filesModel.paste(context.directory)
            }
            Command {
                symbol: "rename"
                text: "Rename"
                keys: "F2"
                visible: root.one
                enabled: !filesModel.busy
                onTriggered: operation.begin("rename")
            }
            Command {
                objectName: "files-context-path"
                symbol: "folder"
                text: "Copy as path"
                keys: "Ctrl+Shift+C"
                onTriggered: filesModel.copySelection(root.selected, true)
            }
            Command {
                objectName: "files-context-zip"
                symbol: "archive"
                text: "Compress to ZIP…"
                keys: "Ctrl+Shift+Z"
                visible: root.hasSelection
                enabled: !filesModel.busy
                onTriggered: root.archive("zip")
            }
            Command {
                objectName: "files-context-transfer"
                symbol: "arrow-right"
                text: root.one ? "Copy, move or create shortcut" : "Copy, move or duplicate"
                keys: "›"
                visible: root.hasSelection
                enabled: !filesModel.busy
                onTriggered: Qt.callLater(() => transferMenu.present(context.position))
            }
            Command {
                objectName: "files-context-trash"
                symbol: "trash"
                text: "Move to Trash"
                keys: "Del"
                visible: root.hasSelection
                enabled: !filesModel.busy
                onTriggered: operation.begin("trash")
            }
            Command {
                objectName: "files-context-select-all"
                symbol: "list"
                text: "Select all"
                keys: "Ctrl+A"
                enabled: filesModel.count > 0
                visible: !root.hasSelection
                onTriggered: root.selectAll()
            }
            Command {
                objectName: "files-context-new"
                symbol: "plus-circle"
                text: "New folder"
                keys: "Ctrl+Shift+N"
                visible: !root.hasSelection
                enabled: !filesModel.busy
                onTriggered: operation.begin("new")
            }
            Command {
                objectName: "files-context-new-text"
                symbol: "file"
                text: "New text document"
                visible: !root.hasSelection
                keys: "Ctrl+Shift+F"
                enabled: !filesModel.busy
                onTriggered: operation.begin("file")
            }
            MenuDivider {
                visible: root.selected.length <= 1
            }
            PinCommand {
                objectName: "files-context-pin"
                visible: root.singleFolder || !root.hasSelection
                directory: context.directory
            }
            Command {
                symbol: "terminal"
                text: "Open in Terminal"
                visible: !root.hasSelection || root.singleFolder
                onTriggered: filesModel.terminalAt(context.directory)
            }
            Command {
                objectName: "files-context-properties"
                symbol: "file"
                text: "Properties"
                keys: "Alt+Enter"
                onTriggered: info.showProperties()
            }
        }
        Dialog {
            id: info
            objectName: "files-properties"
            property var dataMap: ({})
            function showProperties() {
                if (!root.hasSelection) {
                    showFolder(filesModel.path);
                    return;
                }
                dataMap = root.one ? filesModel.properties(root.selected[0]) : filesModel.selectionProperties(root.selected);
                if (dataMap.label)
                    open();
            }
            function showFolder(directory) {
                dataMap = filesModel.folderProperties(directory);
                if (dataMap.label)
                    open();
            }
            anchors.centerIn: parent
            width: Math.min(436, body.width - 36)
            height: Math.min(body.height - 24, fields.implicitHeight + 126)
            modal: true
            focus: true
            padding: 18
            onClosed: listing.forceActiveFocus()
            background: Rectangle {
                color: Theme.panel
                border.color: Theme.rim
                radius: 10
            }
            contentItem: ColumnLayout {
                spacing: 10
                LabelText {
                    color: Theme.panelText
                    text: (info.dataMap.label || "") + " properties"
                    font.weight: Font.DemiBold
                    font.pixelSize: Theme.px(17)
                    Layout.fillWidth: true
                }
                Flickable {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentHeight: fields.implicitHeight
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true
                    ScrollBar.vertical: ScrollBar {}
                    Column {
                        id: fields
                        width: parent.width - 18
                        spacing: 11
                        Repeater {
                            model: [["Type", "type"], ["Location", "location"], ["Size", "bytes"], ["Created", "created"], ["Modified", "modified"], ["Owner", "owner"], ["Permissions", "permissions"], ["Target", "target"]]
                            Row {
                                id: fieldRow
                                required property var modelData
                                visible: !!info.dataMap[modelData[1]]
                                width: fields.width
                                LabelText {
                                    width: 104
                                    text: fieldRow.modelData[0]
                                    font.pixelSize: Theme.px(14)
                                    color: Theme.panelMuted
                                }
                                LabelText {
                                    color: Theme.panelText
                                    text: info.dataMap[fieldRow.modelData[1]] || ""
                                    width: parent.width - 104
                                    wrapMode: Text.Wrap
                                    font.pixelSize: Theme.px(14)
                                }
                            }
                        }
                    }
                }
                RowLayout {
                    Layout.alignment: Qt.AlignRight
                    Tool {
                        ink: Theme.panelText
                        objectName: "files-properties-copy"
                        symbol: "copy"
                        text: info.dataMap.path ? "Copy path" : "Copy paths"
                        hint: text
                        onClicked: {
                            if (info.dataMap.path)
                                filesModel.copyPath(info.dataMap.path);
                            else
                                filesModel.copySelection(root.selected, true);
                            info.close();
                        }
                    }
                    Tool {
                        symbol: "check"
                        text: "OK"
                        hint: text
                        active: true
                        onClicked: info.close()
                        Keys.onReturnPressed: info.close()
                    }
                }
            }
        }
        Dialog {
            id: operation
            objectName: "files-operation"
            property string mode: "new"
            property string original: ""
            property var items: []
            property bool attempted: false
            readonly property bool trash: mode === "trash"
            readonly property bool rename: mode === "rename"
            anchors.centerIn: parent
            width: Math.min(402, body.width - 28)
            modal: true
            focus: true
            padding: 19
            background: Rectangle {
                color: Theme.panel
                border.color: Theme.rim
                radius: 10
            }
            function begin(action) {
                if (filesModel.busy || (action === "rename" && !root.one) || (action === "trash" && !root.hasSelection))
                    return;
                mode = action;
                items = root.selected.slice();
                original = items.length === 1 ? filesModel.entryName(items[0]) : "";
                attempted = false;
                newName.text = rename ? original : mode === "file" ? "New Text Document.txt" : "";
                open();
                if (trash) {
                    cancelButton.forceActiveFocus(Qt.TabFocusReason);
                } else {
                    newName.forceActiveFocus();
                    const dot = newName.text.lastIndexOf(".");
                    const selectStem = mode === "file" || (rename && !filesModel.isFolder(items[0]) && dot > 0);
                    newName.select(0, selectStem ? dot : newName.text.length);
                }
            }
            function submit() {
                if (filesModel.busy || !visible)
                    return;
                attempted = true;
                const ok = trash ? filesModel.trashSelection(items) : rename ? filesModel.renameEntry(items[0], newName.text) : mode === "file" ? filesModel.newFile(newName.text) : filesModel.newFolder(newName.text);
                if (ok) {
                    if (!trash)
                        search.clear();
                    close();
                }
            }
            onClosed: listing.forceActiveFocus()
            contentItem: ColumnLayout {
                spacing: 14
                LabelText {
                    color: Theme.panelText
                    text: operation.trash ? "Move to Trash?" : operation.rename ? "Rename" : operation.mode === "file" ? "New text document" : "New folder"
                    font.pixelSize: Theme.px(18)
                    font.weight: Font.DemiBold
                }
                Field {
                    id: newName
                    fieldColor: Qt.alpha(Theme.panelText, .05)
                    color: Theme.panelText
                    placeholderTextColor: Theme.panelMuted
                    objectName: "files-name"
                    visible: !operation.trash
                    Layout.fillWidth: true
                    placeholderText: operation.rename || operation.mode === "file" ? "Name" : "Folder name"
                    onAccepted: operation.submit()
                }
                LabelText {
                    color: Theme.panelText
                    visible: operation.trash
                    text: operation.items.length === 1 ? "Move “" + operation.original + "” to Trash?" : "Move " + operation.items.length + " selected items to Trash?"
                    Layout.fillWidth: true
                    maximumLineCount: 3
                    wrapMode: Text.Wrap
                }
                LabelText {
                    visible: operation.attempted && filesModel.message.length > 0
                    text: filesModel.message
                    color: Theme.panelLight ? "#a1172c" : "#ffbac2"
                    Layout.fillWidth: true
                    maximumLineCount: 3
                    wrapMode: Text.Wrap
                }
                RowLayout {
                    Layout.alignment: Qt.AlignRight
                    Tool {
                        id: cancelButton
                        ink: Theme.panelText
                        symbol: "x"
                        text: "Cancel"
                        hint: "Cancel"
                        onClicked: operation.close()
                        Keys.onReturnPressed: operation.close()
                    }
                    Tool {
                        objectName: "files-confirm"
                        symbol: operation.trash ? "trash" : operation.rename ? "rename" : "plus"
                        text: operation.trash ? "Move to Trash" : operation.rename ? "Rename" : "Create"
                        hint: text
                        active: true
                        enabled: !filesModel.busy && (operation.trash || newName.text.trim().length > 0)
                        onClicked: operation.submit()
                        Keys.onReturnPressed: operation.submit()
                    }
                }
            }
        }
    }
    component MenuDivider: MenuSeparator {
        height: visible ? 7 : 0
        contentItem: Rectangle {
            implicitHeight: 1
            color: Theme.line
        }
        topPadding: 3
        bottomPadding: 3
    }
    component ModeChoice: Command {
        required property int number
        objectName: "files-mode-" + number
        symbol: root.mode === number ? "check" : ""
        text: root.viewNames[number]
        keys: "Ctrl+Shift+" + number
        onTriggered: root.setView(number)
    }
    component Commands: Menu {
        property point position
        function present(pos) {
            position = pos;
            // Always parent to a stable item. Switching tabs or moving a
            // shortcut may destroy the delegate that received the click.
            popup(root.contentItem, pos.x, pos.y);
        }
        width: 254
        padding: 5
        margins: 6
        height: Math.min(implicitHeight, root.height - 14)
        background: Rectangle {
            radius: 9
            color: Theme.panel
            border.color: Theme.rim
        }
    }
    component PinCommand: Command {
        required property string directory
        readonly property bool pinned: filesModel.pinnedPlaces.includes(directory)
        symbol: pinned ? "minus" : "plus-circle"
        text: pinned ? "Unpin from Quick access" : "Pin to Quick access"
        onTriggered: filesModel.togglePlace(directory)
    }
    component Command: MenuItem {
        id: actionItem
        required property string symbol
        property string keys: ""
        height: visible ? Math.min(33, Math.floor((root.height - 44) / 14)) : 0
        hoverEnabled: true
        opacity: enabled ? 1 : 0.4
        background: Rectangle {
            radius: 5
            color: actionItem.highlighted ? Theme.hover : "transparent"
        }
        contentItem: RowLayout {
            spacing: 10
            Icon {
                name: actionItem.symbol
                size: 17
                Layout.leftMargin: 5
                color: Theme.panelText
            }
            LabelText {
                color: Theme.panelText
                text: actionItem.text
                Layout.fillWidth: true
                font.pixelSize: Theme.px(14)
            }
            LabelText {
                text: actionItem.keys
                Layout.rightMargin: 6
                color: Theme.panelMuted
                font.pixelSize: Theme.px(12)
            }
        }
    }
}
