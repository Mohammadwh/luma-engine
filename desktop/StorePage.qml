pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: page
    objectName: "appearance-store"
    implicitHeight: 580
    implicitWidth: 700
    readonly property var service: typeof lumaStore === "undefined" ? null : lumaStore
    readonly property bool busy: !!service?.busy
    readonly property bool compact: width < Theme.px(570)
    property bool includeThemes: false
    property bool includeWidgets: false
    signal useWidget(var spec)
    signal useTheme(int index)
    property string initialSection: ""
    property string section: initialSection
    property string feed: "all"
    property bool sourceLoaded: false
    property string tag: ""
    property var selection: null
    readonly property bool inspecting: !!selection
    readonly property bool sidebar: width >= Theme.px(1000) && height >= Theme.px(555)
    // Name, glyph and additional search terms. The empty key means All.
    readonly property var taxonomy: [
        ["","grid",""], ["Login screens","lock","صفحه ورود صفحهٔ ورود لاگین قفل"],
        ["Clocks","clock","ساعت"], ["Styles","image","تم استایل ظاهر"],
        ["Widgets","grid","ویجت ابزارک دسکتاپ"], ["Music & audio","music","موسیقی موزیک صدا اکولایزر"],
        ["System & devices","monitor","سیستم سخت افزار مانیتور"],
        ["Calendars","list","تقویم"], ["Weather","sun","هواشناسی آب و هوا"],
        ["Taskbar","minus","تسک بار نوار وظیفه"], ["Productivity","clipboard","بهره وری یادداشت"],
        ["Tools","settings","ابزار"], ["Games","keyboard","بازی"], ["Other","ellipsis","سایر"]
    ]
    // Empty categories disappear once the local inventory is known.
    readonly property var sections: taxonomy.filter(row => !row[0] || counts.has(row[0]) || section === row[0])
    readonly property var kinds: WidgetCatalog.kinds.concat(["login"])

    // Index once per catalog. Category changes only filter local rows.
    readonly property var catalog: {
        const rows = [], counts = new Map();
        const aliases = new Map(taxonomy.map(row => [row[0],row[2]]));
        const entries = sourceLoaded ? Array.from(service?.items || []) : [];
        // Only bundled palettes use the local Apply action. Space them out
        // in All, keeping them together when the user chooses Styles.
        if (includeThemes && feed === "all") Theme.palettes.forEach((preset,index) => {
            entries.splice(2+7*index,0,{
                id:"palette:"+index,kind:"palette",preset:index,section:"Styles",
                name:preset[0],author:"Built-in theme",accent:preset[2],
                tags:["Color themes","Built-in"],source:"Luma",
                description:"Use the " + preset[0] + " palette for windows, panels, taskbar and accent colors."
            });
        });
        // Built-ins work offline. List each once in All and let Widgets
        // cross-cut the purpose categories, including third-party designs.
        if (includeWidgets && feed === "all") WidgetCatalog.entries.forEach((entry,index) => {
            entries.splice(3 + 4*index,0,{
                id:"builtin:"+entry.kind,kind:entry.kind,builtin:true,desktopWidget:true,
                name:entry.name,author:"Built-in widget",section:entry.section,source:"Luma",
                tags:["Desktop widget","Built-in",WidgetCatalog.groups[entry.group]],
                description:entry.description,aliases:entry.aliases,widget:{kind:entry.kind}
            });
        });
        for (const item of entries) {
            const name = item.section || "Other";
            const tags = Array.from(new Set(item.tags || []));
            if (item.kind !== "palette" && !kinds.includes(item.kind)) continue;
            const isWidget = !!item.desktopWidget;
            const terms = [item.name,item.rawId || item.id,item.author,item.summary,item.description,
                           name,aliases.get(name),item.aliases,isWidget ? "widgets " + aliases.get("Widgets") : "",...tags].join(" ").toLowerCase();
            rows.push({item:item,section:name,tags:tags,terms:terms,isWidget:isWidget});
            for (const key of (isWidget ? ["",name,"Widgets"] : ["",name])) {
                counts.set(key,(counts.get(key) || 0)+1);
            }
        }
        return {rows:rows,counts:counts};
    }
    readonly property var counts: catalog.counts
    readonly property var filtered: {
        const rows = [], totals = new Map();
        for (const row of catalog.rows) {
            if (section === "Widgets" ? !row.isWidget : section && row.section !== section) continue;
            rows.push(row);
            for (const label of row.tags) totals.set(label,(totals.get(label) || 0)+1);
        }
        const labels = Array.from(totals.keys()).sort((a,b) => totals.get(b)-totals.get(a) || a.localeCompare(b));
        const choices = ["All tags"].concat(labels.map(label => label + "  (" + totals.get(label) + ")"));
        return {rows:rows,labels:labels,choices:choices};
    }
    readonly property var matches: {
        const phrase = search.text.trim().toLowerCase().replace(/\u200c/g," ");
        const results = [];
        for (const row of filtered.rows) {
            if (tag && !row.tags.includes(tag)) continue;
            if (phrase && !row.terms.includes(phrase)) continue;
            results.push(row);
        }
        return results;
    }
    onFilteredChanged: if (tag && !filtered.labels.includes(tag)) tag = ""
    function showSection(name) {
        if (section === name) return;
        tag = "";
        section = name;
    }
    function browse(refresh) {
        if (!service || busy) return;
        service.browse(feed,refresh);
        sourceLoaded = true;
    }
    function use(item) {
        if (item.builtin) useWidget(item.widget);
        else if (item.kind === "palette") useTheme(item.preset);
        else service.install(item.id);
    }
    function action(item) {
        if (item.builtin || (item.provider === "luma" && item.desktopWidget)) return "Add widget";
        if (item.kind === "palette") return "Apply theme";
        if (item.kind === "login") return item.installed ? "Use style" : "Get style";
        return item.installed ? "Add again" : "Get & add";
    }
    function credit(item) {
        return [item.author || item.section, item.version].filter(Boolean).join("  ·  ");
    }
    function find() {
        selection = null;
        search.forceActiveFocus();
        search.selectAll();
    }
    function back() {
        if (!inspecting) return false;
        selection = null;
        grid.forceActiveFocus();
        return true;
    }
    Shortcut { sequence: "Escape"; enabled: page.inspecting; onActivated: page.back() }
    Component.onCompleted: browse(false)
    onBusyChanged: if (!busy && !sourceLoaded) browse(false)
    Component.onDestruction: if (service) service.cancelPreviews()

    component Artwork: Rectangle {
        id: art
        required property var entry
        property bool expanded: false
        property bool local: false
        readonly property var info: entry.item
        readonly property bool theme: info.kind === "palette"
        readonly property bool localLogin: info.provider === "luma" && info.kind === "login"
        readonly property bool widget: info.kind !== "login" && !theme
        readonly property color accent: /^#[0-9a-f]{6}$/i.test(info.accent) ? info.accent : Theme.accent
        readonly property bool picture: !local && image.status === Image.Ready
        property string path: ""
        property string failure: ""
        property bool waiting: false
        radius: 7
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.tint(Theme.base,Qt.alpha(art.accent,.22)) }
            GradientStop { position: 1; color: Qt.tint(Theme.base,"#32000000") }
        }
        function request() {
            if (theme || info.builtin || info.provider === "luma" || !page.service) return;
            path = page.service.previewUrl(info.id) || (info.hasPreview ? "" : info.preview || "");
            if (path || !info.hasPreview) return;
            failure = "";
            waiting = true;
            page.service.requestPreview(info.id,expanded);
        }
        // Wheel flings can cross hundreds of cards. Give the viewport a
        // moment to settle and drop pending jobs when a card goes away.
        Timer { interval: art.expanded ? 1 : 105; running: true; onTriggered: art.request() }
        Component.onDestruction: {
            if (waiting && !expanded && page.service && info) page.service.cancelPreview(info.id);
        }
        Connections {
            target: page.service
            function onPreviewReady(id, url, error) {
                if (id !== art.info.id) return;
                art.waiting = false;
                art.failure = error || "";
                art.path = String(url || "");
            }
        }
        Image {
            id: image
            objectName: art.expanded ? "store-preview-picture" : "store-thumb-" + art.info.id
            anchors.fill: parent
            anchors.margins: 3
            asynchronous: true
            smooth: true
            visible: art.picture
            sourceSize: art.expanded ? Qt.size(1600,1000) : Qt.size(600,340)
            fillMode: Image.PreserveAspectFit
            // Only the helper's bounded, decoded local images are used.
            source: /^file:\/\/\//.test(art.path) ? art.path : ""
            onStatusChanged: if (image.status === Image.Error) art.failure = "The preview image could not be opened."
        }
        Loader {
            anchors.centerIn: parent
            active: art.widget && !art.picture
            sourceComponent: WidgetFace {
                preview: true
                spec: art.info.widget?.kind ? art.info.widget : {kind:art.info.kind,color:art.accent}
                scale: Math.max(.01,Math.min((art.width-28)/width,(art.height-22)/height,art.expanded ? 2 : 1.25))
            }
        }
        Loader {
            active: art.theme
            anchors.fill: parent
            sourceComponent: PalettePreview { presetIndex: art.info.preset ?? 0 }
        }
        Loader {
            active: art.localLogin
            anchors.fill: parent
            sourceComponent: LoginFace {
                accent: art.info.widget.loginAccent
                surface: art.info.widget.loginSurface
                dimming: art.info.widget.loginDim
                placement: art.info.widget.loginLayout
                style: art.info.widget.loginStyle
                wallpaper: Theme.defaultWallpaper
            }
        }
        Column {
            visible: !art.picture && !art.widget && !art.theme && !art.localLogin
            width: parent.width - 20
            anchors.centerIn: parent
            spacing: 7
            Icon {
                name: art.info.kind === "login" ? "lock" : "image"
                color: Theme.tint
                size: 27
                anchors.horizontalCenter: parent.horizontalCenter
            }
            QuickLabel {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                color: Theme.muted
                font.pixelSize: Theme.px(12)
                text: art.failure ? "Preview unavailable" : art.info.hasPreview ? "Loading preview…" : "No published image"
            }
        }
    }

    component CategoryButton: QuickButton {
        id: option
        required property int index
        readonly property var dataRow: page.sections[index] || page.taxonomy[0]
        readonly property string key: dataRow[0]
        readonly property int total: page.counts.get(key) || 0
        objectName: "store-section-" + (key || "All")
        text: key || "All"
        Accessible.name: text + ", " + total
        Accessible.selected: primary
        primary: page.section === key
        framed: !page.sidebar
        onClicked: page.showSection(key)
        contentItem: RowLayout {
            spacing: 7
            Item { implicitWidth: page.sidebar ? 5 : 2; Layout.fillWidth: !page.sidebar }
            Icon { name: option.dataRow[1]; size: 16; color: option.ink }
            QuickLabel {
                text: option.text
                color: option.ink
                font.pixelSize: Theme.px(13)
                font.weight: option.primary ? Font.DemiBold : Font.Normal
                Layout.fillWidth: page.sidebar
                Layout.minimumWidth: 0
            }
            QuickLabel {
                visible: page.sidebar
                color: option.primary ? option.ink : Theme.muted
                font.pixelSize: Theme.px(12)
                text: option.total
            }
            Item { implicitWidth: page.sidebar ? 5 : 2; Layout.fillWidth: !page.sidebar }
        }
    }

    Rectangle {
        id: navigation
        visible: page.sidebar && !page.inspecting
        anchors { top: parent.top; bottom: parent.bottom; left: parent.left }
        width: Theme.px(222)
        radius: 10
        color: "#08ffffff"
        border.color: Theme.line
        Column {
            anchors { fill: parent; margins: 8 }
            spacing: 3
            QuickLabel {
                text: "Categories"
                color: Theme.muted
                font.pixelSize: Theme.px(13)
                font.weight: Font.DemiBold
                leftPadding: 12
                height: 32
            }
            Repeater {
                model: page.sidebar ? page.sections.length : 0
                CategoryButton {
                    width: navigation.width-16
                    height: Math.min(42,Math.floor((navigation.height-48)/page.sections.length)-3)
                }
            }
        }
    }
    Column {
        id: controls
        x: page.sidebar ? navigation.width+14 : 0
        width: page.width-x
        visible: !page.inspecting
        spacing: 8
        RowLayout {
            id: shortcuts
            visible: !page.sidebar
            width: parent.width
            spacing: 6
            readonly property int pinned: page.sidebar || width < Theme.px(590) ? 0 : Math.min(Math.max(0,page.sections.length-1),width >= Theme.px(818) ? 5 : 4)
            Repeater {
                model: shortcuts.pinned
                CategoryButton {
                    Layout.fillWidth: true
                    Layout.preferredWidth: Theme.px([72,137,94,90,144][index])
                }
            }
            PreferenceSelect {
                objectName: "store-category"
                Accessible.name: "Category"
                Layout.fillWidth: true
                Layout.preferredWidth: Theme.px(165)
                readonly property var options: page.sections.slice(shortcuts.pinned)
                model: options.map(row =>
                    (row[0] || "All") + "  (" + (page.counts.get(row[0]) || 0) + ")")
                currentIndex: options.findIndex(row => row[0] === page.section)
                displayText: currentIndex < 0 ? "More categories" : currentText
                onActivated: index => { if (options[index]) page.showSection(options[index][0]); }
            }
        }
        GridLayout {
            width: parent.width
            columns: page.compact ? 2 : 4
            columnSpacing: 7; rowSpacing: 7
            TextField {
                id: search
                objectName: "store-search"
                Layout.fillWidth: true
                Layout.minimumWidth: 20
                Layout.preferredHeight: 35
                leftPadding: 35; rightPadding: 30
                color: Theme.text
                placeholderTextColor: Theme.muted
                placeholderText: page.width < 800 ? "Search store" : "Search by name, author or tag"
                selectByMouse: true
                maximumLength: 150
                font.family: Theme.fontFamily
                font.pixelSize: Theme.px(14)
                selectionColor: Theme.selection
                Keys.onEscapePressed: clear()
                background: Rectangle {
                    color: "#10ffffff"; radius: 7
                    border.color: search.activeFocus ? Theme.tint : Theme.line
                }
                Icon { name:"search"; size:16; x:11; anchors.verticalCenter: parent.verticalCenter }
                QuickButton {
                    glyph:"x"; visible: !!search.text
                    iconSize: 13; width: 28; height: 28
                    anchors.right: parent.right; anchors.rightMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Clear search"
                    onClicked: search.clear()
                }
            }
            QuickButton {
                objectName: "store-refresh"
                Layout.alignment: Qt.AlignRight
                enabled: !!page.service
                glyph: page.busy ? "x" : "refresh-cw"
                text: page.busy ? "Cancel" : "Refresh catalog"
                framed: true
                onClicked: page.busy ? page.service.cancel() : page.browse(true)
            }
            PreferenceSelect {
                objectName: "store-feed"
                Accessible.name: "Catalog source"
                Layout.preferredWidth: Theme.px(168)
                Layout.minimumWidth: 76
                Layout.fillWidth: page.compact
                enabled: !!page.service && !page.busy
                model: ["Luma · Offline", "Omarchy · Online", "Ryostore · Online"]
                readonly property var feeds: ["all", "community", "legacy"]
                currentIndex: feeds.indexOf(page.feed)
                onActivated: index => {
                    if (!feeds[index] || feeds[index] === page.feed) return;
                    page.feed = feeds[index];
                    page.tag = "";
                    page.section = "";
                    search.clear();
                    page.browse(false);
                }
            }
            PreferenceSelect {
                objectName: "store-tag"
                Accessible.name: "Tag"
                Layout.preferredWidth: page.compact ? 142 : Math.min(245,page.width*.25)
                Layout.fillWidth: page.compact
                Layout.minimumWidth: 40
                enabled: count > 1
                model: page.filtered.choices
                currentIndex: page.filtered.labels.indexOf(page.tag)+1
                onActivated: index => page.tag = index > 0 ? page.filtered.labels[index-1] : ""
            }
        }
        QuickLabel {
            width: parent.width
            visible: !page.busy && page.height > 265 && page.catalog.rows.length > 0
            text: (page.section || "All") + "    ·    " + page.matches.length + (page.matches.length === 1 ? " result" : " results")
            color: Theme.muted
            font.pixelSize: Theme.px(13)
        }
    }

    QuickLabel {
        id: storeStatus
        objectName: "store-status"
        anchors.top: page.inspecting ? parent.top : controls.bottom
        anchors.topMargin: !page.inspecting && text ? 6 : 0
        x: page.inspecting ? 0 : controls.x
        width: page.width-x
        visible: !!text
        color: Theme.tint
        wrapMode: Text.Wrap
        maximumLineCount: 2
        text: !page.service ? (page.catalog.rows.length ? "Offline · Local designs" : "Store service unavailable.") : page.service.message || (page.busy ? "Working…" : "")
    }

    GridView {
        id: grid
        objectName: "store-grid"
        visible: !page.inspecting
        anchors { top: storeStatus.visible ? storeStatus.bottom : controls.bottom; topMargin: 9; left: controls.left; right: parent.right; bottom: parent.bottom }
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        readonly property int columns: Math.max(1,Math.floor(width/(Theme.px(295)+12)))
        cellWidth: Math.floor((width-2)/columns)
        readonly property int artHeight: Math.max(105,Math.min(205,Math.round(cellWidth*.48)))
        cellHeight: artHeight + Theme.px(110) + 18
        cacheBuffer: Math.floor(cellHeight/2)
        model: page.matches
        onModelChanged: {
            if (wheel) wheel.stop();
            cancelFlick();
            currentIndex = -1;
            positionViewAtBeginning();
        }
        SmoothWheel { id: wheel; view: grid; step: Math.min(168,grid.cellHeight*.52) }
        ScrollBar.vertical: ScrollBar { policy: grid.contentHeight > grid.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }
        delegate: Rectangle {
            id: card
            required property var modelData
            required property int index
            readonly property var info: modelData.item
            objectName: "store-card-" + info.id
            width: grid.cellWidth-10
            height: grid.cellHeight-10
            radius: 11
            color: Qt.tint(Theme.panel, open.hovered ? Theme.hover : "#06ffffff")
            border.color: open.hovered || open.visualFocus ? Theme.tint : Theme.line
            Artwork {
                id: thumb
                x: 7; y: 7
                width: parent.width-14
                height: grid.artHeight
                entry: card.modelData
            }
            Column {
                anchors { left: parent.left; right: parent.right; leftMargin: 13; rightMargin: 13; top: thumb.bottom; topMargin: 8 }
                QuickLabel {
                    width: parent.width
                    height: Theme.px(24)
                    text: card.info.name || card.info.id
                    font.pixelSize: Theme.px(16)
                    font.weight: Font.DemiBold
                }
                QuickLabel {
                    width: parent.width
                    height: Theme.px(19)
                    text: page.credit(card.info)
                    color: Theme.muted
                    font.pixelSize: Theme.px(12)
                }
            }
            AbstractButton {
                id: open
                objectName: "store-preview-" + card.info.id
                anchors.fill: parent
                hoverEnabled: true
                Accessible.name: "Preview " + card.info.name
                onClicked: page.selection = card.modelData
                Keys.onReturnPressed: clicked()
            }
            RowLayout {
                anchors { left: parent.left; leftMargin: 12; right: parent.right; rightMargin: 10; bottom: parent.bottom; bottomMargin: 10 }
                spacing: 6
                QuickLabel {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: card.modelData.section
                    font.pixelSize: Theme.px(12)
                    color: Theme.tint
                }
                QuickButton {
                    objectName: "store-open-" + card.info.id
                    text: "Preview"
                    framed: true
                    onClicked: open.clicked()
                }
                QuickButton {
                    objectName: "store-get-" + card.info.id
                    enabled: card.info.builtin || card.info.kind === "palette" || !page.busy
                    text: page.action(card.info)
                    primary: true
                    onClicked: page.use(card.info)
                }
            }
        }
        QuickLabel {
            anchors.centerIn: parent
            width: parent.width-20
            horizontalAlignment: Text.AlignHCenter
            visible: !!page.service && !page.busy && !grid.count && (!storeStatus.text || page.catalog.rows.length > 0)
            wrapMode: Text.Wrap
            text: !page.catalog.rows.length ? "No items available. Refresh the catalog to try again."
                  : "No results. Try another category or search."
            color: Theme.muted
        }
    }

    // Keep the grid alive underneath so closing a preview returns to the
    // same card and scroll position. No downloaded QML is ever loaded.
    Loader {
        active: page.inspecting
        visible: active
        anchors { top: storeStatus.visible ? storeStatus.bottom : parent.top; topMargin: storeStatus.text ? 6 : 0; left: parent.left; right: parent.right; bottom: parent.bottom }
        sourceComponent: Item {
            id: details
            objectName: "store-detail"
            readonly property var entry: page.selection || ({item:{},tags:[]})
            readonly property var info: entry.item
            RowLayout {
                id: actions
                width: parent.width
                spacing: 7
                QuickLabel {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    font.weight: Font.DemiBold
                    font.pixelSize: Theme.px(17)
                    text: details.info.name
                }
                QuickButton {
                    objectName: "store-source-" + details.info.id
                    visible: details.info.kind !== "palette" && !details.info.builtin && details.info.provider !== "luma"
                    text: "View source"
                    glyph: "link"
                    framed: true
                    onClicked: page.service.source(details.info.id)
                }
                QuickButton {
                    objectName: "store-install"
                    enabled: details.info.builtin || details.info.kind === "palette" || !page.busy
                    text: page.action(details.info)
                    primary: true
                    onClicked: page.use(details.info)
                }
            }
            Flickable {
                id: body
                anchors { top: actions.bottom; topMargin: 10; left: parent.left; right: parent.right; bottom: parent.bottom }
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                contentWidth: width
                contentHeight: copy.height + 12
                SmoothWheel { view: body; step: 112 }
                ScrollBar.vertical: ScrollBar {}
                Column {
                    id: copy
                    width: body.width-12
                    spacing: 9
                    Artwork {
                        id: preview
                        objectName: "store-artwork"
                        entry: details.entry
                        expanded: true
                        width: parent.width
                        height: Math.max(114,Math.min(width*.65,body.height*.63,680))
                        // Only the expanded card owns a player. Keep the
                        // poster visible until the first local frame is ready.
                        AnimatedImage {
                            id: movie
                            objectName: "store-animation"
                            anchors { fill: parent; margins: 3 }
                            z: 3
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                            asynchronous: true
                            readonly property bool ready: movie.status === Image.Ready && frameCount > 1
                            readonly property bool available: ready && !preview.local
                            property bool pending: false
                            property bool requested: false
                            property string failure: ""
                            visible: available
                            paused: preview.local || !preview.visible
                                    || movie.Window.visibility === Window.Minimized
                            // Wait for the poster job. It may already have
                            // downloaded and verified the animation input.
                            function request() {
                                if (!details.info.id || preview.theme || !page.service || pending) return;
                                if (!details.info.motion && !page.service.hasMotion?.(details.info.id)) return;
                                failure = "";
                                requested = pending = true;
                                page.service.requestMotion(details.info.id);
                            }
                            // The normalizer sets repeat forever. Restart finite cached
                            // loops created by previous releases without user controls.
                            Timer {
                                interval: 16
                                running: movie.available && !movie.playing && !movie.paused
                                onTriggered: { movie.currentFrame = 0; movie.playing = true }
                            }
                            Timer {
                                interval: 1
                                running: !movie.requested && (!!preview.path || !!preview.failure)
                                onTriggered: movie.request()
                            }
                            Connections {
                                target: page.service
                                ignoreUnknownSignals: true
                                function onMotionReady(id, url, error) {
                                    if (!movie.pending || id !== details.info.id) return;
                                    movie.pending = false;
                                    movie.failure = error || "";
                                    if (!error && /^file:\/\/\//.test(url)) movie.source = url;
                                }
                            }
                            Component.onDestruction: if (pending && page.service) page.service.cancelMotion()
                            onStatusChanged: if (movie.status === Image.Error) failure = "Unable to play this animation."
                        }
                    }
                    RowLayout {
                        width: parent.width
                        QuickLabel {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            font.pixelSize: Theme.px(13)
                            color: Theme.muted
                            wrapMode: Text.Wrap
                            text: preview.theme ? "Theme preview"
                                : preview.localLogin ? "Luma login preview"
                                : movie.available ? "Animated preview"
                                : !preview.local && movie.pending ? "Loading animation…"
                                : !preview.local && movie.failure ? movie.failure
                                : preview.picture ? details.info.source + " preview"
                                : preview.widget ? "Luma widget preview"
                                : preview.failure || (details.info.hasPreview ? "Loading preview…" : "No image supplied by the publisher.")
                        }
                        QuickButton {
                            visible: preview.widget && !!preview.path && !preview.failure
                            text: preview.local ? "Catalog image" : "Luma preview"
                            framed: true
                            onClicked: preview.local = !preview.local
                        }
                        QuickButton {
                            visible: !!movie.failure && !preview.local
                            text: "Retry animation"
                            objectName: "store-motion-retry"
                            framed: true
                            onClicked: { movie.source = ""; movie.request(); }
                        }
                        QuickButton {
                            visible: !!preview.failure && !movie.available && !movie.pending && !movie.failure
                            text: "Retry preview"
                            framed: true
                            onClicked: preview.request()
                        }
                    }
                    QuickLabel {
                        width: parent.width
                        font.pixelSize: Theme.px(19)
                        font.weight: Font.DemiBold
                        text: details.info.name || details.info.id
                        wrapMode: Text.Wrap
                    }
                    QuickLabel {
                        width: parent.width
                        color: Theme.tint
                        wrapMode: Text.Wrap
                        text: [page.credit(details.info),details.info.source,details.entry.tags.join("  ·  ")].filter(Boolean).join("    /    ")
                    }
                    QuickLabel {
                        width: parent.width
                        objectName: "store-description"
                        wrapMode: Text.Wrap
                        text: details.info.description || details.info.summary || details.info.id
                    }
                    Rectangle {
                        width: parent.width
                        height: note.implicitHeight+22
                        radius: 8
                        color: Qt.alpha(Theme.tint,.07)
                        border.color: Theme.line
                        QuickLabel {
                            id: note
                            x: 13; y: 11
                            width: parent.width-26
                            color: Theme.muted
                            wrapMode: Text.Wrap
                            text: preview.theme ? "Replaces custom surface and accent colors. Your wallpaper and layout stay the same. Use Undo in Personalization to restore your colors."
                                : preview.localLogin ? "Opens this style in the login editor. Choose Apply login screen to enable it for everyone."
                                : details.info.kind === "login" && details.info.rawId === "enfield"
                                ? "Enfield plays a looping video with animated petals behind Luma’s sign-in and lock screens. Settings previews the still image. Choose Apply login screen to enable playback."
                                : details.info.kind === "login" ? "Get style imports the background as a still image and applies the colors in the login editor. Animations play in the Store only."
                                : "Adds a native Luma widget. Customize it in Desktop widgets."
                                  + (details.info.summary && details.info.summary !== details.info.description ? "\n"+details.info.summary : "")
                        }
                    }
                }
            }
        }
    }
}
