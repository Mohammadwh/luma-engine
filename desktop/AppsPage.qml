pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Column {
    id: page
    objectName: "settings-apps"
    spacing: 8
    readonly property var backend: typeof lumaApps !== "undefined" ? lumaApps : null
    readonly property bool compact: width < Theme.px(450)
    property bool defaults: false
    property string message: ""
    property int shown: 24
    property int limit: 16
    property var directory: ({rows:[],total:0})
    readonly property bool writable: !!backend?.editable
    function updateDefaults() {
        delay.stop();
        if (defaults && backend && typeof backend.findDefaults === "function")
            directory = backend.findDefaults(query,limit);
    }
    Timer { id: delay; interval: 135; onTriggered: page.updateDefaults() }
    readonly property string query: search.text.trim().toLowerCase()
    readonly property var results: defaults ? directory.rows : installed
    readonly property var installed: {
        const items = backend ? Array.from(backend.applications || []) : [];
        if (!defaults && typeof controls !== "undefined" && typeof controls.hasTool === "function" && controls.hasTool("studio"))
            items.push({id: "studio", name: "Luma Studio", icon: ""});
        return items.filter(item => !query || [item.name, item.id, item.type, item.current].join(" ").toLowerCase().includes(query));
    }
    function refresh() {
        message = "";
        shown = 24;
        if (backend && typeof backend.refresh === "function") backend.refresh();
        limit = 16;
        updateDefaults();
    }
    function open(item) {
        message = "";
        if (item.id === "studio") controls.openTool("studio");
        else if (!backend.launch(item.id)) message = "Could not open " + item.name + ". Refresh the list and try again.";
    }
    function save(item, index) {
        const id = item.ids[index];
        if (!id || index === item.selected) return;
        const label = "Default app for " + item.name + " changed to " + item.names[index] + ".";
        message = backend.setDefault(item.type, id) || label;
        updateDefaults();
    }
    property bool initialized: false
    Component.onCompleted: { initialized = true; refresh(); }
    onQueryChanged: {
        if (!initialized) return;
        shown = 24;
        limit = 16;
        message = "";
        if (defaults) delay.restart();
    }
    onDefaultsChanged: {
        if (!initialized) return;
        search.clear();
        limit = 16;
        updateDefaults();
        message = "";
    }

    component LabelText: Text {
        color: Theme.text
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        textFormat: Text.PlainText
    }
    component Action: AbstractButton {
        id: action
        property string symbol: ""
        property bool selected: false
        hoverEnabled: true
        implicitHeight: Math.max(36, Theme.px(30))
        implicitWidth: symbol ? 38 : caption.implicitWidth + 24
        Accessible.name: text
        background: Rectangle {
            color: action.selected ? Theme.selection : action.hovered || action.down ? Theme.hover : "#10ffffff"
            border.color: action.visualFocus ? Theme.text : action.selected ? Theme.tint : Theme.line
            radius: 7
        }
        contentItem: Item {
            Icon { visible: !!action.symbol; anchors.centerIn: parent; name: action.symbol; size: 17 }
            LabelText {
                id: caption
                visible: !action.symbol
                text: action.text
                anchors.fill: parent
                horizontalAlignment: Text.AlignHCenter
                font.pixelSize: Theme.px(13)
            }
        }
    }
    RowLayout {
        width: parent.width
        spacing: 6
        Action {
            objectName: "apps-installed"
            Layout.fillWidth: true
            text: page.compact ? "Installed" : "Installed apps"
            selected: !page.defaults
            onClicked: page.defaults = false
        }
        Action {
            objectName: "apps-defaults"
            Layout.fillWidth: true
            text: page.compact ? "Defaults" : "Default apps"
            selected: page.defaults
            onClicked: page.defaults = true
        }
        Action {
            objectName: "apps-refresh"
            symbol: "refresh-cw"
            text: "Refresh apps"
            ToolTip.visible: hovered
            ToolTip.text: text
            onClicked: page.refresh()
        }
    }
    LabelText {
        visible: page.defaults
        width: parent.width
        text: "Choose defaults by file type or link"
        font.pixelSize: Theme.px(17)
        font.weight: Font.DemiBold
        height: Theme.px(32)
    }
    TextField {
        id: search
        objectName: "apps-search"
        width: parent.width
        height: Math.max(40, Theme.px(34))
        placeholderText: page.defaults ? (page.compact ? "Find a type or app" : "Search by app, extension (.pdf), MIME type or protocol (https)") : "Search installed apps"
        Accessible.name: placeholderText
        color: Theme.text
        placeholderTextColor: Theme.muted
        selectionColor: Theme.selection
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        leftPadding: 40
        rightPadding: 58
        selectByMouse: true
        onAccepted: if (!page.defaults && page.results.length === 1) page.open(page.results[0])
        background: Rectangle {
            radius: 7
            color: Theme.base
            border.color: search.activeFocus ? Theme.tint : Theme.line
        }
        Icon { x: 13; anchors.verticalCenter: parent.verticalCenter; name: "search"; color: Theme.muted; size: 17 }
        LabelText {
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            color: Theme.muted
            text: page.defaults ? page.directory.total : page.results.length
        }
        EditMenu { field: search }
    }
    LabelText {
        width: parent.width
        visible: text.length > 0
        color: page.message ? Theme.tint : Theme.muted
        text: page.message || (!page.backend ? "App settings are unavailable." :
            page.defaults && !page.writable ? "Preview only. Sign in to Luma to change default apps." :
            !page.results.length ? "No matching apps or file types." :
            page.defaults ? "Select an app and choose Apply. Changes apply to your Luma sessions." : "")
        font.pixelSize: Theme.px(13)
        wrapMode: Text.Wrap
    }
    AppMenu { id: menu }
    Repeater {
        model: page.defaults ? [] : page.installed.slice(0, page.shown)
        delegate: AbstractButton {
            id: app
            required property var modelData
            objectName: "apps-launch-" + modelData.id
            width: page.width
            height: Math.max(51, Theme.px(43))
            text: modelData.name
            Accessible.name: "Open " + text
            hoverEnabled: true
            onClicked: page.open(modelData)
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: event => {
                    const item = app.modelData;
                    const actions = [["arrow-right", "Open", () => page.open(item)]];
                    if (item.id.startsWith("app:") || item.id==="files" || item.id==="photos") {
                        const id = item.id.startsWith("app:") ? item.id.slice(4) : "luma-" + item.id + ".desktop";
                        actions.push(["settings","Choose defaults for this app",() => {
                            page.defaults = true;
                            search.text = id;
                            page.updateDefaults();
                            search.forceActiveFocus();
                            search.selectAll();
                        }]);
                    }
                    if (typeof appActions !== "undefined")
                        actions.push(["copy", "Copy app name", () => appActions.copyText(item.name)]);
                    menu.showAt(app, event.position.x, event.position.y, actions);
                }
            }
            background: Rectangle {
                radius: 7
                border.color: app.visualFocus ? Theme.tint : Theme.line
                color: app.hovered || app.down ? Theme.hover : "#0cffffff"
            }
            contentItem: RowLayout {
                spacing: 12
                Item {
                    Layout.leftMargin: 12
                    Layout.preferredWidth: 29
                    Layout.preferredHeight: 29
                    Image {
                        id: logo
                        anchors.fill: parent
                        source: Theme.themedIcon(app.modelData.icon)
                        sourceSize: Qt.size(40, 40)
                        asynchronous: true
                        fillMode: Image.PreserveAspectFit
                    }
                    Rectangle {
                        anchors.fill: parent
                        visible: logo.status !== Image.Ready
                        radius: 7
                        color: Theme.selection
                        LabelText {
                            anchors.centerIn: parent
                            text: Array.from(app.text)[0]?.toUpperCase() || "?"
                            font.weight: Font.DemiBold
                        }
                    }
                }
                LabelText { text: app.text; Layout.fillWidth: true }
                LabelText { text: "Open"; color: Theme.muted; font.pixelSize: Theme.px(13); visible: !page.compact }
                Icon { Layout.rightMargin: 13; name: "arrow-right"; color: Theme.muted; size: 16 }
            }
        }
    }
    Action {
        width: parent.width
        visible: !page.defaults && page.results.length > page.shown
        text: "Show more apps"
        onClicked: page.shown += 24
    }
    Repeater {
        model: page.defaults ? page.directory.rows : []
        delegate: Rectangle {
            id: handler
            required property var modelData
            width: page.width
            readonly property int heading: Math.max(59,Theme.px(52))
            height: page.compact ? heading+45 : Math.max(68, heading)
            radius: 7
            color: "#0cffffff"
            border.color: Theme.line
            Icon {
                x: 16
                y: ((page.compact ? handler.heading : parent.height)-height) / 2
                name: handler.modelData.symbol
                color: Theme.tint
            }
            Column {
                x: 48
                y: ((page.compact ? handler.heading : parent.height)-height) / 2
                width: (page.compact ? parent.width : selection.x) - x - 8
                spacing: 3
                LabelText {
                    id: title
                    width: parent.width
                    text: handler.modelData.name
                    font.weight: Font.DemiBold
                }
                LabelText {
                    width: parent.width
                    text: handler.modelData.detail
                    font.pixelSize: Theme.px(12)
                    color: Theme.muted
                }
                HoverHandler { id: details }
                ToolTip.visible: details.hovered
                ToolTip.delay: 500
                ToolTip.text: handler.modelData.detail
            }
            RowLayout {
                id: selection
                x: parent.width - width - 12
                width: page.compact ? parent.width - 24 : parent.width * .51
                y: page.compact ? handler.heading : (parent.height - height) / 2
                spacing: 7
                PreferenceSelect {
                    id: choice
                    objectName: "apps-handler-" + handler.modelData.type
                    Layout.fillWidth: true
                    Layout.minimumWidth: 40
                    Accessible.name: title.text
                    model: handler.modelData.names
                    enabled: page.writable && count > 0
                    currentIndex: handler.modelData.selected
                    displayText: currentText || handler.modelData.current || (count ? "Choose an app" : "No compatible app")
                    wheelEnabled: false
                }
                Action {
                    objectName: "apps-save-" + handler.modelData.type
                    text: "Apply"
                    selected: true
                    visible: page.writable && choice.currentIndex >= 0 && choice.currentIndex !== handler.modelData.selected
                    onClicked: page.save(handler.modelData, choice.currentIndex)
                }
            }
        }
    }
    Action {
        objectName: "apps-more-defaults"
        width: parent.width
        visible: page.defaults && page.directory.total > page.limit && page.limit < 512
        text: "Show more file types and links"
        onClicked: {
            page.limit += 24;
            page.updateDefaults();
        }
    }
}
