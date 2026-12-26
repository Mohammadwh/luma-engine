pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Column {
    id: page
    objectName: "settings-apps"
    spacing: 8
    readonly property var backend: typeof lumaApps !== "undefined" ? lumaApps : null
    readonly property var removal: backend?.removal ?? null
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
        if (!backend.launch(item.id)) message = "Could not open " + item.name + ". Refresh the list and try again.";
    }
    function save(item, index) {
        const id = item.ids[index];
        if (!id || index === item.selected) return;
        const label = "Default app for " + item.name + " changed to " + item.names[index] + ".";
        message = backend.setDefault(item.type, id) || label;
        updateDefaults();
    }
    Connections {
        target: page.backend
        function onChanged() { if (page.defaults) delay.restart() }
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
    Popup {
        id: removalDialog
        objectName: "apps-uninstall-dialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(Theme.px(450), (parent?.width || 480) - 24)
        height: Math.min((parent?.height || 500) - 24, body.implicitHeight + topPadding + bottomPadding)
        padding: width < 330 ? 14 : 22
        modal: true
        focus: true
        closePolicy: Popup.NoAutoClose
        visible: !!parent && phase !== "idle"
        readonly property string phase: page.removal?.state || "idle"
        readonly property bool waiting: phase === "checking" || phase === "removing"
        readonly property string appName: page.removal?.appName || "this app"
        readonly property int percent: page.removal?.progress ?? -1
        readonly property bool canRetry: phase === "error" && Array.from(page.backend?.applications || []).some(
            item => item.id === page.removal.appId && item.canUninstall)
        function focusDefault() {
            if (visible && !waiting) dismiss.forceActiveFocus(Qt.PopupFocusReason);
        }
        onOpened: focusDefault()
        onPhaseChanged: Qt.callLater(focusDefault)
        background: Rectangle { radius: 11; color: Theme.base; border.color: Theme.rim }
        contentItem: ColumnLayout {
            id: body
            spacing: 15
            Keys.onEscapePressed: if (!removalDialog.waiting) page.removal.dismiss()
            Flickable {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: summary.implicitHeight
                Layout.minimumHeight: 0
                clip: true
                contentWidth: width
                contentHeight: summary.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                Column {
                    id: summary
                    width: parent.width - 6
                    spacing: 10
                    LabelText {
                        width: parent.width
                        font.pixelSize: Theme.px(19)
                        font.weight: Font.DemiBold
                        wrapMode: Text.Wrap
                        elide: Text.ElideNone
                        text: {
                            const name = removalDialog.appName;
                            switch (removalDialog.phase) {
                            case "checking": return "Checking " + name + "…";
                            case "confirm": return "Uninstall " + name + "?";
                            case "removing": return "Uninstalling " + name + "…";
                            case "success": return name + " uninstalled";
                            case "error": return "Couldn’t uninstall " + name;
                            default: return "";
                            }
                        }
                    }
                    LabelText {
                        width: parent.width
                        text: [page.removal?.source, page.removal?.packageName].filter(Boolean).join("  ·  ")
                        visible: text.length > 0
                        color: Theme.muted
                        font.pixelSize: Theme.px(13)
                        wrapMode: Text.Wrap
                        elide: Text.ElideNone
                    }
                    LabelText {
                        visible: removalDialog.phase === "confirm"
                        width: parent.width
                        wrapMode: Text.Wrap
                        elide: Text.ElideNone
                        text: "This removes the entire package, including any other apps and shortcuts it provides."
                    }
                    LabelText {
                        objectName: "apps-uninstall-status"
                        width: parent.width
                        visible: !!text
                        wrapMode: Text.Wrap
                        elide: Text.ElideNone
                        text: page.removal?.message || ""
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: removalDialog.waiting || removalDialog.phase === "success"
                spacing: 12
                ProgressBar {
                    id: progress
                    objectName: "apps-uninstall-progress"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 6
                    Accessible.name: "Uninstall progress"
                    from: 0
                    to: 100
                    indeterminate: removalDialog.waiting && removalDialog.percent < 0
                    value: removalDialog.phase === "success" ? 100 : Math.max(0, removalDialog.percent)
                    background: Rectangle { color: Theme.line; radius: 3 }
                    contentItem: Item {
                        clip: true
                        Rectangle {
                            width: parent.width * (progress.indeterminate ? .28 : progress.position)
                            height: parent.height
                            color: Theme.tint
                            radius: 3
                            property real sweep
                            x: progress.indeterminate ? (parent.width + width) * (Theme.animations ? sweep : .5) - width : 0
                            NumberAnimation on sweep {
                                running: progress.visible && progress.indeterminate && Theme.animations
                                loops: Animation.Infinite
                                from: 0
                                to: 1
                                duration: Theme.ms(1150)
                            }
                        }
                    }
                }
                LabelText {
                    visible: !progress.indeterminate
                    text: Math.round(progress.value) + "%"
                    color: Theme.muted
                    font.pixelSize: Theme.px(13)
                }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: !removalDialog.waiting
                spacing: 8
                QuickButton {
                    id: dismiss
                    focus: visible
                    objectName: "apps-uninstall-dismiss"
                    Layout.fillWidth: true
                    framed: true
                    text: removalDialog.phase === "confirm" ? "Cancel" : "Close"
                    onClicked: page.removal.dismiss()
                }
                QuickButton {
                    objectName: "apps-uninstall-retry"
                    Layout.fillWidth: true
                    visible: removalDialog.canRetry
                    text: "Try again"
                    primary: true
                    onClicked: {
                        const id = page.removal.appId;
                        page.removal.dismiss();
                        page.backend.prepareUninstall(id);
                    }
                }
                QuickButton {
                    objectName: "apps-uninstall-confirm"
                    Layout.fillWidth: true
                    visible: removalDialog.phase === "confirm"
                    text: "Uninstall"
                    primary: true
                    onClicked: if (removalDialog.phase === "confirm") page.removal.confirm()
                }
            }
        }
    }

    Repeater {
        model: page.defaults ? [] : page.installed.slice(0, page.shown)
        delegate: Rectangle {
            id: row
            required property var modelData
            width: page.width
            height: Math.max(51, Theme.px(43))
            radius: 7
            border.color: app.visualFocus ? Theme.tint : Theme.line
            color: app.hovered || app.down ? Theme.hover : "#0cffffff"

            // Keep the two hit targets separate, even when Uninstall is disabled.
            AbstractButton {
                id: app
                readonly property var modelData: row.modelData
                objectName: "apps-launch-" + modelData.id
                anchors.left: parent.left
                anchors.right: removalSlot.left
                height: parent.height
                activeFocusOnTab: true
                Keys.onReturnPressed: clicked()
                Keys.onEnterPressed: clicked()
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
            Item {
                id: removalSlot
                anchors.right: parent.right
                anchors.rightMargin: 9
                anchors.verticalCenter: parent.verticalCenter
                width: uninstall.implicitWidth
                height: uninstall.implicitHeight
                readonly property string reason: row.modelData.uninstallReason || "This app is not managed by a supported package manager."
                HoverHandler { id: pointer }
                ToolTip.visible: pointer.hovered && (!uninstall.enabled || !!uninstall.glyph)
                ToolTip.delay: 400
                ToolTip.text: uninstall.enabled ? "Uninstall" : reason
                QuickButton {
                    id: uninstall
                    objectName: "apps-uninstall-" + row.modelData.id
                    text: "Uninstall"
                    Accessible.name: "Uninstall " + row.modelData.name
                    Accessible.description: enabled ? "" : removalSlot.reason
                    hint: ""
                    framed: true
                    glyph: row.width < Theme.px(265) ? "trash" : ""
                    enabled: !!row.modelData.canUninstall && removalDialog.phase === "idle" && !!page.removal
                    onClicked: if (enabled) page.backend.prepareUninstall(row.modelData.id)
                }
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
