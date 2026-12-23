pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore as Core

DesktopWindow {
    id: root
    width: 1080; height: 740
    minimumWidth: 530; minimumHeight: 465
    title: "Luma Wallpaper"
    iconName: "image"
    readonly property var hub: wallHub
    readonly property var inbox: photoInbox
    readonly property var steam: hub.steam
    readonly property bool steamActive: tab === 0 && useSteam
    readonly property bool loading: steamActive ? steam.busy : hub.busy
    property string liveSource: "lively"
    readonly property bool useSteam: liveSource === "steam"
    readonly property bool useWeb: liveSource === "web"
    readonly property bool webActive: tab === 0 && useWeb
    readonly property bool livelyActive: tab === 0 && !useWeb && !useSteam
    property bool autoPagingPaused: false
    property bool workshopOpen: false
    readonly property bool exploring: workshopOpen && !viewing
    function openImport(file) {
        if (/(\.html?|\.pkg|\/(?:scene|project)\.json)$/i.test(String(file))) hub.openInteractive(file)
        else hub.openFile(file)
    }
    property string livelyQuery: ""
    property string steamQuery: ""
    Core.Settings {
        id: prefs
        location: Core.StandardPaths.writableLocation(Core.StandardPaths.GenericConfigLocation) + "/luma/wallpaper-app.ini"
    }
    readonly property bool compact: width < Theme.px(790)
    readonly property bool viewing: !!hub.current.name
    readonly property int inset: compact ? 16 : 26
    property int tab: 0
    property string album: "Saved"
    property string toast: ""
    property bool started: false
    readonly property var choices: ["Saved"].concat(hub.collections.filter(name => name !== "Saved"))
    readonly property var sources: [
        ["Latest", "latest"], ["Popular", "popular"], ["Nature", "nature"],
        ["Abstract", "abstract"], ["Games", "games"], ["Cars", "cars"],
        ["Anime", "anime"], ["Photography", "photography"], ["Animals", "animals"],
        ["Digital universe", "digital-universe"]
    ]
    readonly property var results: {
        if (webActive) return hub.interactive
        if (steamActive) {
            const term = query.text.trim().toLowerCase()
            return term ? steam.items.filter(row => [row.name, row.author, row.steamId].join(" ").toLowerCase().includes(term)) : steam.items
        }
        if (tab === 0) return hub.items
        if (tab === 1) return inbox.items
        const revision = hub.revision
        return hub.entries(album)
    }
    // WallpaperHub clears its catalog for a new search and appends each later
    // page. Keep a stable item model so the GridView never resets on a page.
    ListModel {
        id: liveCatalog
        dynamicRoles: true
    }
    function syncLiveCatalog() {
        const rows = hub.items
        if (rows.length < liveCatalog.count) liveCatalog.clear()
        for (let i = liveCatalog.count; i < rows.length; ++i)
            liveCatalog.append({wallpaper: rows[i]})
    }
    function cancelLoading() {
        autoPagingPaused = true
        hub.cancel()
    }
    function notice(text) {
        toast = text
        dismiss.restart()
    }
    function changeTab(index) {
        if (tab === index) return
        hub.cancel()
        if (index !== 1) inbox.stop()
        tab = index
        if (index === 0 && (useSteam || !hub.items.length)) search()
        if (index === 1) inbox.refresh()
        grid.positionViewAtBeginning()
    }
    function switchSource(source) {
        if (liveSource === source) return
        hub.cancel()
        if (useSteam) steamQuery = query.text
        else if (!useWeb) livelyQuery = query.text
        liveSource = source
        prefs.setValue("liveSource", source)
        query.text = useSteam ? steamQuery : livelyQuery
        if (useSteam || !hub.items.length) search()
        grid.positionViewAtBeginning()
    }
    function search() {
        grid.positionViewAtBeginning()
        hub.cancel()
        autoPagingPaused = false
        if (steamActive) steam.refresh()
        else if (!webActive) hub.search(query.text,false)
    }
    function preview(index) {
        inbox.stop()
        if (index < 0 || index >= results.length) return
        if (webActive) hub.openInteractive(results[index].url)
        else if (steamActive) hub.openSteam(results[index].url)
        else if (tab === 0) hub.openLive(index)
        else if (tab === 1) hub.openFile(results[index].url)
        else hub.openEntry(album,index)
    }
    function browse() {
        if (!inbox.browse(sources[category.currentIndex][1])) notice("Could not open the browser.")
    }

    Component.onCompleted: {
        liveSource = prefs.value("liveSource", "lively")
        started = true
        search()
    }
    onViewingChanged: if (!viewing) toast = ""
    onActiveChanged: {
        if (!started || !active || viewing || exploring) return
        if (tab === 1) inbox.refresh()
        else if (steamActive && !steam.busy) steam.refresh()
    }
    // Detect newly downloaded subscriptions without selecting a directory.
    Timer {
        interval: 20000; repeat: true
        running: root.steamActive && root.visible && root.active && !root.viewing && !root.exploring &&
                 !root.steam.busy
        onTriggered: root.steam.refresh()
    }
    onChoicesChanged: if (!choices.includes(album)) album = "Saved"
    onAlbumChanged: if (started) grid.positionViewAtBeginning()
    Shortcut {
        sequence: "Escape"
        enabled: (root.viewing || root.exploring) && !sheet.visible && !picker.visible
        onActivated: {
            if (root.viewing) root.hub.closePreview()
            else { root.hub.cancel(); root.workshopOpen = false }
        }
    }
    Shortcut {
        sequence: "Ctrl+F"
        enabled: !root.viewing && !root.exploring && !sheet.visible && !picker.visible
        onActivated: { root.changeTab(0); if (root.useWeb) root.switchSource("lively"); query.forceActiveFocus(); query.selectAll() }
    }
    Shortcut {
        sequence: "Ctrl+O"
        enabled: !root.viewing && !root.exploring && !sheet.visible && !picker.visible
        onActivated: picker.open()
    }
    Shortcut {
        sequence: "Ctrl+S"
        enabled: root.viewing && !sheet.visible && !root.hub.busy && !!root.hub.media.toString()
        onActivated: if (viewer.item.canSave) viewer.item.save()
    }
    Connections {
        target: root.inbox
        function onArrived(file) {
            if (!root.viewing && root.tab === 1 && !picker.visible && !sheet.visible) root.hub.openFile(file)
        }
    }
    Connections {
        target: root.hub
        function onCatalogChanged() { root.syncLiveCatalog() }
        function onDownloaded() { root.notice("Downloaded to Saved") }
        function onSavedNow() { sheet.showList() }
        function onApplied() { root.notice("Wallpaper set") }
    }
    LumaPicker {
        id: picker
        foldersOnly: root.steamActive
        title: foldersOnly ? "Choose a Steam library or project folder" : root.webActive ? "Open a Web or Scene wallpaper" : "Choose a photo wallpaper"
        currentFolder: foldersOnly ? (root.steam.folder.toString() ? root.steam.folder : picker.home)
                                   : Core.StandardPaths.writableLocation(Core.StandardPaths.DownloadLocation)
        nameFilters: foldersOnly ? ["All files (*)"] : root.webActive ? ["Interactive (*.html *.htm *.HTML *.HTM *.pkg *.PKG project.json scene.json)"] : ["Pictures (*.jpg *.jpeg *.png *.webp *.bmp *.avif *.JPG *.JPEG *.PNG *.WEBP *.BMP *.AVIF)"]
        onAccepted: {
            root.inbox.stop()
            if (foldersOnly) {
                root.hub.cancel()
                query.clear()
                root.steam.choose(selectedFolder)
            } else root.openImport(selectedFile)
        }
    }
    WallpaperSaveSheet {
        id: sheet
        hub: root.hub
        onCreated: name => {
            if (include) root.notice("Saved to " + name)
            else root.album = name
        }
    }
    Loader {
        anchors.fill: parent; anchors.margins: root.inset
        active: root.workshopOpen
        visible: root.exploring
        sourceComponent: WorkshopBrowser {
            hub: root.hub
            onBack: root.workshopOpen = false
        }
    }
    Loader {
        id: viewer
        active: root.viewing
        anchors.fill: parent; anchors.margins: root.inset
        sourceComponent: WallpaperPreview {
            hub: root.hub
            paused: sheet.visible || root.visibility === Window.Minimized || !root.visible
            onOrganize: sheet.showList()
            onBack: root.hub.closePreview()
        }
    }
    ColumnLayout {
        id: home
        visible: !root.viewing && !root.exploring
        anchors.fill: parent
        anchors.margins: root.inset
        anchors.topMargin: root.compact ? 12 : 18
        anchors.bottomMargin: 10
        spacing: root.compact ? 12 : 17
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Repeater {
                model: ["Live Wallpaper", "Photo Wallpaper"]
                delegate: AbstractButton {
                    id: tabButton
                    required property string modelData
                    required property int index
                    objectName: "wall-section-" + index
                    text: modelData; hoverEnabled: true
                    readonly property bool active: root.tab === index
                    font.family: Theme.fontFamily
                    font.weight: Font.DemiBold
                    font.pixelSize: Theme.px(root.compact ? 15 : 19)
                    Layout.preferredWidth: titleText.implicitWidth+24
                    Layout.minimumWidth: 96
                    Layout.preferredHeight: 44
                    onClicked: root.changeTab(index)
                    contentItem: QuickLabel {
                        id: titleText
                        text: tabButton.modelData; font: tabButton.font
                        horizontalAlignment: Text.AlignHCenter
                        color: tabButton.active ? Theme.text : Theme.muted
                    }
                    background: Rectangle {
                        color: tabButton.hovered || tabButton.visualFocus ? Theme.hover : "transparent"
                        radius: Theme.radius
                        Rectangle {
                            anchors.bottom: parent.bottom
                            anchors.horizontalCenter: parent.horizontalCenter
                            visible: tabButton.active
                            width: parent.width - 24; height: 3
                            radius: 2; color: Theme.tint
                        }
                    }
                }
            }
            Item { Layout.fillWidth: true }
            QuickButton {
                objectName: "wall-saved"
                text: "Saved"; framed: true; primary: root.tab === 2
                implicitWidth: 104; implicitHeight: 38
                contentItem: Item {
                    Row {
                        anchors.centerIn: parent; spacing: 8
                        WallpaperMark { filled: root.tab === 2; ink: root.tab === 2 ? Theme.tintInk : Theme.text }
                        QuickLabel { text: "Saved"; color: root.tab === 2 ? Theme.tintInk : Theme.text }
                    }
                }
                onClicked: root.changeTab(2)
            }
        }
        RowLayout {
            visible: root.tab === 0
            Layout.fillWidth: true
            spacing: 9
            Rectangle {
                implicitWidth: selector.implicitWidth + 6; implicitHeight: 38
                color: Theme.panel; radius: Theme.radius; border.color: Theme.line
                Row {
                    id: selector
                    anchors.centerIn: parent; spacing: 2
                    Repeater {
                        model: root.compact ? ["Lively", "Steam", "Web & Scene"] : ["LivelyWallpaper.app", "Steam Workshop", "Web & Scene"]
                        delegate: QuickButton {
                            required property int index
                            required property string modelData
                            readonly property string key: ["lively", "steam", "web"][index]
                            objectName: "wall-" + key
                            text: modelData
                            implicitHeight: 32
                            primary: root.liveSource === key
                            onClicked: root.switchSource(key)
                        }
                    }
                }
            }
            Item { Layout.fillWidth: true }
            QuickButton {
                objectName: "wall-public-workshop"
                visible: root.steamActive && root.steam.clientInstalled && root.steam.knownAccount
                text: "Public browser"
                hint: "Browse Workshop inside Luma"
                glyph: root.compact ? "globe" : ""
                framed: root.compact
                onClicked: { root.hub.cancel(); root.workshopOpen = true }
            }
            QuickButton {
                objectName: "wall-source-site"
                text: root.useSteam ? (root.steam.clientInstalled && root.steam.knownAccount ? "Steam Workshop" : "Browse Workshop") : root.useWeb ? "Open project…" : "Visit website ↗"
                primary: root.useSteam || root.useWeb
                glyph: !root.compact ? "" : !primary ? "link" :
                       root.useSteam && root.steam.clientInstalled && root.steam.knownAccount ? "link" : ""
                hint: root.useSteam && glyph === "link" ? "Open Steam Workshop in Steam" : text
                onClicked: {
                    if (root.useSteam) {
                        root.hub.cancel()
                        if (root.steam.clientInstalled && root.steam.knownAccount &&
                            Qt.openUrlExternally("steam://url/SteamWorkshopPage/431960")) return
                        root.workshopOpen = true
                    }
                    else if (root.useWeb) picker.open()
                    else if (!Qt.openUrlExternally("https://livelywallpaper.app/live-wallpapers/"))
                        root.notice("Could not open the browser.")
                }
            }
        }
        RowLayout {
            visible: root.tab === 0 && !root.useWeb
            Layout.fillWidth: true
            spacing: 9
            TextField {
                id: query
                objectName: "wall-live-search"
                Layout.fillWidth: true; Layout.minimumWidth: 130; Layout.maximumWidth: 460
                leftPadding: 41; rightPadding: 38
                font.family: Theme.fontFamily; font.pixelSize: Theme.px(14)
                implicitHeight: 40
                color: Theme.text; placeholderTextColor: Theme.muted
                maximumLength: 120; selectByMouse: true
                placeholderText: root.useSteam ? "Filter local wallpapers" : "Search live wallpapers"
                onTextChanged: if (root.started && root.steamActive) grid.positionViewAtBeginning()
                onAccepted: if (root.useSteam) grid.forceActiveFocus(); else root.search()
                background: Rectangle {
                    color: Theme.panel; radius: Theme.radius
                    border.color: query.activeFocus ? Theme.tint : Theme.line
                }
                Icon { anchors.left: parent.left; anchors.leftMargin: 13; anchors.verticalCenter: parent.verticalCenter; name: "search"; color: Theme.muted }
                QuickButton {
                    visible: !!query.text
                    anchors.right: parent.right; anchors.rightMargin: 3; anchors.verticalCenter: parent.verticalCenter
                    text: "Clear"; glyph: "x"; iconSize: 14
                    onClicked: { query.clear(); if (!root.useSteam) root.search() }
                }
            }
            QuickButton {
                visible: !root.useSteam
                text: root.hub.busy ? "Cancel" : "Search"
                framed: true; implicitHeight: 40
                onClicked: root.hub.busy ? root.cancelLoading() : root.search()
            }
            Item { Layout.fillWidth: true }
            QuickButton {
                objectName: "wall-steam-auto"
                visible: root.useSteam && !!root.steam.folder.toString()
                text: root.compact ? "Auto" : "Auto-detect"
                onClicked: { root.hub.cancel(); query.clear(); root.steam.reset() }
            }
            QuickButton {
                objectName: "wall-steam-folder"
                visible: root.useSteam
                text: "Choose folder…"; framed: true; implicitHeight: 40
                onClicked: picker.open()
            }
            QuickButton {
                objectName: "wall-steam-refresh"
                visible: root.useSteam
                enabled: !root.steam.busy
                text: "Refresh library"; glyph: "refresh-cw"; implicitHeight: 40
                onClicked: root.search()
            }
        }
        ColumnLayout {
            visible: root.tab === 1
            Layout.fillWidth: true
            spacing: 12
            RowLayout {
                Layout.fillWidth: true
                spacing: 9
                PreferenceSelect {
                    id: category
                    objectName: "wall-photo-category"
                    model: root.sources.map(row => row[0])
                    Layout.preferredWidth: 176; Layout.minimumWidth: 110
                }
                QuickButton {
                    objectName: "wall-hdq"
                    text: "Browse HDQWalls ↗"; primary: true
                    onClicked: root.browse()
                }
                Item { Layout.fillWidth: true }
                QuickButton {
                    objectName: "wall-open-photo"
                    text: "Open photo…"; framed: true
                    onClicked: picker.open()
                }
            }
            QuickLabel {
                Layout.fillWidth: true; wrapMode: Text.Wrap
                text: root.inbox.watching ? "Waiting for the next picture in Downloads. It will open here for preview."
                      : "HDQWalls opens in your browser. Download a photo to preview it here, or drop a file into this window."
                color: root.inbox.watching ? Theme.tint : Theme.muted
                font.pixelSize: Theme.px(13)
            }
            RowLayout {
                Layout.fillWidth: true
                QuickLabel {
                    Layout.fillWidth: true
                    font.weight: Font.DemiBold
                    text: "Recent photos in Downloads"
                }
                QuickButton {
                    visible: root.inbox.watching
                    text: "Stop waiting"; onClicked: root.inbox.stop()
                }
                QuickButton { glyph: "refresh-cw"; text: "Refresh"; onClicked: root.inbox.refresh() }
            }
        }
        RowLayout {
            visible: root.tab === 2
            Layout.fillWidth: true
            PreferenceSelect {
                objectName: "wall-albums"
                Layout.preferredWidth: 232
                model: root.choices
                currentIndex: root.choices.indexOf(root.album)
                onActivated: index => root.album = root.choices[index]
            }
            QuickLabel {
                Layout.fillWidth: true; color: Theme.muted
                text: root.results.length === 1 ? "1 wallpaper" : root.results.length + " wallpapers"
            }
            QuickButton {
                objectName: "wall-new-collection"
                text: "+   New collection"; framed: true
                onClicked: sheet.startNew(false)
            }
        }
        QuickLabel {
            Layout.fillWidth: true
            visible: !!text && !sheet.visible
            wrapMode: Text.Wrap
            font.pixelSize: Theme.px(13)
            color: root.hub.error ? "#ffb195" : Theme.muted
            text: root.hub.error || (root.webActive ? "Move the pointer to interact. Open a local HTML, PKG, scene.json or project.json file."
                 : root.steamActive && root.results.length ? root.steam.message
                 : root.tab === 0 && !root.useSteam && !root.hub.busy && root.results.length ? root.hub.message : "")
        }
        Item {
            Layout.fillWidth: true; Layout.fillHeight: true
            GridView {
                id: grid
                objectName: "wall-grid"
                anchors.fill: parent
                anchors.rightMargin: -10
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                readonly property int columns: Math.max(1, Math.min(5, Math.floor(width / Theme.px(247))))
                cellWidth: Math.floor((width-3) / columns)
                cellHeight: Math.round((cellWidth - 20) * 9 / 16) + 50
                model: root.livelyActive ? liveCatalog : root.results
                keyNavigationEnabled: true
                ScrollBar.vertical: ScrollBar {}
                Keys.onReturnPressed: if (currentIndex >= 0) root.preview(currentIndex)

                // Prefetch one row before the end, including when a short
                // initial page fits entirely inside the window.
                readonly property bool nearEnd: height > 0 &&
                    contentY + height >= originY + contentHeight - cellHeight
                readonly property bool canLoadNext: root.started && root.livelyActive &&
                    home.visible && root.visible && root.visibility !== Window.Minimized &&
                    !picker.visible && !sheet.visible && root.hub.more &&
                    !root.hub.busy && !root.hub.error && !root.autoPagingPaused
                function scheduleNext() {
                    if (!root.started) return
                    if (canLoadNext && nearEnd) nextPage.restart()
                    else nextPage.stop()
                }
                onNearEndChanged: scheduleNext()
                onCanLoadNextChanged: scheduleNext()
                Timer {
                    id: nextPage
                    interval: 150
                    onTriggered: {
                        if (grid.canLoadNext && grid.nearEnd)
                            root.hub.search(query.text, true)
                    }
                }
                footer: Item {
                    width: grid.width
                    height: root.livelyActive && root.hub.more ? 60 : 0
                    visible: height > 0
                    Row {
                        anchors.centerIn: parent; spacing: 8
                        visible: root.hub.busy
                        BusyIndicator { width: 24; height: 24; running: parent.visible }
                        QuickLabel { text: "Loading more wallpapers…"; anchors.verticalCenter: parent.verticalCenter; color: Theme.muted }
                    }
                    QuickButton {
                        objectName: "wall-retry-page"
                        anchors.centerIn: parent
                        visible: !root.hub.busy && (!!root.hub.error || root.autoPagingPaused)
                        text: root.hub.error ? "Retry" : "Resume loading"
                        framed: true
                        onClicked: {
                            root.autoPagingPaused = false
                            root.hub.search(query.text, true)
                        }
                    }
                }
                delegate: AbstractButton {
                    id: card
                    required property int index
                    required property var model
                    readonly property var modelData: (root.livelyActive ? model.wallpaper : model.modelData) || ({})
                    objectName: "wall-card-" + index
                    width: grid.cellWidth - 14; height: grid.cellHeight - 13
                    hoverEnabled: true
                    text: modelData.name || ""
                    padding: 0
                    activeFocusOnTab: true
                    Accessible.name: text
                    onClicked: root.preview(index)
                    Keys.onReturnPressed: root.preview(index)
                    background: Rectangle {
                        color: card.hovered ? Theme.hover : Theme.panel
                        radius: Theme.radius
                        border.color: card.visualFocus || card.hovered ? Theme.tint : Theme.line
                        Behavior on color { ColorAnimation { duration: Theme.ms(120) } }
                    }
                    contentItem: Item {
                        Item {
                            id: cover
                            x: 3; y: 3; width: parent.width-6
                            height: parent.height - 41
                            clip: true
                            Icon {
                                visible: art.status !== Image.Ready
                                anchors.centerIn: parent; size: 30; color: Theme.muted
                                name: card.modelData.live ? "video-camera" : "image"
                            }
                            Image {
                                id: art
                                anchors.fill: parent
                                source: card.modelData.thumb || ""
                                asynchronous: true; autoTransform: true
                                sourceSize: Qt.size(640,400)
                                fillMode: Image.PreserveAspectCrop
                                scale: card.hovered ? 1.035 : 1
                                Behavior on scale { NumberAnimation { duration: Theme.ms(160); easing.type: Easing.OutCubic } }
                            }
                            Rectangle {
                                x: 9; y: 9
                                visible: !!card.modelData.live || !!card.modelData.missing
                                width: badge.implicitWidth + 16; height: 22; radius: 6; color: "#ad090b15"
                                QuickLabel {
                                    id: badge
                                    anchors.centerIn: parent
                                    text: card.modelData.missing ? "Missing" : card.modelData.scene ? (card.modelData.badge || "Scene") : card.modelData.web ? "Web" : "Live" + (card.modelData.resolution ? "  ·  " + card.modelData.resolution : "")
                                    font.pixelSize: Theme.px(11); font.weight: Font.Medium
                                }
                            }
                            Rectangle {
                                anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 8
                                objectName: "wall-bookmark-" + card.index
                                visible: {
                                    const revision = root.hub.revision
                                    return root.tab === 0 && root.hub.bookmarked(card.modelData.url)
                                }
                                width: 27; height: 29; radius: 7; color: "#bd111321"
                                WallpaperMark { anchors.centerIn: parent; filled: true; ink: "white" }
                            }
                        }
                        QuickLabel {
                            anchors.left: parent.left; anchors.right: parent.right; anchors.leftMargin: 12; anchors.rightMargin: 12
                            anchors.top: cover.bottom; height: 36
                            text: card.text; font.weight: Font.Medium; font.pixelSize: Theme.px(13)
                        }
                    }
                    ToolTip.visible: hovered && text.length > 29
                    ToolTip.delay: 650; ToolTip.text: text.replace(/&/g, "&amp;").replace(/</g, "&lt;")
                }
            }
            Column {
                visible: root.results.length === 0
                anchors.centerIn: parent
                width: parent.width - 30; spacing: 12
                BusyIndicator { running: root.loading && home.visible; visible: running; anchors.horizontalCenter: parent.horizontalCenter }
                Icon {
                    visible: !root.loading
                    anchors.horizontalCenter: parent.horizontalCenter
                    name: root.tab === 0 ? "video-camera" : root.tab === 1 ? "image" : "folder"
                    color: Theme.tint; size: 34
                }
                QuickLabel {
                    width: parent.width; horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap; color: Theme.muted
                    text: root.webActive ? "Open a local HTML or Scene wallpaper." : root.steamActive ? (root.steam.items.length ? "No wallpapers match this search." : root.steam.message)
                        : root.tab === 0 ? root.hub.message || "No live wallpapers to display."
                        : root.tab === 1 ? "Open a downloaded photo to see it here."
                        : "Use Save in a wallpaper preview to add it to your collection."
                }
                QuickLabel {
                    visible: root.steamActive && !root.loading && !root.steam.items.length
                    width: parent.width; horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap; color: Theme.muted; font.pixelSize: Theme.px(13)
                    text: "Luma reads Steam downloads directly; signing in and subscribing are handled by the official Steam client."
                }
                QuickButton {
                    visible: root.steamActive && !root.loading && !root.steam.items.length
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: root.steam.clientInstalled ? "Open Steam Workshop" : "Get Steam"
                    primary: true
                    onClicked: {
                        const url = root.steam.clientInstalled
                            ? "steam://url/SteamWorkshopPage/431960" : "https://store.steampowered.com/about/"
                        if (!Qt.openUrlExternally(url))
                            root.notice("Could not open Steam. Launch the official client and sign in.")
                    }
                }
                QuickButton {
                    visible: root.tab === 0 && !root.useWeb && !root.useSteam && !root.hub.busy
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "Try again"; framed: true; onClicked: root.search()
                }
            }
        }
    }
    DropArea {
        id: drop
        anchors.fill: parent
        enabled: !root.viewing && !root.exploring && !picker.visible && !sheet.visible
        onEntered: drag => { drag.accepted = drag.hasUrls && drag.urls.length === 1 }
        onDropped: event => {
            if (event.hasUrls && event.urls.length === 1) {
                root.inbox.stop()
                root.openImport(event.urls[0])
                event.acceptProposedAction()
            }
        }
        Rectangle {
            anchors.fill: parent; anchors.margins: 10; radius: Theme.radius
            visible: drop.containsDrag
            color: Qt.alpha(Theme.panel,.95); border.color: Theme.tint; border.width: 2
            QuickLabel { anchors.centerIn: parent; text: "Drop a photo, HTML, Scene or PKG file"; font.pixelSize: Theme.px(20) }
        }
    }
    Timer { id: dismiss; interval: 2600; onTriggered: root.toast = "" }
    Rectangle {
        visible: !!root.toast; radius: Theme.radius
        anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom
        anchors.bottomMargin: 84
        width: Math.min(parent.width-40,confirmation.implicitWidth+38); height: 44
        color: Theme.panel; border.color: Theme.tint
        QuickLabel {
            id: confirmation
            anchors.centerIn: parent; width: parent.width-30
            horizontalAlignment: Text.AlignHCenter; text: root.toast
        }
    }
}
