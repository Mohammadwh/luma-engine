pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

DesktopWindow {
    id: settings
    // Do not tear down the package manager during an authorized transaction.
    onClosing: event => {
        if (typeof lumaApps !== "undefined" && lumaApps?.removal?.state === "removing")
            event.accepted = false;
    }
    LoginSync {}
    title: "Settings"
    iconName: "settings"
    iconArtwork: Theme.placeIcon("gear")
    width: Math.min(1130, Math.max(340, Screen.width - 52))
    height: Math.min(818, Math.max(330, Screen.height - 110))
    minimumWidth: 340
    minimumHeight: 330

    component LabelText: Text {
        color: Theme.text
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        textFormat: Text.PlainText
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }

    Item {
        id: content
        anchors.fill: parent
        objectName: "settings-content"
        readonly property string initial: typeof initialSettingsPage === "string" ? initialSettingsPage : ""
        readonly property bool narrow: width < Theme.px(716)
        readonly property int inset: narrow ? 12 : width > 1150 ? 32 : 20
        readonly property int rail: narrow ? 58 : Math.min(290,Math.max(218,Math.round(width * .223)))
        readonly property var prefs: typeof lumaSession !== "undefined" ? lumaSession : null
        readonly property string accountName: prefs?.anonymous ? "Account" : prefs?.displayName || info.user || "Local account"
        // Keep section art separate from menu glyphs and route search results by name.
        readonly property var sectionArt: ({
            Home: "home", System: "monitor", Updates: "refresh-cw", Bluetooth: "bluetooth",
            Network: "wifi", Personalization: "personalization", Apps: "apps", Accounts: "user",
            Displays: "displays", Sound: "volume-2", Notifications: "bell", Privacy: "lock",
            Languages: "languages", Terminal: "console"
        })
        readonly property var sections: [
            ["Home","home","overview خانه"],
            ["System","monitor","battery power storage device memory kernel system information about diagnostics crashes game mode performance بازی سیستم عیب‌یابی"],
            ["Updates","refresh-cw","system arch packages pacman luma update rollback automatic pause schedule آپدیت اپدیت به روزرسانی بروزرسانی به روز رسانی خودکار زمان بندی توقف موقت پکیج بسته لوما"],
            ["Bluetooth","bluetooth","devices pairing بلوتوث"],
            ["Network","globe","wi-fi wifi ethernet internet connections شبکه اینترنت وای فای"],
            ["Personalization","image","appearance themes شخصی سازی ظاهر"],
            ["Apps","grid","installed apps applications برنامه"],
            ["Accounts","user","profile sign-in password create user حساب رمز کاربر"],
            ["Displays","monitor","monitors resolution scale refresh brightness نمایشگر صفحه"],
            ["Sound","volume-2","audio volume microphone speaker output input صدا"],
            ["Notifications","bell","banners focus do not disturb اعلان"],
            ["Privacy","lock","clipboard history microphone camera privacy حریم خصوصی دوربین میکروفون"],
            ["Languages","globe","keyboard layout input Persian English زبان کیبورد فارسی"],
            ["Terminal","terminal","fastfetch logo ascii art arch distro kitty image لوگو ترمینال متنی"]
        ]
        readonly property var groups: Theme.store?.categories || []
        readonly property var aliases: ({
            background:"wallpaper collection slideshow لایو والپیپر پس زمینه تصویر زمینه",
            icons:"icon pack fluent original custom svg png آیکون نماد بسته آیکون",
            quickshell:"quick shell qs کوییک شل", taskbar:"bar dock تسکبار نوار وظیفه",
            widgets:"desktop widgets ویجت ابزارک", login:"sddm login ورود", store:"store فروشگاه",
            color:"liquid glass رنگ تم", keys:"shortcuts کلید میانبر"
        })
        readonly property string query: find.text.toLowerCase().trim().replace(/\u200c/g," ")
        readonly property var results: {
            if (!query) return sections;
            const rows = sections.slice();
            rows.push(["Default apps","grid","file types browser pdf mail links پیش فرض","Apps","defaults"]);
            for (const group of groups)
                rows.push([group.label,group.icon || "image",
                           [group.description,aliases[group.key],...Array.from(group.rows).map(f=>f.label)].join(" "),
                           "Personalization",group.key]);
            const terms = query.split(/\s+/);
            const matches = rows.filter(row => {
                const termsForRow = [row[0],row[2]].join(" ").toLowerCase();
                return terms.every(term => termsForRow.includes(term));
            });
            return matches.sort((a,b) => Number(b[0].toLowerCase().startsWith(query)) - Number(a[0].toLowerCase().startsWith(query)));
        }
        readonly property var startingGroup: groups.find(g => g.label === initial || g.key === initial.toLowerCase())
        property string requestedGroup: initial === "Taskbar" ? "taskbar" : startingGroup?.key || ""
        property string sectionName: initial === "Default apps" ? "Apps"
            : sections.some(row => row[0] === initial) ? initial : requestedGroup ? "Personalization" : "Home"
        readonly property int section: sections.findIndex(row => row[0] === sectionName)
        property var history: []
        property bool searching: false
        readonly property bool expanded: !narrow || searching
        readonly property bool nested: !!personal.item?.active
        readonly property bool devices: ["Network", "Bluetooth", "Sound"].includes(sectionName)
        readonly property bool refreshable: devices || ["Home","System","Notifications"].includes(sectionName)
        readonly property var info: controls.systemInfo
        readonly property var rows: sectionName === "System"
            ? [["Distribution", info.system], ["Kernel", info.kernel], ["Qt", info.qt], ["Luma", info.version || "–"]]
            : sectionName === "Accounts" ? [["Local user", info.user || "–"], ["Home", info.home || "–"]] : []
        AppMenu { id: menu }

        // Every entry point (Home, search, sidebar, Alt+Left) uses the same
        // routes. Personalization handles its own detail stack and Back button.
        function route(name, child = "", remember = true) {
            if (!sections.some(row => row[0] === name)) return;
            const currentChild = personal.item?.active || (appsLoader.item?.defaults ? "defaults" : "");
            if (remember && (name !== sectionName || child !== currentChild))
                history = history.slice(-23).concat([{name:sectionName, child:currentChild}]);
            endSearch();
            sectionName = name;
            requestedGroup = "";
            if (personal.item) {
                if (child) personal.item.openGroup(child);
                else personal.item.home();
            }
            if (appsLoader.item) appsLoader.item.defaults = child === "defaults";
            glide.stop();
            detail.cancelFlick();
            detail.contentY = 0;
            if (refreshable && typeof controls.refresh === "function") controls.refresh();
        }
        function goBack() {
            if (nested) { personal.item.back(); return; }
            if (!history.length) { route("Home","",false); return; }
            const last = history[history.length - 1];
            history = history.slice(0,-1);
            route(last.name, last.child, false);
        }
        function choose(row) {
            if (row) route(row[3] || row[0], row[4] || "");
        }
        function beginSearch() {
            searching = true;
            find.forceActiveFocus();
            find.selectAll();
        }
        function endSearch() {
            find.clear();
            searching = false;
            detail.forceActiveFocus();
        }
        Shortcut { sequence: "Ctrl+F"; enabled: content.sectionName === "Home"; onActivated: content.beginSearch() }
        Shortcut { sequence: "Ctrl+K"; onActivated: content.beginSearch() }
        Shortcut { sequence: "Alt+Left"; enabled: !content.nested && (content.section > 0 || content.history.length > 0); onActivated: content.goBack() }
        function pageCommands() {
            const commands = [];
            if (rows.length)
                commands.push(["copy", "Copy page details", () => appActions.copyText(rows.map(row => row[0] + " — " + row[1]).join("\n"))]);
            if (refreshable)
                commands.push(["refresh-cw", "Refresh", () => controls.refresh()]);
            if (sectionName !== "Personalization")
                commands.push(["image", "Personalization", () => route("Personalization")]);
            if (sectionName !== "System")
                commands.push(["settings", "System information", () => route("System")]);
            return commands;
        }
        function rowMenu(item, x, y, data) {
            const actions = pageCommands();
            actions.unshift(["clipboard", "Copy value", () => appActions.copyText(String(data[1]))]);
            menu.showAt(item, x, y, actions);
        }
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.RightButton
            onClicked: mouse => menu.showAt(content, mouse.x, mouse.y, content.pageCommands())
        }
        Timer {
            interval: 15000
            repeat: true
            running: settings.visible && content.refreshable
            onTriggered: if (typeof controls.refresh === "function") controls.refresh()
        }

        MouseArea {
            anchors.fill: parent
            visible: content.narrow && content.expanded
            z: 2
            onClicked: content.endSearch()
            Rectangle { anchors.fill: parent; color: "#70000000" }
        }
        Rectangle {
            id: sidebar
            z: 3
            width: content.narrow && content.expanded ? Math.min(290,content.width - 35) : content.rail
            height: parent.height
            color: content.narrow && content.expanded ? Theme.panel : Qt.alpha(Theme.panel,Theme.liquid ? .28 : .56)
            Rectangle { width: 1; height: parent.height; anchors.right: parent.right; color: Theme.line }
            AbstractButton {
                id: account
                objectName: "settings-profile"
                x: 8; y: 9
                width: parent.width - 16
                height: content.expanded ? 68 : 40
                hoverEnabled: true
                Accessible.name: "Accounts"
                onClicked: content.route("Accounts")
                background: Rectangle {
                    radius: 8
                    color: account.hovered ? Theme.hover : "transparent"
                    border.color: account.visualFocus ? Theme.tint : "transparent"
                }
                contentItem: RowLayout {
                    spacing: 12
                    Rectangle {
                        Layout.leftMargin: content.expanded ? 9 : 4
                        implicitWidth: content.expanded ? 48 : 34
                        implicitHeight: implicitWidth
                        radius: width/2
                        gradient: Gradient {
                            GradientStop { position: 0; color: Theme.tint }
                            GradientStop { position: 1; color: Theme.light ? Qt.darker(Theme.tint,1.3) : Theme.selection }
                        }
                        border.color: Theme.line
                        Icon {
                            name: "user"
                            size: content.expanded ? 27 : 21
                            color: "white"
                            visible: !avatarInitial.visible
                            anchors.centerIn: parent
                        }
                        QuickLabel {
                            id: avatarInitial
                            color: "white"
                            visible: !!content.prefs?.monogram && !content.prefs?.anonymous
                            text: content.accountName.slice(0,1).toUpperCase()
                            font.pixelSize: Theme.px(18)
                            font.weight: Font.DemiBold
                            anchors.centerIn: parent
                        }
                    }
                    Column {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        visible: content.expanded
                        spacing: 3
                        QuickLabel { width: parent.width-5; text: content.accountName; font.weight: Font.DemiBold }
                        QuickLabel {
                            width: parent.width-5
                            text: content.accountName === "Local account" ? "Account settings" : "Local account"
                            color: Theme.muted; font.pixelSize: Theme.px(12)
                        }
                    }
                }
            }

            Item {
                id: queryBox
                x: 11; y: account.y + account.height + 8
                width: parent.width - 22
                height: Math.max(34, Theme.px(32))
                QuickButton {
                    visible: !content.expanded
                    objectName: "settings-search-open"
                    text: "Find a setting"
                    glyph: "search"
                    anchors.fill: parent
                    onClicked: content.beginSearch()
                }
                TextField {
                    id: find
                    objectName: "settings-search"
                    visible: content.expanded
                    anchors.fill: parent
                    placeholderText: "Find a setting"
                    Accessible.name: placeholderText
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.px(14)
                    placeholderTextColor: Theme.muted
                    color: Theme.text
                    selectionColor: Theme.selection
                    selectedTextColor: Theme.text
                    selectByMouse: true
                    leftPadding: 11
                    rightPadding: 32
                    maximumLength: 100
                    onAccepted: content.choose(content.results[categories.currentIndex])
                    onActiveFocusChanged: if (activeFocus) content.searching = true
                    Keys.onEscapePressed: content.endSearch()
                    Keys.onDownPressed: categories.incrementCurrentIndex()
                    Keys.onUpPressed: categories.decrementCurrentIndex()
                    background: Rectangle {
                        color: find.activeFocus ? Theme.base : Theme.light ? "#acffffff" : "#11ffffff"
                        radius: 6
                        border.color: Theme.line
                        Rectangle {
                            width: parent.width - 4
                            height: find.activeFocus ? 2 : 1
                            x: 2
                            radius: 1
                            anchors.bottom: parent.bottom
                            color: find.activeFocus ? Theme.tint : Theme.muted
                        }
                    }
                    EditMenu { field: find }
                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.right: parent.right; anchors.rightMargin: 10
                        visible: !find.text && !content.narrow
                        name: "search"; size: 15; color: Theme.muted
                    }
                    QuickButton {
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.right: parent.right; anchors.rightMargin: 3
                        visible: !!find.text || content.narrow
                        text: "Clear search"
                        width: 28; height: 28
                        iconSize: 14; glyph: "x"
                        onClicked: content.endSearch()
                    }
                }
            }
            QuickLabel {
                visible: !content.results.length
                anchors.top: queryBox.bottom
                anchors.topMargin: 19
                x: 15; width: parent.width-30; color: Theme.muted
                text: "No settings found"
            }
            ListView {
                id: categories
                SmoothWheel { view: categories; step: 86 }
                x: 8; y: queryBox.y + queryBox.height + 16
                width: parent.width - 16
                height: Math.max(0,parent.height-y-10)
                spacing: 3
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: content.results
                cacheBuffer: 850
                onModelChanged: currentIndex = content.query ? (content.results.length ? 0 : -1) : content.section
                Connections {
                    target: content
                    function onSectionChanged() { categories.currentIndex = content.section }
                }
                ScrollBar.vertical: ScrollBar {}
                delegate: AbstractButton {
                    id: nav
                    required property int index
                    required property var modelData
                    readonly property bool active: content.query ? categories.currentIndex === index : index === content.section
                    objectName: "settings-" + modelData[0].toLowerCase()
                    width: ListView.view.width
                    height: Math.max(43, Theme.px(38))
                    hoverEnabled: true
                    Accessible.name: modelData[0]
                    Accessible.selected: active
                    ToolTip.visible: hovered && (!content.expanded || navName.truncated)
                    ToolTip.text: modelData[0]
                    onClicked: content.choose(modelData)
                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.RightButton
                        onClicked: mouse => {
                            const page = nav.modelData;
                            const name = page[0];
                            menu.showAt(nav, mouse.x, mouse.y, [
                                [page[1], "Open " + name, () => content.choose(page)],
                                ["copy", "Copy section name", () => appActions.copyText(name)]
                            ]);
                        }
                    }
                    background: Rectangle {
                        radius: 7
                        color: nav.active ? Qt.alpha(Theme.tint,.13) : nav.hovered ? Theme.hover : "transparent"
                        border.color: nav.visualFocus ? Theme.text : "transparent"
                        Rectangle {
                            visible: nav.active
                            width: 4; height: parent.height * .5; radius: 2
                            anchors.verticalCenter: parent.verticalCenter
                            color: Theme.tint
                        }
                    }
                    contentItem: Item {
                        Icon {
                            x: 12
                            anchors.verticalCenter: parent.verticalCenter
                            name: nav.modelData[1]
                            artwork: nav.modelData[3] ? "" : Theme.placeIcon(content.sectionArt[nav.modelData[0]])
                            size: 20
                            color: nav.active ? Theme.tint : Theme.text
                        }
                        LabelText {
                            id: navName
                            x: 44; width: Math.max(0,parent.width - x - 5)
                            anchors.verticalCenter: parent.verticalCenter
                            visible: content.expanded
                            text: nav.modelData[0]
                        }
                    }
                }
            }
        }
        Flickable {
            id: detail
            SmoothWheel {
                id: glide
                view: detail
                step: 126
                // The store owns a virtual grid and a separate detail scroll
                // view. An outer wheel handler would swallow their events.
                automatic: !["store","widgets"].includes(personal.item?.active)
            }
            anchors.left: parent.left
            anchors.leftMargin: content.rail
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentWidth: width
            contentHeight: details.height + 25
            ScrollBar.vertical: ScrollBar {
                policy: detail.contentHeight > detail.height ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded
                contentItem: Rectangle {
                    implicitWidth: 4
                    implicitHeight: 28
                    radius: 2
                    color: Theme.light ? "#50304c70" : "#50e3ddff"
                }
            }
            Column {
                id: details
                x: Math.round((detail.width - width)/2)
                y: 21
                width: Math.min(["Personalization","Displays"].includes(content.sectionName) ? 1e5 : 1120,detail.width - 2 * content.inset)
                spacing: 10
                RowLayout {
                    width: parent.width
                    spacing: 9
                    QuickButton {
                        objectName: "settings-back"
                        visible: !content.nested && (content.section > 0 || content.history.length > 0)
                        text: "Back"
                        glyph: "arrow-left"
                        onClicked: content.goBack()
                    }
                    LabelText {
                        objectName: "settings-heading"
                        text: content.sectionName
                        font.pixelSize: Theme.px(28)
                        font.weight: Font.DemiBold
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Layout.preferredHeight: Math.max(34,implicitHeight)
                    }
                }
                Loader {
                    width: parent.width
                    active: content.sectionName === "Terminal"
                    visible: active
                    sourceComponent: TerminalLogo {}
                }
                Loader {
                    width: parent.width
                    active: content.sectionName === "Updates" && typeof lumaUpdate !== "undefined"
                    visible: active
                    sourceComponent: UpdateCenter {}
                }
                Column {
                    visible: content.sectionName === "System"
                    width: parent.width
                    spacing: 5
                    Repeater {
                        model: [["Displays","monitor","Resolution and scaling"],["Sound","volume-2","Input and output devices"],["Notifications","bell","Banners and do not disturb"],["Privacy","lock","Clipboard and history"]]
                        delegate: AbstractButton {
                            id: systemLink
                            required property var modelData
                            width: parent.width; height: 66; hoverEnabled: true
                            Accessible.name: modelData[0]
                            onClicked: content.route(modelData[0])
                            background: Rectangle { radius: 8; color: systemLink.hovered ? Theme.hover : "#0dffffff"; border.color: systemLink.visualFocus ? Theme.tint : Theme.line }
                            contentItem: RowLayout {
                                spacing: 14
                                Icon { Layout.leftMargin: 16; name: systemLink.modelData[1]; color: Theme.tint; size: 21 }
                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 3
                                    LabelText { text: systemLink.modelData[0]; font.weight: Font.DemiBold; Layout.fillWidth: true }
                                    LabelText { text: systemLink.modelData[2]; font.pixelSize: Theme.px(12); color: Theme.muted; Layout.fillWidth: true }
                                }
                                Icon { name: "chevron-right"; size: 15; color: Theme.muted; Layout.rightMargin: 16 }
                            }
                        }
                    }
                    Rectangle {
                        width: parent.width
                        implicitHeight: gameBody.implicitHeight + 32
                        radius: Theme.radius
                        border.color: Theme.line
                        color: Theme.panel
                        Column {
                            id: gameBody
                            x: 16; y: 16; width: parent.width - 32; spacing: 10
                            readonly property int policy: Theme.options.gameMode ?? 0
                            RowLayout {
                                width: parent.width; spacing: 10
                                Icon { name: "gamepad"; color: Theme.tint; size: 22 }
                                LabelText { text: "Game Mode"; font.weight: Font.DemiBold; font.pixelSize: Theme.px(17); Layout.fillWidth: true }
                            }
                            Flow {
                                width: parent.width; spacing: 6
                                Repeater {
                                    model: ["Off", "On fullscreen", "Always on"]
                                    delegate: AbstractButton {
                                        id: setting
                                        required property int index
                                        required property string modelData
                                        readonly property bool selected: gameBody.policy === index
                                        objectName: "game-mode-" + index
                                        Accessible.name: "Game Mode " + modelData
                                        Accessible.role: Accessible.RadioButton
                                        Accessible.checked: selected
                                        hoverEnabled: true
                                        implicitWidth: Math.min(gameBody.width, label.implicitWidth + 26)
                                        implicitHeight: Math.max(36, label.implicitHeight + 14)
                                        onClicked: Theme.store?.apply({gameMode:index})
                                        background: Rectangle {
                                            radius: 6
                                            color: setting.selected ? Theme.tint : setting.hovered ? Theme.hover : "#0dffffff"
                                            border.color: setting.visualFocus ? Theme.text : Theme.line
                                        }
                                        contentItem: LabelText {
                                            id: label
                                            horizontalAlignment: Text.AlignHCenter
                                            text: setting.modelData
                                            color: setting.selected ? Theme.tintInk : Theme.panelText
                                        }
                                    }
                                }
                            }
                            Text {
                                width: parent.width; color: Theme.muted; font.family: Theme.fontFamily
                                font.pixelSize: Theme.px(13); wrapMode: Text.Wrap
                                text: (gameBody.policy === 1 ? "Activates for any fullscreen app, including video players. " : "") +
                                    "Pauses animated backgrounds and most widgets across displays. Turns off glass, motion and ordinary banners. Critical alerts follow Do not disturb."
                            }
                        }
                    }
                    Loader {
                        width: parent.width; active: content.sectionName === "System" && typeof lumaUpdate !== "undefined"
                        visible: active; sourceComponent: UpdatePanel {}
                    }
                    LabelText { text: "About this PC"; height: 45; font.pixelSize: Theme.px(18); font.weight: Font.DemiBold }
                }
                Loader {
                    width: parent.width
                    active: content.sectionName === "Home"
                    visible: active
                    sourceComponent: SettingsHome {
                        onNavigate: (name, child) => content.route(name, child)
                    }
                }
                Loader {
                    id: personal
                    onLoaded: if (content.requestedGroup && content.sectionName === "Personalization")
                                  item.openGroup(content.requestedGroup)
                    width: parent.width
                    active: content.sectionName === "Personalization"
                    visible: active
                    sourceComponent: Component {
                        Personalization {
                            viewportHeight: detail.height - personal.y - 25
                            onNavigate: offset => {
                                glide.stop(); detail.cancelFlick();
                                detail.contentY = Math.max(0, Math.min(detail.contentHeight - detail.height, offset));
                            }
                        }
                    }
                }
                Loader {
                    width: parent.width
                    active: content.devices
                    visible: active
                    sourceComponent: Component { DeviceSettings {
                        section: content.sectionName
                        onNavigate: offset => {
                            glide.stop(); detail.cancelFlick();
                            detail.contentY = Math.max(0, Math.min(detail.contentHeight - detail.height, offset));
                        }
                    } }
                }
                Loader {
                    width: parent.width
                    active: content.sectionName === "Displays"
                    visible: active
                    sourceComponent: Component { DisplayPage {} }
                }
                Loader {
                    id: appsLoader
                    width: parent.width
                    active: content.sectionName === "Apps"
                    visible: active
                    sourceComponent: Component { AppsPage { defaults: content.initial === "Default apps" } }
                }
                Column {
                    visible: content.rows.length > 0
                    width: parent.width
                    spacing: 6
                    Repeater {
                        model: content.rows
                        delegate: AbstractButton {
                            id: row
                            required property var modelData
                            width: parent.width
                            height: 42
                            objectName: "setting-row-" + modelData[0]
                            hoverEnabled: true
                            Accessible.name: "Copy " + modelData[0] + " " + modelData[1]
                            onClicked: {
                                appActions.copyText(String(modelData[1]));
                                copied.restart();
                            }
                            Timer { id: copied; interval: 1400 }
                            MouseArea {
                                anchors.fill: parent
                                acceptedButtons: Qt.RightButton
                                onClicked: mouse => content.rowMenu(row, mouse.x, mouse.y, row.modelData)
                            }
                            background: Rectangle {
                                color: row.hovered ? Theme.hover : "#0affffff"
                                border.color: row.visualFocus ? Theme.accent : Theme.line
                                radius: 7
                            }
                            contentItem: RowLayout {
                                spacing: 9
                                LabelText {
                                    text: row.modelData[0]
                                    Layout.leftMargin: 12
                                }
                                LabelText {
                                    text: row.modelData[1]
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    Layout.rightMargin: 0
                                    horizontalAlignment: Text.AlignRight
                                }
                                Icon {
                                    opacity: copied.running || row.hovered || row.visualFocus ? 1 : 0
                                    Layout.rightMargin: 11
                                    name: copied.running ? "check" : "copy"
                                    size: 15
                                    color: Theme.text
                                }
                            }
                        }
                    }
                }
                Loader {
                    width: parent.width
                    active: content.sectionName === "Languages"
                    visible: active
                    source: active ? "Languages.qml" : ""
                }
                Loader {
                    id: general
                    width: parent.width
                    active: ["System","Notifications","Privacy","Accounts"].includes(content.sectionName)
                    visible: active
                    sourceComponent: Component {
                        GeneralSettings {
                            section: content.sectionName
                            onNavigate: name => content.route(name)
                        }
                    }
                }
                LabelText {
                    visible: content.refreshable && !content.devices && controls.message.length > 0
                    text: controls.message
                    font.pixelSize: Theme.px(13)
                    color: Theme.muted
                    width: parent.width
                    wrapMode: Text.Wrap
                }
            }
        }
    }
}
