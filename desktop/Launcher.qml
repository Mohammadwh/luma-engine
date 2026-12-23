pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtCore as Core

Rectangle {
    id: launcher
    objectName: "start-menu"
    readonly property int desiredColumns: Theme.options.startColumns ?? 6
    readonly property bool folders: Theme.options.startPlaces ?? true
    readonly property string initialPage: (Theme.options.startAllApps ?? false) ? "all" : "start"
    implicitWidth: Math.max(618, desiredColumns * 90 + 60)
    implicitHeight: {
        const pinRows = Math.max(1, Math.min(3, Math.ceil(pinned.length / columns)));
        const folderRows = folders ? Math.min(3, Math.ceil((suggestions.length || places.length) / (width < 380 ? 1 : 2))) : 0;
        // Typing a query should not move the field under the pointer.
        return Math.min(678, Math.max(initialPage === "all" ? 535 : 0, 220 + pinRows * 90 + (folderRows ? 42 + folderRows * 52 : 0)));
    }
    radius: 15
    border.color: Theme.rim
    color: Theme.glass
    GlassPane {}
    BorderImage {
        anchors.fill: parent
        source: Theme.material ? Theme.texture(15) : ""
        opacity: 0.58
        border {
            left: 20
            top: 20
            right: 20
            bottom: 20
        }
    }
    Rectangle {
        anchors.fill: parent
        radius: parent.radius
        color: "transparent"
        border.color: Theme.rim
    }
    readonly property bool compact: height < 485 || (height < 575 && pinned.length > 12)
    readonly property int inset: Math.min(42, Math.round(width * 0.066))
    readonly property int columns: Math.max(2, Math.min(desiredColumns, Math.floor((width - 22) / 88)))
    readonly property bool opened: desk.popup === "launcher"
    readonly property string query: field.text.trim().toLowerCase()
    readonly property bool home: !query && page === "start"
    readonly property bool showPlaces: folders && home && places.length > 0 && height >= 370
    readonly property var prefs: typeof lumaSession !== "undefined" ? lumaSession : null
    readonly property string user: prefs && prefs.anonymous ? "User" : (prefs?.displayName || desk.userName || "User")
    readonly property bool letterAvatar: !!prefs?.monogram && !prefs.anonymous
    property string page: initialPage
    property bool navigating: false
    property string selectedId: ""
    property int current: 0
    property var customPins: null
    property string menu: ""
    property var menuApp
    property int menuX: 0
    property int menuY: 0
    property int menuIndex: 0
    readonly property var all: {
        const entries = Array.from(desk.apps);
        entries.push({
            id: "quick",
            name: "Quick settings",
            symbol: "wifi"
        });
        return entries.sort((a, b) => a.name.toLowerCase().localeCompare(b.name.toLowerCase()));
    }
    readonly property var places: Array.from(desk.apps).filter(item => item.id.startsWith("place:"))
    readonly property var pinned: {
        const entries = [];
        function add(app) {
            if (app && !entries.includes(app))
                entries.push(app);
        }
        if (customPins !== null) {
            for (const id of customPins)
                add(all.find(item => item.id === id));
            return entries;
        }
        for (const slot of ["files", "browser", "photos", "wallpaper", "mail", "music", "settings", "terminal", "code", "cube", "quick"])
            add(all.find(item => item.id === slot || item.favorite === slot));
        for (const favorite of [/calculator|kcalc/, /calendar|organizer/, /writer|word processor/, /spreadsheet|calc\.desktop/, /video|vlc|mpv/, /telegram|discord|element\.desktop/, /paint|gimp|krita/, /archive|ark\.desktop/, /system monitor|btop/, /pdf|okular/]) {
            if (entries.length >= 18)
                break;
            add(all.find(item => item.id.startsWith("app:") && favorite.test((item.name + " " + item.id).toLowerCase())));
        }
        // Only fill empty slots with folders when enabled. Explicit user
        // pins above stay intact even when suggestions are switched off.
        for (const item of folders ? places : []) {
            if (entries.length >= 6)
                break;
            add(item);
        }
        return entries;
    }
    readonly property var suggestions: places.filter(item => !pinned.some(p => p.id === item.id))
    readonly property var results: {
        if (query) {
            const words = query.split(/\s+/);
            const first = [];
            const rest = [];
            for (const app of all) {
                const name = app.name.toLowerCase();
                const terms = name + " " + (app.favorite || "") + " " + app.id.toLowerCase().replace(/^app:|\.desktop$/g, "");
                if (name.startsWith(query))
                    first.push(app);
                else if (words.every(word => terms.includes(word)))
                    rest.push(app);
            }
            return first.concat(rest);
        }
        if (page === "places")
            return places;
        return all.filter(app => !app.id.startsWith("place:"));
    }
    readonly property var shown: home ? pinned : results
    // Keep keyboard selection on the same app while installs and renames
    // reorder results. Never leave a menu targeting an uninstalled item.
    onShownChanged: {
        if (menu === "app" && menuApp) {
            const replacement = all.find(item => item.id === menuApp.id);
            if (replacement)
                menuApp = replacement;
            else
                closeMenu();
        }
        if (!navigating)
            return;
        const index = shown.findIndex(item => item.id === selectedId);
        current = index >= 0 ? index : Math.min(current, Math.max(0, shown.length - 1));
        selectedId = shown[current]?.id || "";
        navigating = !!selectedId;
        Qt.callLater(launcher.revealSelection);
    }
    readonly property bool menuPinned: !!menuApp && pinned.some(item => item.id === menuApp.id)
    readonly property var commands: {
        if (menu === "power") {
            const entries = []
            if (desk.canSuspend === true) entries.push({id:"suspend",label:"Sleep",symbol:"moon"})
            if (desk.canHibernate === true) entries.push({id:"hibernate",label:"Hibernate",symbol:"hard-drive"})
            entries.push({id:"poweroff",label:"Shut down",symbol:"power"},
                         {id:"reboot",label:"Restart",symbol:"restart"},
                         {id:"restart-shell",label:"Restart shell",symbol:"refresh-cw"})
            if (desk.canReloadCompositor === true)
                entries.push({id:"reload-compositor",label:"Restart compositor",symbol:"monitor"})
            entries.push({id:"lock",label:"Lock",symbol:"lock"},
                         {id:"logout",label:"Log out",symbol:"logout"})
            return entries
        }
        if (menu === "start")
            return [
                { id: "apps", label: "All apps", symbol: "grid" },
                { id: "refresh", label: "Refresh apps", symbol: "refresh-cw" },
                { id: "personalize", label: "Personalization", symbol: "image" },
                { id: "clipboard", label: "Clipboard history", symbol: "clipboard" }
            ];
        if (menu === "user")
            return [
                { id: "account", label: "Account settings", symbol: "user" },
                { id: "copyUser", label: "Copy user name", symbol: "copy" },
                { id: "lock", label: "Lock", symbol: "lock" },
                { id: "logout", label: "Log out", symbol: "logout" }
            ];
        if (menu !== "app")
            return [];
        const actions = [
            {
                id: "open",
                label: "Open",
                symbol: "arrow-right"
            },
            {
                id: "pin",
                label: menuPinned ? "Unpin from Start" : "Pin to Start",
                symbol: menuPinned ? "minus" : "plus"
            }
        ];
        if (menuPinned && pinned[0].id !== menuApp.id)
            actions.push({
                id: "first",
                label: "Move to front",
                symbol: "arrow-up"
            });
        if (menuApp && menuApp.id !== "quick" && !menuApp.id.startsWith("place:")) {
            // Reevaluate the action when pinning changes the shell's groups.
            const groups = desk.tasks;
            actions.push({
                id: "taskPin",
                label: groups && desk.taskPinned(menuApp.id) ? "Unpin from taskbar" : "Pin to taskbar",
                symbol: "monitor"
            });
        }
        actions.push({ id: "copyName", label: "Copy name", symbol: "copy" });
        return actions;
    }

    Core.Settings {
        id: prefs
        location: Core.StandardPaths.writableLocation(Core.StandardPaths.GenericConfigLocation) + "/luma/start.ini"
    }
    Component.onCompleted: {
        const saved = prefs.value("pins", "");
        if (saved) {
            try {
                const ids = JSON.parse(saved);
                if (Array.isArray(ids))
                    customPins = ids.filter(id => typeof id === "string");
            } catch (e) {
                console.warn("Ignoring malformed Start pins");
            }
        }
        field.forceActiveFocus();
    }
    function run(app) {
        if (app)
            app.id === "quick" ? desk.toggle("quick") : desk.launch(app.id);
    }
    function showPage(which) {
        field.clear();
        page = which;
        resetCursor();
    }
    function resetCursor() {
        current = 0;
        navigating = false;
        selectedId = "";
        pins.positionViewAtBeginning();
        list.positionViewAtBeginning();
        field.forceActiveFocus();
    }
    function select(delta) {
        if (!shown.length)
            return;
        current = Math.max(0, Math.min(shown.length - 1, navigating || query ? current + delta : 0));
        navigating = true;
        selectedId = shown[current].id;
        revealSelection();
    }
    function revealSelection() {
        if (!navigating)
            return;
        if (home)
            pins.positionViewAtIndex(current, GridView.Contain);
        else
            list.positionViewAtIndex(current, ListView.Contain);
    }
    function refresh() {
        if (typeof desk.refreshApps !== "function") return;
        desk.refreshApps();
        spin.restart();
        field.forceActiveFocus();
    }
    function editPin(app, first) {
        if (!app)
            return;
        const ids = pinned.map(item => item.id);
        const prev = ids.indexOf(app.id);
        if (prev >= 0)
            ids.splice(prev, 1);
        if (first)
            ids.unshift(app.id);
        else if (prev < 0)
            ids.push(app.id);
        customPins = ids;
        prefs.setValue("pins", JSON.stringify(ids));
        prefs.sync();
        current = Math.min(current, Math.max(0, shown.length - 1));
        if (home && first)
            pins.positionViewAtBeginning();
    }
    function openMenu(app, anchor, type, point) {
        const pos = point ? anchor.mapToItem(launcher, point) : anchor ? anchor.mapToItem(launcher, anchor.width / 2, anchor.height * 0.6) : Qt.point(width / 2, height / 2);
        menuX = pos.x;
        menuY = pos.y;
        menuApp = app;
        menu = type || (app ? "app" : "power");
        menuIndex = menu === "power" ? -1 : 0;
        popover.forceActiveFocus();
    }
    function closeMenu() {
        menu = "";
        field.forceActiveFocus();
    }
    function perform(id) {
        const app = menuApp;
        closeMenu();
        if (id === "open")
            run(app);
        else if (id === "pin" || id === "first")
            editPin(app, id === "first");
        else if (id === "taskPin")
            desk.toggleTaskPin(app.id);
        else if (id === "apps")
            showPage("all");
        else if (id === "refresh")
            refresh();
        else if (id === "personalize")
            desk.openSettings("Personalization");
        else if (id === "account")
            desk.openSettings("Accounts");
        else if (id === "clipboard")
            desk.toggle("clipboard");
        else if (id === "copyName")
            appActions.copyText(app.name);
        else if (id === "copyUser")
            appActions.copyText(user);
        else if (id === "lock")
            desk.lockSession();
        else
            desk.openPower(id);
    }
    Shortcut {
        sequence: "F5"
        enabled: launcher.opened && !launcher.menu && !editMenu.menuOpen
        autoRepeat: false
        onActivated: launcher.refresh()
    }
    Shortcut {
        sequence: "Escape"
        enabled: launcher.opened && !editMenu.menuOpen
        autoRepeat: false
        onActivated: {
            if (launcher.menu)
                launcher.closeMenu();
            else if (field.text)
                field.clear();
            else if (launcher.page !== launcher.initialPage)
                launcher.showPage(launcher.initialPage);
            else
                desk.toggle("launcher");
        }
    }

    component Caption: Text {
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        textFormat: Text.PlainText
        color: Theme.text
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
    component ButtonBase: AbstractButton {
        id: btn
        property bool selected: false
        hoverEnabled: true
        padding: 0
        Accessible.name: text
        background: Rectangle {
            radius: 7
            color: btn.down ? Theme.line : btn.hovered ? Theme.hover : btn.selected ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, .28) : "transparent"
            border.color: btn.visualFocus || btn.selected ? Theme.tint : "transparent"
            Behavior on color {
                ColorAnimation {
                    duration: Theme.ms(85)
                }
            }
        }
        Keys.onReturnPressed: event => {
            if (!event.isAutoRepeat)
                clicked();
        }
    }
    component AppIcon: Item {
        id: glyph
        required property var app
        height: width
        Image {
            id: image
            anchors.fill: parent
            source: glyph.app.symbol ? "" : Theme.themedIcon(glyph.app.icon || "")
            sourceSize: Qt.size(76, 76)
            fillMode: Image.PreserveAspectFit
            asynchronous: true
        }
        Rectangle {
            id: logo
            visible: image.status !== Image.Ready || !!glyph.app.symbol
            anchors.fill: parent
            radius: width * 0.24
            gradient: Gradient {
                GradientStop {
                    position: 0
                    color: Qt.lighter(logo.tint, 1.22)
                }
                GradientStop {
                    position: 1
                    color: Qt.darker(logo.tint, 1.22)
                }
            }
            readonly property color tint: Theme.selection
            border.color: "#28ffffff"
            Icon {
                anchors.centerIn: parent
                visible: !!glyph.app.symbol
                name: glyph.app.symbol || ""
                size: Math.round(glyph.width * 0.62)
            }
            Caption {
                anchors.centerIn: parent
                visible: !glyph.app.symbol
                font.pixelSize: Math.round(glyph.width * 0.54)
                font.weight: Font.DemiBold
                text: glyph.app.name.slice(0, 1).toUpperCase()
            }
        }
    }
    component Action: ButtonBase {
        id: action
        property bool back: false
        height: 28
        width: words.implicitWidth + 40
        background: Rectangle {
            color: action.down ? Theme.line : action.hovered ? Theme.hover : (Theme.panelLight ? "#9affffff" : "#10ffffff")
            radius: 6
            border.color: action.visualFocus ? Theme.tint : Theme.line
        }
        contentItem: Item {
            Caption {
                id: words
                text: action.text
                font.pixelSize: Theme.px(13)
                height: parent.height
                x: action.back ? 27 : 12
            }
            Icon {
                name: action.back ? "chevron-left" : "chevron-right"
                x: action.back ? 9 : parent.width - width - 9
                anchors.verticalCenter: parent.verticalCenter
                size: 13
            }
        }
    }

    // Prevent clicks on the launcher's empty spaces reaching the outer dismissal layer.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: mouse => {
            if (mouse.button === Qt.RightButton)
                launcher.openMenu(null, launcher, "start", Qt.point(mouse.x, mouse.y));
        }
    }
    TextField {
        id: field
        EditMenu {
            id: editMenu
            field: parent
        }
        objectName: "launcher-filter"
        x: Math.min(28, launcher.inset)
        y: launcher.compact ? 14 : 28
        width: parent.width - 2 * x
        height: 39
        focus: true
        selectByMouse: true
        leftPadding: 46
        rightPadding: 40
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        color: Theme.text
        selectionColor: Theme.selection
        selectedTextColor: Theme.text
        placeholderText: desk.runMode ? "Run a program with arguments, then press Enter" : "Search apps and folders"
        placeholderTextColor: Theme.muted
        background: Rectangle {
            color: Theme.base
            radius: height / 2
            border.color: field.activeFocus ? Theme.tint : Theme.rim
        }
        Icon {
            name: "search"
            size: 19
            color: field.activeFocus ? Theme.tint : Theme.text
            x: 16
            anchors.verticalCenter: parent.verticalCenter
        }
        ButtonBase {
            id: clearButton
            objectName: "launcher-clear"
            text: "Clear search"
            visible: field.text.length > 0
            width: 28
            height: 28
            anchors.right: parent.right
            anchors.rightMargin: 7
            anchors.verticalCenter: parent.verticalCenter
            contentItem: Item {
                Icon {
                    name: "x"
                    size: 16
                    anchors.centerIn: parent
                }
            }
            onClicked: field.clear()
        }
        onTextChanged: launcher.resetCursor()
        onAccepted: desk.runMode ? desk.runProgram(text) : launcher.run(launcher.shown[launcher.current])
        Keys.priority: Keys.BeforeItem
        // The search box keeps focus while arrows navigate app results.
        // Route keyboard context requests to the highlighted app in that case.
        Keys.onShortcutOverride: event => {
            if ((launcher.navigating || (launcher.query && !field.selectedText)) &&
                (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))))
                event.accepted = true;
        }
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && event.modifiers & Qt.ShiftModifier)) {
                if (launcher.shown[launcher.current])
                    launcher.openMenu(launcher.shown[launcher.current], launcher.home ? pins.currentItem : list.currentItem);
            } else if (event.key === Qt.Key_P && event.modifiers & Qt.ControlModifier) {
                if (!event.isAutoRepeat)
                    launcher.editPin(launcher.shown[launcher.current], false);
            } else if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.ShiftModifier | Qt.MetaModifier)) {
                return;
            } else if (event.key === Qt.Key_Down)
                launcher.select(launcher.home ? launcher.columns : 1);
            else if (event.key === Qt.Key_Up)
                launcher.select(launcher.home ? -launcher.columns : -1);
            else if (event.key === Qt.Key_Right && launcher.home)
                launcher.select(1);
            else if (event.key === Qt.Key_Left && launcher.home)
                launcher.select(-1);
            else
                return;
            event.accepted = true;
        }
    }
    Item {
        id: heading
        x: launcher.inset + 4
        y: field.y + field.height + (launcher.compact ? 12 : 23)
        width: parent.width - 2 * x
        height: 28
        Caption {
            height: parent.height
            width: Math.max(0, refreshButton.x - 6)
            font.weight: Font.DemiBold
            font.pixelSize: Theme.px(15)
            text: launcher.query ? "Search results" : launcher.home ? "Pinned" : launcher.page === "places" ? "Folders" : "All apps"
        }
        ButtonBase {
            id: refreshButton
            objectName: "launcher-refresh"
            enabled: typeof desk.refreshApps === "function"
            anchors.right: allButton.left
            anchors.rightMargin: 8
            width: 32
            height: parent.height
            text: "Refresh apps"
            ToolTip.visible: hovered && !launcher.menu
            ToolTip.delay: 450
            ToolTip.text: "Refresh apps (F5)"
            contentItem: Item {
                Icon {
                    anchors.centerIn: parent
                    name: "refresh-cw"
                    size: 16
                    color: refreshButton.hovered ? Theme.tint : Theme.text
                    NumberAnimation on rotation {
                        id: spin
                        running: false
                        from: 0; to: 360
                        duration: Theme.ms(360)
                        easing.type: Easing.OutCubic
                    }
                }
            }
            onClicked: launcher.refresh()
        }
        Action {
            id: allButton
            objectName: "launcher-all"
            anchors.right: parent.right
            text: launcher.home ? "All apps" : launcher.initialPage === "all" ? "Pinned" : "Back"
            back: !launcher.home
            onClicked: launcher.showPage(launcher.home ? "all" : "start")
        }
    }
    GridView {
        id: pins
        SmoothWheel { view: pins }
        objectName: "launcher-grid"
        visible: launcher.home
        anchors.horizontalCenter: parent.horizontalCenter
        y: heading.y + heading.height + 8
        width: cellWidth * launcher.columns
        height: Math.max(0, (launcher.showPlaces ? recommended.y : footer.y) - y - 10)
        cellWidth: Math.floor((launcher.width - launcher.inset * 1.4) / launcher.columns)
        cellHeight: Math.max(73, Math.min(106, Math.floor(height / Math.min(3, Math.max(1, Math.ceil(count / launcher.columns))))))
        clip: true
        model: visible ? launcher.pinned : []
        keyNavigationEnabled: false
        currentIndex: launcher.current
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {
            policy: ScrollBar.AsNeeded
        }
        delegate: ButtonBase {
            id: tile
            required property int index
            required property var modelData
            width: pins.cellWidth - 2
            height: pins.cellHeight - 3
            objectName: "app-" + modelData.id
            text: modelData.name
            focusPolicy: Qt.NoFocus
            selected: launcher.navigating && launcher.current === index
            ToolTip.visible: hovered && appName.truncated
            ToolTip.text: text
            ToolTip.delay: 600
            contentItem: Item {
                AppIcon {
                    id: icon
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: Math.round((tile.height - (tile.height < 80 ? 60 : 68)) / 2)
                    width: tile.height < 80 ? 32 : 38
                    app: tile.modelData
                }
                Caption {
                    id: appName
                    x: 3
                    y: icon.y + icon.height + 7
                    width: parent.width - 6
                    maximumLineCount: 2
                    text: tile.text.replace(/^Luma /, "")
                    wrapMode: Text.Wrap
                    font.pixelSize: Theme.px(12)
                    horizontalAlignment: Text.AlignHCenter
                }
            }
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: launcher.openMenu(tile.modelData, tile)
            }
            onClicked: launcher.run(modelData)
        }
        Caption {
            visible: !pins.count
            anchors.centerIn: parent
            width: parent.width - 20
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: "Right-click an app in All apps to pin it here."
            color: Theme.muted
        }
    }

    Item {
        id: recommended
        x: launcher.inset
        width: parent.width - x * 2
        height: 32 + shortcuts.cellHeight * Math.min(launcher.compact ? 2 : 3, Math.max(1, Math.ceil(shortcuts.count / shortcuts.columns)))
        y: footer.y - height - (launcher.compact ? 9 : 20)
        visible: launcher.showPlaces
        Caption {
            x: 4
            height: 28
            font.weight: Font.DemiBold
            font.pixelSize: Theme.px(15)
            text: "Recommended"
        }
        Action {
            objectName: "launcher-more"
            anchors.right: parent.right
            anchors.rightMargin: 4
            text: "More"
            visible: launcher.places.length > 0
            onClicked: launcher.showPage("places")
        }
        GridView {
            id: shortcuts
            SmoothWheel { view: shortcuts }
            objectName: "launcher-places"
            readonly property int columns: width < 330 ? 1 : 2
            y: 34
            width: parent.width
            height: parent.height - y
            cellWidth: Math.floor(width / columns)
            cellHeight: launcher.compact ? 44 : 52
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            keyNavigationEnabled: false
            model: launcher.suggestions.length ? launcher.suggestions : launcher.places
            delegate: ButtonBase {
                id: choice
                required property var modelData
                width: shortcuts.cellWidth - 3
                height: shortcuts.cellHeight - 2
                text: modelData.name
                objectName: "launcher-" + modelData.id
                contentItem: Item {
                    AppIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        x: 7
                        width: 31
                        app: choice.modelData
                    }
                    Column {
                        x: 51
                        width: parent.width - x - 5
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        Caption {
                            text: choice.text
                            width: parent.width
                        }
                        Caption {
                            text: "File folder"
                            font.pixelSize: Theme.px(12)
                            color: Theme.muted
                            visible: !launcher.compact
                        }
                    }
                }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: launcher.openMenu(choice.modelData, choice)
                }
                onClicked: launcher.run(modelData)
            }
        }
    }
    ListView {
        id: list
        SmoothWheel { view: list }
        objectName: "launcher-list"
        visible: !launcher.home
        x: launcher.inset - 5
        width: parent.width - 2 * x
        y: pins.y
        height: Math.max(0, footer.y - y - 12)
        clip: true
        keyNavigationEnabled: false
        currentIndex: launcher.current
        boundsBehavior: Flickable.StopAtBounds
        model: visible ? launcher.results : []
        ScrollBar.vertical: ScrollBar {
            policy: ScrollBar.AsNeeded
        }
        delegate: Item {
            id: row
            required property int index
            required property var modelData
            readonly property string letter: modelData.name.slice(0, 1).toUpperCase()
            readonly property bool initial: !launcher.query && launcher.page === "all" && (index === 0 || launcher.results[index - 1]?.name.slice(0, 1).toUpperCase() !== letter)
            width: list.width - 10
            height: initial ? 78 : 48
            Caption {
                visible: row.initial
                x: 14
                height: 30
                font.weight: Font.DemiBold
                color: Theme.tint
                text: row.letter
            }
            ButtonBase {
                id: entry
                objectName: "app-" + row.modelData.id
                width: parent.width
                height: 46
                anchors.bottom: parent.bottom
                text: row.modelData.name
                selected: (launcher.navigating || !!launcher.query) && launcher.current === row.index
                focusPolicy: Qt.NoFocus
                contentItem: Item {
                    AppIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        x: 11
                        width: 28
                        app: row.modelData
                    }
                    Caption {
                        anchors.verticalCenter: parent.verticalCenter
                        x: 53
                        width: parent.width - x - 42
                        text: entry.text
                    }
                    ButtonBase {
                        id: options
                        text: "More options"
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.rightMargin: 8
                        width: 34
                        height: 32
                        visible: entry.hovered || hovered
                        focusPolicy: Qt.NoFocus
                        contentItem: Item {
                            Icon {
                                name: "ellipsis"
                                anchors.centerIn: parent
                            }
                        }
                        onClicked: launcher.openMenu(row.modelData, options)
                    }
                }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: launcher.openMenu(row.modelData, entry)
                }
                onClicked: launcher.run(row.modelData)
            }
        }
        Caption {
            anchors.centerIn: parent
            visible: !list.count
            text: "No matches found"
            color: Theme.muted
        }
    }
    // Keep one continuous material under the footer, including rounded edges.
    Item {
        id: footer
        objectName: "launcher-footer"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 1
        height: launcher.compact ? 52 : 68
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
        Row {
            id: account
            spacing: 11
            x: launcher.inset + 6
            anchors.verticalCenter: parent.verticalCenter
            Rectangle {
                width: launcher.compact ? 30 : 36
                height: width
                radius: width / 2
                gradient: Gradient {
                    GradientStop {
                        position: 0
                        color: Theme.tint
                    }
                    GradientStop {
                        position: 1
                        color: Theme.selection
                    }
                }
                Icon {
                    name: "user"
                    visible: !launcher.letterAvatar
                    size: 20
                    anchors.centerIn: parent
                }
                Caption {
                    text: launcher.letterAvatar ? Array.from(launcher.user)[0].toUpperCase() : ""
                    font.pixelSize: Theme.px(16)
                    font.weight: Font.DemiBold
                    anchors.centerIn: parent
                }
            }
            Caption {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(0, footer.width - launcher.inset * 2 - 110)
                text: launcher.user
                font.pixelSize: Theme.px(13)
                font.weight: Font.Medium
            }
        }
        MouseArea {
            objectName: "launcher-account"
            anchors.fill: account
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onClicked: mouse => launcher.openMenu(null, account, "user", Qt.point(mouse.x, mouse.y))
        }
        ButtonBase {
            id: power
            text: "Power"
            objectName: "launcher-power"
            ToolTip.visible: hovered && !launcher.menu
            ToolTip.delay: 550
            ToolTip.text: "Power"
            x: parent.width - width - launcher.inset
            anchors.verticalCenter: parent.verticalCenter
            width: 41
            height: 40
            selected: launcher.menu === "power"
            contentItem: Item {
                Icon {
                    name: "power"
                    size: 20
                    anchors.centerIn: parent
                }
            }
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: launcher.openMenu(null, null)
            }
            onClicked: launcher.openMenu(null, null)
        }
    }

    MouseArea {
        anchors.fill: parent
        visible: !!launcher.menu
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: launcher.closeMenu()
    }
    Rectangle {
        id: popover
        objectName: "launcher-popover"
        visible: !!launcher.menu
        readonly property bool powerMenu: launcher.menu === "power"
        width: Math.min(launcher.width - 20, powerMenu ? 218 : 205)
        height: popupColumn.height + 12
        x: powerMenu ? footer.x + power.x + power.width - width : Math.max(10, Math.min(launcher.width - width - 10, launcher.menuX))
        y: powerMenu ? Math.max(8, footer.y - height - 7) : Math.max(10, Math.min(launcher.height - height - 10, launcher.menuY))
        radius: 12
        color: Qt.lighter(Theme.panel, 1.13)
        border.color: Theme.rim
        Keys.onPressed: event => {
            const n = launcher.commands.length;
            if (event.key === Qt.Key_Down || event.key === Qt.Key_Tab)
                launcher.menuIndex = (launcher.menuIndex + 1) % n;
            else if (event.key === Qt.Key_Up || event.key === Qt.Key_Backtab)
                launcher.menuIndex = launcher.menuIndex < 0 ? n - 1 : (launcher.menuIndex + n - 1) % n;
            else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                if (!event.isAutoRepeat && launcher.menuIndex >= 0 && launcher.menuIndex < n)
                    launcher.perform(launcher.commands[launcher.menuIndex].id);
            } else
                return;
            event.accepted = true;
        }
        Column {
            id: popupColumn
            x: 6
            y: 6
            width: parent.width - 12
            spacing: popover.powerMenu ? 2 : 0
            Repeater {
                model: launcher.commands
                ButtonBase {
                    id: command
                    required property var modelData
                    required property int index
                    objectName: "launcher-" + modelData.id
                    text: modelData.label
                    width: popupColumn.width
                    height: popover.powerMenu ? 40 : 39
                    focusPolicy: Qt.NoFocus
                    selected: launcher.menuIndex === index
                    background: Rectangle {
                        radius: 7
                        color: command.down ? Qt.alpha(Theme.text,.16) : command.hovered || command.selected ? Qt.alpha(Theme.text,.08) : "transparent"
                        Rectangle {
                            visible: command.selected
                            anchors.left: parent.left; anchors.leftMargin: 3
                            anchors.verticalCenter: parent.verticalCenter
                            width: 3; height: 18; radius: 1.5; color: Theme.tint
                        }
                    }
                    contentItem: Item {
                        Icon {
                            name: command.modelData.symbol
                            x: 12
                            anchors.verticalCenter: parent.verticalCenter
                            size: 17
                        }
                        Caption {
                            text: command.text
                            x: 41
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                    onClicked: launcher.perform(modelData.id)
                }
            }
        }
    }
}
