pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore

// In an app, this is a centered modal dialog. In a dedicated portal window it
// fills the body and leaves the host title bar and resize handles accessible.
Dialog {
    id: picker
    objectName: "luma-picker"
    parent: Overlay.overlay
    property var request: null
    property int windowHeader: 0
    readonly property bool embedded: request !== null
    readonly property bool saving: embedded && !!request.save
    readonly property bool showReadOnly: embedded && !!request.showReadOnly
    readonly property bool hasChoices: embedded && !!request.choices.length
    readonly property bool hasFilters: embedded && !!request.filters.length
    readonly property bool hasOptions: showReadOnly || hasChoices || hasFilters || (embedded && !!request.appId)
    readonly property bool readOnly: showReadOnly && readOnlyToggle.checked
    readonly property bool dialogOpen: replace.visible || options.visible || newFolder.visible
    modal: !embedded
    dim: modal
    focus: true
    closePolicy: Popup.CloseOnEscape
    padding: embedded ? 0 : 1
    header: null
    footer: null
    x: parent ? Math.round((parent.width - width) / 2) : 0
    y: embedded ? windowHeader : parent ? Math.round((parent.height - height) / 2) : 0
    width: Math.max(1, embedded && parent ? parent.width - 10 : Math.min(842, parent ? parent.width - 24 : 720))
    height: Math.max(1, embedded && parent ? parent.height - windowHeader - 6 : Math.min(562, parent ? parent.height - 24 : 490))
    readonly property bool compact: width < 555
    readonly property bool narrow: width < 440
    readonly property bool shortView: height < 410
    readonly property int edge: Math.min(16, Theme.radius)
    property bool multiple: false
    property bool foldersOnly: false
    property url currentFolder: home
    property var nameFilters: ["All files (*)"]
    property string acceptLabel: foldersOnly ? "Select folder" : "Open"
    readonly property url selectedFile: selectedFiles.length ? selectedFiles[0] : ""
    property list<url> selectedFiles
    property url selectedFolder
    readonly property url home: StandardPaths.writableLocation(StandardPaths.HomeLocation)
    property url directory
    property var history: []
    property int historyIndex: -1
    property bool hiddenFiles: false
    property int pivot: -1
    property var picks: []
    property url subfolder
    property string warning: ""
    readonly property bool hasFolder: subfolder.toString().length > 0
    readonly property var actions: typeof appActions !== "undefined" ? appActions : null
    readonly property var entries: visible && actions ? actions.pickerDirectory : null
    readonly property bool ready: !!entries && entries.ready
    readonly property string query: search.text.trim()
    readonly property string filterTitle: nameFilters[filterIndex] || "All files (*)"
    readonly property var patterns: {
        const match = filterTitle.match(/\(([^()]+)\)$/);
        return match ? match[1].split(/\s+/) : ["*"];
    }
    property int filterIndex: 0
    readonly property string folderPath: directory.toString() ? picker.actions.pickerPath(directory) : ""
    readonly property string folderName: folderPath.split("/").pop() || "/"
    readonly property var places: [
        ["home", "Home", home],
        ["grid", "Desktop", StandardPaths.writableLocation(StandardPaths.DesktopLocation)],
        ["download", "Downloads", StandardPaths.writableLocation(StandardPaths.DownloadLocation)],
        ["file", "Documents", StandardPaths.writableLocation(StandardPaths.DocumentsLocation)],
        ["image", "Pictures", StandardPaths.writableLocation(StandardPaths.PicturesLocation)],
        ["music", "Music", StandardPaths.writableLocation(StandardPaths.MusicLocation)],
        ["monitor", "Videos", StandardPaths.writableLocation(StandardPaths.MoviesLocation)],
        ["hard-drive", "System  (/)", "file:///"]
    ].concat(entries ? entries.mountedLocations().map(d => ["hard-drive", d.label, d.url]) : [])
    readonly property bool canConfirm: ready && (foldersOnly || hasFolder || (saving ? !!nameField.text : picks.length > 0))
    readonly property bool showSearch: !narrow || searchExpanded || !!search.text
    property bool searchExpanded: false

    function clearSelection() {
        picks = [];
        subfolder = "";
        pivot = -1;
        list.currentIndex = -1;
    }
    function navigate(url, track = true) {
        const folder = picker.actions.pickerFolder(picker.actions.pickerPath(url), home);
        if (!folder.toString()) {
            warning = "This folder is unavailable.";
            return;
        }
        warning = "";
        if (track && (historyIndex < 0 || folder.toString() !== directory.toString())) {
            history = history.slice(0, historyIndex + 1).concat([folder]);
            historyIndex = history.length - 1;
        }
        clearSelection();
        search.clear();
        searchExpanded = false;
        directory = folder;
        reload();
        path.text = folderPath;
        list.positionViewAtBeginning();
        list.forceActiveFocus();
    }
    function step(delta) {
        const i = historyIndex + delta;
        if (i < 0 || i >= history.length)
            return;
        navigate(history[i], false);
        if (!warning)
            historyIndex = i;
    }
    function enterPath() {
        const folder = picker.actions.pickerFolder(path.text, directory);
        if (folder.toString())
            navigate(folder);
        else {
            warning = "Enter a readable folder path.";
            path.selectAll();
        }
    }
    function at(row, role) {
        if (!ready || row < 0 || row >= list.count)
            return undefined;
        return entries.get(row, role);
    }
    function selectRow(row, modifiers) {
        const url = at(row, "fileUrl");
        if (!url)
            return;
        list.forceActiveFocus();
        list.currentIndex = row;
        list.positionViewAtIndex(row, ListView.Contain);
        warning = "";
        const folder = at(row, "fileIsDir");
        subfolder = folder && !(foldersOnly && multiple) ? url : "";
        const ctrl = multiple && (modifiers & Qt.ControlModifier);
        if (saving && !folder)
            nameField.text = at(row, "fileName");
        if (folder && !(foldersOnly && multiple)) {
            picks = [];
            pivot = -1;
        } else if (multiple && (modifiers & Qt.ShiftModifier) && pivot >= 0) {
            const urls = new Set(ctrl ? picks : []);
            for (let i = Math.min(row, pivot); i <= Math.max(row, pivot); ++i)
                if (at(i, "fileIsDir") === foldersOnly)
                    urls.add(at(i, "fileUrl").toString());
            picks = Array.from(urls);
        } else {
            pivot = row;
            const file = url.toString();
            picks = ctrl ? (picks.includes(file) ? picks.filter(n => n !== file) : picks.concat([file])) : [file];
        }
    }
    function selectFiles() {
        if (!multiple || !ready)
            return;
        const files = [];
        for (let i = 0; i < list.count; ++i)
            if (at(i, "fileIsDir") === foldersOnly)
                files.push(at(i, "fileUrl").toString());
        subfolder = "";
        picks = files;
    }
    function selectionText() {
        if (warning)
            return warning;
        if (hasFolder)
            return actions.pickerPath(subfolder).split("/").pop();
        if (picks.length === 1)
            return actions.pickerPath(picks[0]).split("/").pop();
        if (picks.length)
            return picks.length + (foldersOnly ? " folders selected" : " files selected");
        if (foldersOnly)
            return request && request.saveMany ? request.fileCount + " files in " + folderName : folderName;
        if (embedded)
            return !ready ? "" : entries.count + (entries.count === 1 ? " item" : " items");
        return filterTitle.split(" (")[0];
    }
    function choiceValues() {
        const values = Object.create(null);
        for (let i = 0; i < choices.count; ++i) {
            const row = choices.itemAt(i);
            values[row.modelData.id] = row.value;
        }
        return values;
    }
    function commit(overwrite = false) {
        if (!canConfirm)
            return;
        if (foldersOnly) {
            const targets = multiple && picks.length ? picks : [hasFolder ? subfolder : directory];
            const folders = targets.map(target => actions.pickerFolder(actions.pickerPath(target), home));
            if (folders.some(url => !url.toString())) {
                warning = "This folder is no longer available.";
                return;
            }
            selectedFolder = folders[0];
            selectedFiles = folders;
        } else if (hasFolder) {
            navigate(subfolder);
            return;
        } else if (saving) {
            const target = entries.saveTarget(nameField.text);
            if (target.error || !target.url) {
                warning = target.error || "Choose a writable file name.";
                return;
            }
            if (target.exists && !overwrite) {
                replace.open();
                return;
            }
            selectedFiles = [target.url];
        } else {
            if (!picks.every(url => picker.actions.pickerReadable(url))) {
                warning = "A selected file is no longer available.";
                clearSelection();
                return;
            }
            selectedFiles = picks;
        }
        accept();
    }
    function toggleHidden() {
        clearSelection();
        hiddenFiles = !hiddenFiles;
    }
    onAboutToShow: {
        history = [];
        historyIndex = -1;
        filterIndex = hasFilters ? Math.max(0, Math.min(request.filterIndex, nameFilters.length - 1)) : 0;
        selectedFiles = [];
        selectedFolder = "";
        nameField.text = saving ? request.currentName : "";
        const initial = picker.actions.pickerFolder(picker.actions.pickerPath(currentFolder), home);
        navigate(initial.toString() ? initial : home);
    }
    function reload() {
        if (!entries || !directory.toString())
            return;
        clearSelection();
        if (embedded) {
            const filter = hasFilters ? request.filters[filterIndex] : null;
            entries.openPortal(directory, filter ? filter.globs : [], filter ? filter.mimes : [], foldersOnly, hiddenFiles);
        } else {
            entries.open(directory, patterns, foldersOnly, hiddenFiles);
        }
        entries.filter(query);
    }
    onQueryChanged: {
        clearSelection();
        if (entries)
            entries.filter(query);
    }
    onOpened: {
        if (!ready)
            reload();
        if (saving) {
            nameField.forceActiveFocus();
            const dot = nameField.text.lastIndexOf(".");
            nameField.select(0, dot > 0 ? dot : nameField.length);
        } else {
            list.forceActiveFocus();
        }
    }
    onFilterIndexChanged: if (visible)
        Qt.callLater(reload)
    onHiddenFilesChanged: reload()
    onClosed: {
        if (picker.actions)
            picker.actions.pickerDirectory.close();
        clearSelection();
        warning = "";
    }

    Shortcut {
        sequences: ["Ctrl+L", "Alt+D"]
        enabled: picker.visible && !picker.dialogOpen
        onActivated: {
            if (picker.narrow) {
                search.clear();
                picker.searchExpanded = false;
            }
            path.forceActiveFocus();
            path.selectAll();
        }
    }
    Shortcut {
        sequence: "Ctrl+F"
        enabled: picker.visible && !picker.dialogOpen
        onActivated: {
            picker.searchExpanded = true;
            search.forceActiveFocus();
            search.selectAll();
        }
    }
    Shortcut {
        sequence: "Ctrl+H"
        enabled: picker.visible && !picker.dialogOpen
        onActivated: picker.toggleHidden()
    }
    Shortcut {
        sequence: "Alt+Up"
        enabled: picker.visible && !picker.dialogOpen && up.enabled
        onActivated: picker.navigate(picker.entries.parentFolder)
    }
    Shortcut {
        sequence: "Alt+Left"
        enabled: picker.visible && !picker.dialogOpen
        onActivated: picker.step(-1)
    }
    Shortcut {
        sequence: "Alt+Right"
        enabled: picker.visible && !picker.dialogOpen
        onActivated: picker.step(1)
    }
    Shortcut {
        sequence: "Ctrl+Shift+N"
        enabled: picker.visible && picker.ready && !picker.dialogOpen
        onActivated: newFolder.open()
    }

    component Caption: Text {
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        color: Theme.text
        textFormat: Text.PlainText
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
        Layout.minimumWidth: 0
    }
    component Action: AbstractButton {
        id: btn
        property string symbol
        property bool primary: false
        property bool plain: false
        property string hint
        hoverEnabled: true
        implicitWidth: symbol ? 30 : Math.max(80, label.implicitWidth + 24)
        implicitHeight: 33
        opacity: enabled ? 1 : .45
        Accessible.name: hint || text
        ToolTip.text: hint
        ToolTip.visible: hovered && !!hint
        ToolTip.delay: 700
        background: Rectangle {
            radius: 6
            color: btn.primary ? (btn.hovered ? Qt.lighter(Theme.tint, 1.08) : Theme.tint) : btn.hovered || btn.down ? Theme.hover : btn.plain ? "transparent" : "#0fffffff"
            border.color: btn.visualFocus ? Theme.tint : btn.plain || btn.primary ? "transparent" : Theme.line
        }
        contentItem: Item {
            Icon {
                visible: !!btn.symbol
                anchors.centerIn: parent
                name: btn.symbol
                color: btn.primary ? Theme.tintInk : Theme.text
                size: 17
            }
            Caption {
                id: label
                anchors.fill: parent
                horizontalAlignment: Text.AlignHCenter
                text: btn.text
                color: btn.primary ? Theme.tintInk : Theme.text
                font.weight: btn.primary ? Font.DemiBold : Font.Normal
            }
        }
    }
    component Field: TextField {
        id: field
        Layout.fillWidth: true
        Layout.minimumWidth: 38
        Layout.preferredHeight: 34
        leftPadding: 11
        rightPadding: 9
        verticalAlignment: TextInput.AlignVCenter
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(13)
        color: Theme.text
        placeholderTextColor: Theme.muted
        selectByMouse: true
        selectionColor: Theme.selection
        selectedTextColor: Theme.text
        background: Rectangle {
            color: Qt.tint(Theme.base, "#0cffffff")
            radius: 6
            border.color: field.activeFocus ? Theme.tint : Theme.line
        }
        EditMenu {
            field: parent
        }
    }
    component Divider: Rectangle {
        Layout.fillWidth: true
        implicitHeight: 1
        color: Theme.line
    }
    component CheckAction: AbstractButton {
        id: control
        checkable: true
        hoverEnabled: true
        Accessible.role: Accessible.CheckBox
        Accessible.name: text
        implicitWidth: contentItem.implicitWidth
        implicitHeight: 32
        contentItem: RowLayout {
            spacing: 8
            Rectangle {
                Layout.preferredWidth: 17
                Layout.preferredHeight: 17
                radius: 4
                border.color: control.visualFocus || control.hovered ? Theme.tint : Theme.muted
                color: control.checked ? Theme.tint : Theme.base
                Icon {
                    anchors.centerIn: parent
                    size: 13
                    name: "check"
                    visible: control.checked
                    color: Theme.tintInk
                }
            }
            Caption {
                text: control.text
                font.pixelSize: Theme.px(13)
                Layout.fillWidth: true
            }
        }
    }

    component Prompt: Popup {
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.max(1, Math.min(412, picker.width - 20))
        modal: true
        focus: true
        padding: 16
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        Overlay.modal: Rectangle { color: "#72000000" }
        background: Rectangle {
            radius: picker.edge
            color: Theme.liquid ? Theme.glass : Theme.panel
            GlassPane {}
            border.color: Theme.rim
        }
    }
    Prompt {
        id: newFolder
        function create() {
            if (!folderInput.text.length)
                return;
            const message = picker.entries.createFolder(folderInput.text);
            if (message) {
                folderError.text = message;
                folderInput.forceActiveFocus();
                return;
            }
            const target = picker.entries.createdFolder;
            close();
            picker.navigate(target);
        }
        onOpened: {
            folderInput.clear();
            folderError.text = "";
            folderInput.forceActiveFocus();
        }
        contentItem: ColumnLayout {
            spacing: 12
            Caption {
                text: "Create a folder"
                font.weight: Font.DemiBold
                font.pixelSize: Theme.px(16)
            }
            Field {
                id: folderInput
                objectName: "picker-folder-name"
                placeholderText: "Folder name"
                Accessible.name: placeholderText
                onAccepted: newFolder.create()
            }
            Caption {
                id: folderError
                Layout.fillWidth: true
                visible: !!text
                color: Theme.panelLight ? "#a1172c" : "#ffb9c0"
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                spacing: 8
                Action {
                    primary: true
                    enabled: !!folderInput.text
                    text: "Create"
                    objectName: "picker-create"
                    onClicked: newFolder.create()
                }
                Action { text: "Cancel"; onClicked: newFolder.close() }
            }
        }
    }
    Prompt {
        id: replace
        onOpened: keepFile.forceActiveFocus()
        contentItem: ColumnLayout {
            spacing: 12
            Caption {
                Layout.fillWidth: true
                text: "Replace existing file?"
                font.weight: Font.DemiBold
                font.pixelSize: Theme.px(16)
            }
            Caption {
                Layout.fillWidth: true
                text: nameField.text
                wrapMode: Text.WrapAnywhere
                maximumLineCount: 4
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                spacing: 8
                Action {
                    primary: true
                    objectName: "picker-replace"
                    text: "Replace"
                    onClicked: {
                        replace.close();
                        picker.commit(true);
                    }
                }
                Action {
                    id: keepFile
                    text: "Cancel"
                    objectName: "picker-keep"
                    onClicked: replace.close()
                }
            }
        }
    }
    Prompt {
        id: options
        objectName: "picker-options-panel"
        contentItem: ColumnLayout {
            spacing: 12
            Caption {
                text: "Options"
                font.weight: Font.DemiBold
                font.pixelSize: Theme.px(16)
            }
            Flickable {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(picker.height - 120, choiceList.height)
                clip: true
                contentHeight: choiceList.height
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                Column {
                    id: choiceList
                    width: parent.width - 10
                    spacing: 10
                    Repeater {
                        id: choices
                        model: picker.hasChoices ? picker.request.choices : []
                        Column {
                            id: choice
                            required property var modelData
                            required property int index
                            width: choiceList.width
                            spacing: 5
                            readonly property var items: modelData.items
                            readonly property string value: items.length
                                ? items[Math.max(0, select.currentIndex)].id : toggle.checked.toString()
                            CheckAction {
                                id: toggle
                                objectName: "picker-toggle-" + choice.index
                                visible: !choice.items.length
                                width: parent.width
                                text: choice.modelData.label
                                checked: choice.modelData.initial === "true"
                            }
                            Caption {
                                width: parent.width
                                visible: !!choice.items.length
                                text: choice.modelData.label
                                wrapMode: Text.Wrap
                            }
                            PreferenceSelect {
                                id: select
                                objectName: "picker-select-" + choice.index
                                visible: !!choice.items.length
                                Accessible.name: choice.modelData.label
                                width: parent.width
                                model: choice.items.map(item => item.label)
                                currentIndex: Math.max(0, choice.items.findIndex(item => item.id === choice.modelData.initial))
                            }
                        }
                    }
                }
            }
            Action {
                text: "Done"
                primary: true
                Layout.alignment: Qt.AlignRight
                onClicked: options.close()
            }
        }
    }

    background: Rectangle {
        visible: !picker.embedded
        color: Theme.base
        border.color: Theme.rim
        radius: picker.edge
        Rectangle {
            anchors.fill: parent
            anchors.margins: 1
            radius: Math.max(0, picker.edge - 1)
            gradient: Gradient {
                GradientStop {
                    position: 0
                    color: Theme.panel
                }
                GradientStop {
                    position: .52
                    color: Theme.base
                }
            }
        }
    }
    contentItem: ColumnLayout {
        spacing: 0
        RowLayout {
            visible: !picker.embedded
            spacing: 10
            Layout.leftMargin: 17
            Layout.rightMargin: 10
            Layout.preferredHeight: picker.shortView ? 36 : 44
            Image {
                source: Theme.icon("folder")
                sourceSize.width: 48
                Layout.preferredWidth: 21
                Layout.preferredHeight: 20
                fillMode: Image.PreserveAspectFit
            }
            Caption {
                Layout.fillWidth: true
                text: picker.title
                font.pixelSize: Theme.px(15)
                font.weight: Font.DemiBold
            }
            Action {
                symbol: "x"
                hint: "Close"
                plain: true
                onClicked: picker.reject()
            }
        }
        Divider { visible: !picker.embedded }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 10
            Layout.rightMargin: 12
            Layout.topMargin: picker.shortView ? 5 : 10
            Layout.bottomMargin: Layout.topMargin
            spacing: 5
            Action {
                objectName: "picker-back"
                symbol: "arrow-left"
                hint: "Back"
                plain: true
                enabled: picker.historyIndex > 0
                onClicked: picker.step(-1)
            }
            Action {
                symbol: "arrow-right"
                hint: "Forward"
                plain: true
                visible: !picker.compact
                enabled: picker.historyIndex + 1 < picker.history.length
                onClicked: picker.step(1)
            }
            Action {
                id: up
                objectName: "picker-up"
                symbol: "arrow-up"
                hint: "Up one level"
                plain: true
                enabled: picker.ready && picker.folderPath !== "/"
                onClicked: picker.navigate(picker.entries.parentFolder)
            }
            Action {
                symbol: "home"
                hint: "Home"
                plain: true
                visible: picker.compact
                onClicked: picker.navigate(picker.home)
            }
            Action {
                symbol: "plus"
                objectName: "picker-new-folder"
                hint: "New folder (Ctrl+Shift+N)"
                plain: true
                visible: picker.embedded || picker.foldersOnly
                enabled: picker.ready
                onClicked: newFolder.open()
            }
            Field {
                id: path
                objectName: "picker-path"
                Accessible.name: "Folder path"
                Layout.preferredWidth: 330
                visible: !picker.narrow || !picker.showSearch
                onAccepted: picker.enterPath()
                onActiveFocusChanged: {
                    if (activeFocus)
                        selectAll();
                    else
                        text = picker.folderPath;
                }
            }
            Field {
                id: search
                objectName: "picker-search"
                Accessible.name: "Search this folder"
                Layout.preferredWidth: 176
                visible: !picker.narrow || picker.showSearch
                leftPadding: 32
                rightPadding: clear.visible ? 32 : 8
                placeholderText: "Search " + picker.folderName
                onAccepted: {
                    if (list.count > 0)
                        picker.selectRow(0, 0);
                }
                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    x: 9
                    size: 16
                    name: "search"
                    color: Theme.muted
                }
                Action {
                    id: clear
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !!search.text || picker.narrow
                    symbol: "x"
                    plain: true
                    hint: "Clear search"
                    onClicked: {
                        search.clear();
                        picker.searchExpanded = false;
                        list.forceActiveFocus();
                    }
                }
            }
            Action {
                visible: picker.narrow && !picker.showSearch
                symbol: "search"
                plain: true
                hint: "Search"
                onClicked: {
                    picker.searchExpanded = true;
                    search.forceActiveFocus();
                }
            }
        }
        Divider {}
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 45
            spacing: 0
            ListView {
                id: pickerRail
                SmoothWheel { view: pickerRail }
                visible: !picker.compact
                Layout.preferredWidth: Math.min(165, picker.width * .23)
                Layout.fillHeight: true
                clip: true
                model: picker.places
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                boundsBehavior: Flickable.StopAtBounds
                topMargin: 9
                bottomMargin: 7
                delegate: AbstractButton {
                    id: place
                    required property var modelData
                    readonly property bool active: modelData[2].toString() === picker.directory.toString()
                    objectName: "picker-place-" + modelData[0]
                    text: modelData[1]
                    Accessible.name: text
                    width: ListView.view.width
                    height: 38
                    hoverEnabled: true
                    onClicked: picker.navigate(modelData[2])
                    background: Rectangle {
                        radius: ExplorerStyle.navigation ? ExplorerStyle.radius : 5
                        color: ExplorerStyle.fill(place.active, place.hovered, true)
                        border.color: ExplorerStyle.outline(place.active, place.visualFocus, true)
                        Rectangle {
                            visible: place.active && ExplorerStyle.navigation
                            anchors.verticalCenter: parent.verticalCenter
                            x: 2; width: 3; height: 19; radius: 1.5
                            color: ExplorerStyle.focus
                        }
                        anchors.fill: parent
                        anchors.margins: 2
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                    }
                    contentItem: RowLayout {
                        spacing: 10
                        Icon {
                            Layout.leftMargin: 20
                            name: place.modelData[0]
                            size: 17
                        }
                        Caption {
                            Layout.fillWidth: true
                            Layout.rightMargin: 10
                            text: place.text
                            font.pixelSize: Theme.px(13)
                        }
                    }
                }
            }
            Rectangle {
                visible: !picker.compact
                Layout.fillHeight: true
                implicitWidth: 1
                color: Theme.line
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 60
                spacing: 0
                Rectangle {
                    visible: !picker.shortView
                    Layout.fillWidth: true
                    implicitHeight: 34
                    color: "#08ffffff"
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 18
                        spacing: 7
                        Caption {
                            text: "Name"
                            color: Theme.muted
                            font.pixelSize: Theme.px(12)
                        }
                        Icon {
                            name: "chevron-up"
                            color: Theme.tint
                            size: 12
                        }
                        Item {
                            Layout.fillWidth: true
                        }
                        Caption {
                            visible: !picker.compact
                            Layout.preferredWidth: 136
                            text: "Date modified"
                            font.pixelSize: Theme.px(12)
                            color: Theme.muted
                        }
                        Caption {
                            visible: !picker.foldersOnly
                            Layout.preferredWidth: 74
                            Layout.rightMargin: 20
                            text: "Size"
                            horizontalAlignment: Text.AlignRight
                            font.pixelSize: Theme.px(12)
                            color: Theme.muted
                        }
                    }
                }
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    ListView {
                        id: list
                        objectName: "picker-list"
                        SmoothWheel {
                            id: pickerScroll
                            view: list
                            step: 152 * (Theme.options.filesScrollSpeed ?? 100) / 100
                        }
                        anchors.fill: parent
                        clip: true
                        keyNavigationEnabled: false
                        boundsBehavior: Flickable.StopAtBounds
                        model: picker.entries
                        ScrollBar.vertical: ScrollBar {
                            policy: ScrollBar.AsNeeded
                        }
                        Keys.priority: Keys.BeforeItem
                        Keys.onPressed: event => {
                            pickerScroll.stop();
                            const key = event.key;
                            if (key === Qt.Key_Up || key === Qt.Key_Down || key === Qt.Key_Home || key === Qt.Key_End || key === Qt.Key_PageUp || key === Qt.Key_PageDown) {
                                const step = key === Qt.Key_PageUp || key === Qt.Key_PageDown ? Math.max(1, Math.floor(height / (picker.shortView ? 33 : 38))) : 1;
                                const delta = key === Qt.Key_Down || key === Qt.Key_PageDown ? step : -step;
                                const next = key === Qt.Key_Home ? 0 : key === Qt.Key_End ? count - 1 : Math.min(count - 1, Math.max(0, currentIndex + delta));
                                picker.selectRow(next, event.modifiers);
                            } else if (key === Qt.Key_Enter || key === Qt.Key_Return) {
                                if (picker.multiple && picker.foldersOnly && picker.picks.length === 1 && !(event.modifiers & Qt.ControlModifier))
                                    picker.navigate(picker.picks[0]);
                                else if (picker.hasFolder && !(picker.foldersOnly && (event.modifiers & Qt.ControlModifier)))
                                    picker.navigate(picker.subfolder);
                                else if (!picker.canConfirm && currentIndex >= 0)
                                    picker.selectRow(currentIndex, 0);
                                else
                                    picker.commit();
                            } else if (key === Qt.Key_Backspace && up.enabled) {
                                picker.navigate(picker.entries.parentFolder);
                            } else if (event.matches(StandardKey.SelectAll)) {
                                picker.selectFiles();
                            } else if (key === Qt.Key_Space) {
                                picker.selectRow(currentIndex, Qt.ControlModifier);
                            } else
                                return;
                            event.accepted = true;
                        }
                        delegate: Rectangle {
                            id: row
                            required property int index
                            objectName: "picker-row-" + index
                            readonly property int position: index
                            readonly property var entry: picker.entries
                            function role(name) {
                                if (!entry || !picker.ready || position < 0 || position >= entry.count)
                                    return undefined;
                                return entry.get(position, name);
                            }
                            readonly property string label: role("fileName") || ""
                            readonly property string url: (role("fileUrl") || "").toString()
                            readonly property bool folder: !!role("fileIsDir")
                            readonly property bool selected: url !== "" && (picker.subfolder.toString() === url || picker.picks.includes(url))
                            readonly property bool picture: !folder && /\.(png|jpe?g|bmp|webp|gif|tiff?|avif)$/i.test(label)
                            readonly property bool fontFile: !folder && /\.(ttf|otf)$/i.test(label)
                            readonly property var modified: role("fileModified")
                            Accessible.role: Accessible.ListItem
                            Accessible.name: label
                            Accessible.selected: selected
                            x: 7
                            width: Math.max(0, list.width - 14)
                            height: picker.shortView ? 33 : 38
                            radius: ExplorerStyle.items ? ExplorerStyle.radius : 5
                            color: ExplorerStyle.fill(selected, mouse.containsMouse)
                            border.color: ExplorerStyle.outline(selected, list.activeFocus && list.currentIndex === index && selected)
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 11
                                anchors.rightMargin: 13
                                spacing: 7
                                Item {
                                    Layout.preferredWidth: 23
                                    Layout.preferredHeight: 23
                                    Image {
                                        id: art
                                        anchors.fill: parent
                                        source: row.folder ? Theme.icon("folder") : row.picture && (Theme.options.filesThumbnails ?? true) ? row.url : ""
                                        asynchronous: row.picture
                                        sourceSize: Qt.size(56, 56)
                                        fillMode: Image.PreserveAspectFit
                                        autoTransform: true
                                    }
                                    Icon {
                                        anchors.centerIn: parent
                                        visible: !row.folder && art.status !== Image.Ready
                                        name: row.fontFile ? "font" : row.picture ? "image" : "file"
                                        size: 20
                                        color: row.selected ? Theme.text : Theme.tint
                                    }
                                }
                                Caption {
                                    id: filename
                                    Layout.fillWidth: true
                                    text: row.label
                                    horizontalAlignment: Text.AlignLeft
                                    font.pixelSize: Theme.px(13)
                                    elide: Text.ElideMiddle
                                }
                                Caption {
                                    visible: !picker.compact
                                    Layout.preferredWidth: 136
                                    text: row.modified ? Qt.formatDateTime(row.modified, "dd MMM yyyy  HH:mm") : ""
                                    color: row.selected ? Theme.text : Theme.muted
                                    font.pixelSize: Theme.px(12)
                                }
                                Caption {
                                    visible: !picker.foldersOnly
                                    Layout.preferredWidth: 74
                                    text: row.folder ? "" : Qt.locale().formattedDataSize(row.role("fileSize") || 0, 1)
                                    horizontalAlignment: Text.AlignRight
                                    color: row.selected ? Theme.text : Theme.muted
                                    font.pixelSize: Theme.px(12)
                                }
                            }
                            MouseArea {
                                id: mouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: event => picker.selectRow(row.index, event.modifiers)
                                onDoubleClicked: {
                                    if (row.folder)
                                        picker.navigate(row.url);
                                    else {
                                        picker.selectRow(row.index, 0);
                                        picker.commit();
                                    }
                                }
                                ToolTip.delay: 650
                                ToolTip.visible: containsMouse && filename.truncated
                                ToolTip.text: row.label
                            }
                        }
                    }
                    Caption {
                        anchors.centerIn: parent
                        width: parent.width - 28
                        visible: list.count === 0
                        horizontalAlignment: Text.AlignHCenter
                        text: picker.entries && picker.entries.unavailable ? "This folder is unavailable." : !picker.ready ? "Loading…" : picker.query ? "No matches in this folder" : picker.foldersOnly ? "No subfolders" : "No matching files"
                        color: Theme.muted
                    }
                }
            }
        }
        Divider {}
        RowLayout {
            visible: picker.saving
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            Layout.topMargin: picker.shortView ? 5 : 10
            spacing: 10
            Caption {
                text: "File name"
                font.pixelSize: Theme.px(13)
                color: Theme.muted
            }
            Field {
                id: nameField
                objectName: "picker-name"
                Accessible.name: "File name"
                placeholderText: "File name"
                onAccepted: picker.commit()
                onTextEdited: {
                    picker.clearSelection();
                    picker.warning = "";
                }
            }
        }
        RowLayout {
            visible: picker.hasOptions
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            Layout.topMargin: picker.shortView ? 5 : 10
            spacing: 8
            Caption {
                visible: !picker.compact || !(picker.hasChoices || picker.hasFilters || picker.showReadOnly)
                Layout.fillWidth: true
                text: picker.embedded ? picker.request.appId : ""
                font.pixelSize: Theme.px(12)
                color: Theme.muted
                elide: Text.ElideMiddle
            }
            CheckAction {
                id: readOnlyToggle
                objectName: "picker-readonly"
                visible: picker.showReadOnly
                text: picker.compact ? "Read-only" : "Open files read-only"
                Layout.minimumWidth: 76
                Layout.maximumWidth: Math.max(90, picker.width * .32)
            }
            Action {
                visible: picker.hasChoices
                objectName: "picker-options"
                text: "Options…"
                onClicked: options.open()
            }
            PreferenceSelect {
                objectName: "picker-filter"
                visible: picker.hasFilters
                Accessible.name: "File type"
                Layout.fillWidth: picker.compact
                Layout.preferredWidth: Math.min(picker.width * .32, 290)
                Layout.minimumWidth: 62
                model: picker.hasFilters ? picker.nameFilters : []
                currentIndex: picker.filterIndex
                onActivated: index => picker.filterIndex = index
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            Layout.topMargin: picker.shortView ? 6 : 10
            Layout.bottomMargin: picker.shortView ? 7 : 12
            spacing: 8
            Caption {
                Layout.fillWidth: true
                font.pixelSize: Theme.px(13)
                elide: Text.ElideMiddle
                color: picker.warning ? (Theme.light ? "#a1172c" : "#ffb9c0") : Theme.muted
                text: picker.selectionText()
            }
            Action {
                visible: !picker.embedded && !picker.foldersOnly && picker.nameFilters.length > 1 && !picker.narrow
                text: picker.filterTitle.split(" (")[0] + "   ⌄"
                hint: "File type"
                onClicked: filters.popup(0, -filters.height - 4)
                Menu {
                    id: filters
                    width: 176
                    background: Rectangle {
                        color: Theme.panel
                        radius: 7
                        border.color: Theme.rim
                    }
                    Repeater {
                        model: picker.nameFilters
                        MenuItem {
                            id: filter
                            required property int index
                            required property string modelData
                            text: modelData.split(" (")[0]
                            onTriggered: picker.filterIndex = index
                            contentItem: Caption {
                                text: filter.text
                                leftPadding: 9
                            }
                            background: Rectangle {
                                color: filter.highlighted ? Theme.hover : picker.filterIndex === filter.index ? Theme.selection : Theme.panel
                                radius: 5
                            }
                        }
                    }
                }
            }
            Action {
                objectName: "picker-confirm"
                primary: true
                enabled: picker.canConfirm
                Layout.maximumWidth: Math.min(230, picker.width * .4)
                text: picker.hasFolder && !picker.foldersOnly ? "Open" : picker.acceptLabel
                onClicked: picker.commit()
            }
            Action {
                objectName: "picker-cancel"
                text: "Cancel"
                onClicked: picker.reject()
            }
        }
    }
}
