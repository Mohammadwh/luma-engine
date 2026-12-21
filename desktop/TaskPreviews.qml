pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

Rectangle {
    id: panel
    objectName: "task-previews"
    readonly property string app: desk.popup === "preview" ? desk.selectedGroup : ""
    readonly property var group: Array.from(desk.tasks).find(row => row.app === app)
    readonly property real targetKey: desk.selectedWindow || 0
    readonly property var tasks: targetKey
        ? (group?.windows || []).filter(w => w.key === targetKey)
        : group?.windows || []
    readonly property var provider: typeof windowPreviews !== "undefined" ? windowPreviews : null
    readonly property var prefs: Theme.options
    readonly property bool vertical: (prefs.barEdge ?? 0) >= 2
    readonly property int screenWidth: Math.max(1, Screen.width - 16 - (vertical ? (prefs.barHeight ?? 48) : 0))
    readonly property int screenHeight: Math.max(1, Screen.height - 16 - (vertical ? 0 : (prefs.barHeight ?? 48)))
    readonly property int style: prefs.previewStyle ?? 0
    readonly property bool listMode: style === 1 || (style === 2 && tasks.length >= (prefs.previewThreshold ?? 6))
                                     || screenHeight < 144 || screenWidth < 155
    readonly property int layout: listMode ? 2 : ((prefs.previewLayout ?? 0) || (vertical ? 2 : 1))
    readonly property real factor: (prefs.previewScale ?? 100) / 100
    readonly property bool pixels: prefs.previewSizing === 1
    readonly property int imageWidth: pixels ? (prefs.previewWidth ?? 222) : Math.round(222 * factor)
    readonly property int imageHeight: pixels ? (prefs.previewHeight ?? 124) : Math.round(124 * factor)
    readonly property int captureWidth: Math.ceil(imageWidth * Screen.devicePixelRatio)
    readonly property int captureHeight: Math.ceil(imageHeight * Screen.devicePixelRatio)
    readonly property int refreshMode: Theme.gaming ? 2 : (prefs.previewRefresh ?? 0)
    readonly property int closeStyle: prefs.previewClose ?? 0
    // One viewport per page. Keep the surface stable while paging through a
    // partially filled last row. Margins are separate from the image size.
    readonly property int stepX: listMode ? Math.max(325, Theme.px(325)) : imageWidth + 18
    readonly property int stepY: listMode ? Math.max(44, Theme.px(40)) : imageHeight + 47
    readonly property int limit: Math.max(1, Math.min(prefs.previewLimit ?? 8, tasks.length, 8))
    readonly property int columns: Math.max(1, Math.min(Math.floor((screenWidth - 12) / stepX),
        layout === 1 ? limit : layout === 2 ? 1 : Math.ceil(Math.sqrt(limit))))
    readonly property int rows: {
        const wanted = layout === 1 ? 1 : Math.ceil(limit / columns);
        const needPager = tasks.length > limit || tasks.length > columns * wanted || 12 + wanted * stepY > screenHeight;
        return Math.max(1, Math.min(wanted, Math.floor((screenHeight - 12 - (needPager ? 32 : 0)) / stepY)));
    }
    readonly property int capacity: Math.min(limit, columns * rows)
    readonly property int pages: Math.max(1, Math.ceil(tasks.length / capacity))
    property int page: 0
    readonly property var cards: tasks.slice(page * capacity, (page + 1) * capacity)
    readonly property string keys: visible && app && !listMode ? cards.map(task => task.key).join(",") : ""
    implicitWidth: Math.min(screenWidth, 12 + stepX * columns)
    implicitHeight: Math.min(screenHeight, 12 + stepY * rows + (pages > 1 ? 32 : 0))
    radius: Math.min(12, Theme.radius)
    color: Theme.glass
    GlassPane {}
    border.color: Theme.rim
    clip: true

    function requestFrames() {
        if (provider) {
            provider.setRefreshMode(refreshMode);
            provider.show(keys ? cards.map(task => task.key) : [], captureWidth, captureHeight);
        }
    }
    onCaptureWidthChanged: Qt.callLater(requestFrames)
    onCaptureHeightChanged: Qt.callLater(requestFrames)
    onRefreshModeChanged: Qt.callLater(requestFrames)
    onKeysChanged: Qt.callLater(requestFrames)
    Component.onCompleted: Qt.callLater(requestFrames)
    Component.onDestruction: if (provider)
        provider.show([])
    onPagesChanged: if (page >= pages)
        page = pages - 1
    onTargetKeyChanged: page = 0
    onAppChanged: {
        page = 0;
        if (app && tracking.hovered)
            desk.previewHover(app, true, true);
    }
    HoverHandler {
        id: tracking
        onHoveredChanged: if (panel.app)
            desk.previewHover(panel.app, hovered, true)
    }
    WheelHandler {
        enabled: panel.pages > 1
        onWheel: event => {
            const delta = event.angleDelta.y || event.angleDelta.x || event.pixelDelta.y || event.pixelDelta.x;
            panel.page = Math.max(0, Math.min(panel.pages - 1, panel.page - Math.sign(delta)));
            event.accepted = true;
        }
    }
    function act(key, close) {
        // Recheck the key after a title change, move or close while pressed.
        const task = tasks.find(item => item.key === key);
        if (!app || !task)
            return;
        if (!close && task.active)
            desk.toggle("preview");
        else
            desk.taskAction(key, close);
    }

    component LabelText: Text {
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(13)
        color: Theme.text
        textFormat: Text.PlainText
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
    component SymbolButton: AbstractButton {
        id: button
        property string glyph
        width: 30
        height: 28
        padding: 0
        hoverEnabled: true
        opacity: enabled ? 1 : .35
        Accessible.name: text
        background: Rectangle {
            radius: Math.min(5, Theme.radius)
            color: button.hovered || button.down ? (button.glyph === "x" ? "#c42b1c" : Theme.hover) : "transparent"
        }
        contentItem: Item {
            Icon {
                anchors.centerIn: parent
                name: button.glyph
                size: 15
            }
        }
    }

    Item {
        id: strip
        x: 8
        y: 8
        width: Math.max(1, parent.width - 16)
        height: Math.max(1, parent.height - 16 - (panel.pages > 1 ? 32 : 0))
        readonly property int spacing: 4
        readonly property real strideX: (width + spacing) / panel.columns
        readonly property real strideY: (height + spacing) / panel.rows
        Repeater {
            model: panel.cards
            delegate: AbstractButton {
                id: card
                required property var modelData
                required property int index
                objectName: "preview-window-" + modelData.key
                x: Math.round((index % panel.columns) * strip.strideX)
                y: Math.round(Math.floor(index / panel.columns) * strip.strideY)
                width: Math.max(1, Math.floor(strip.strideX) - strip.spacing)
                height: Math.max(1, Math.floor(strip.strideY) - strip.spacing)
                readonly property bool highlighted: hovered || closeButton.hovered
                readonly property int header: panel.listMode ? height : 36
                padding: 0
                text: modelData.title || panel.group?.label || "Window"
                hoverEnabled: true
                Accessible.name: text
                onClicked: panel.act(modelData.key, false)
                background: Rectangle {
                    radius: Math.min(7, Theme.radius)
                    color: card.highlighted ? Theme.hover : card.modelData.active ? Qt.tint(Theme.base, Theme.hover) : Theme.base
                    border.color: card.highlighted ? Theme.tint : card.modelData.active ? Theme.accent : Theme.line
                    Behavior on color {
                        ColorAnimation {
                            duration: Theme.ms(90)
                        }
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.RightButton | ((panel.prefs.previewMiddle ?? true) ? Qt.MiddleButton : Qt.NoButton)
                    onClicked: mouse => {
                        if (mouse.button === Qt.MiddleButton)
                            panel.act(card.modelData.key, true);
                        else if (panel.app)
                            desk.taskMenu(panel.app, desk.taskCenter, card.modelData.key);
                    }
                }
                contentItem: Item {
                    Image {
                        id: icon
                        x: 10
                        y: (card.header - height) / 2
                        width: 18
                        height: 18
                        sourceSize: Qt.size(36, 36)
                        source: Theme.themedIcon(panel.group?.icon || "")
                        fillMode: Image.PreserveAspectFit
                        Icon {
                            visible: icon.status !== Image.Ready
                            name: "monitor"
                            size: 17
                        }
                    }
                    LabelText {
                        x: 36
                        width: Math.max(0, (panel.closeStyle === 2 ? parent.width - 8 : closeButton.x) - x - 3)
                        height: card.header
                        color: panel.listMode && card.modelData.minimized ? Theme.muted : Theme.text
                        text: panel.targetKey && panel.group?.label && !card.text.includes(panel.group.label) ? panel.group.label + " · " + card.text : card.text
                    }
                    SymbolButton {
                        id: closeButton
                        objectName: "preview-close-" + card.modelData.key
                        x: parent.width - width - 4
                        y: (card.header - height) / 2
                        visible: panel.closeStyle === 0 || (panel.closeStyle === 1 && card.highlighted)
                        glyph: "x"
                        text: "Close " + card.text
                        onClicked: panel.act(card.modelData.key, true)
                    }
                    Rectangle {
                        visible: !panel.listMode
                        x: 7
                        y: 36
                        width: Math.max(1, parent.width - 14)
                        height: Math.max(1, parent.height - y - 7)
                        clip: true
                        radius: Math.min(4, Theme.radius)
                        color: Qt.darker(Theme.base, 1.35)
                        Image {
                            id: preview
                            objectName: "preview-image-" + card.modelData.key
                            anchors.fill: parent
                            source: panel.listMode ? "" : (panel.provider?.frames[card.modelData.key] || "")
                            // Keep the last frame on screen while a live update
                            // for this same window is decoded (Qt 6.8+).
                            property string displayedKey: ""
                            Component.onCompleted: if ("retainWhileLoading" in preview)
                                preview["retainWhileLoading"] = true
                            onStatusChanged: {
                                if (status === Image.Ready)
                                    displayedKey = String(card.modelData.key);
                                else if (status !== Image.Loading)
                                    displayedKey = "";
                            }
                            visible: status === Image.Ready || (status === Image.Loading && displayedKey === String(card.modelData.key))
                            cache: false
                            fillMode: panel.prefs.previewFit === 1 ? Image.PreserveAspectCrop : Image.PreserveAspectFit
                            smooth: true
                        }
                        Column {
                            anchors.centerIn: parent
                            visible: !preview.visible
                            width: Math.max(1, parent.width - 12)
                            spacing: 5
                            Image {
                                id: fallback
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: Math.max(12, Math.min(40, parent.parent.height - 32))
                                height: width
                                sourceSize: Qt.size(80, 80)
                                source: icon.source
                                fillMode: Image.PreserveAspectFit
                                Icon {
                                    visible: fallback.status !== Image.Ready
                                    name: "monitor"
                                    size: fallback.width
                                    color: Theme.muted
                                }
                            }
                            LabelText {
                                width: parent.width
                                color: Theme.muted
                                horizontalAlignment: Text.AlignHCenter
                                text: card.modelData.minimized ? "Minimized" : panel.group?.label || ""
                            }
                        }
                    }
                }
            }
        }
    }
    Row {
        visible: panel.pages > 1
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 5
        spacing: 8
        SymbolButton {
            objectName: "preview-previous"
            text: "Previous windows"
            glyph: "chevron-left"
            enabled: panel.page > 0
            onClicked: panel.page--
        }
        LabelText {
            height: 28
            text: (panel.page + 1) + " / " + panel.pages
            color: Theme.muted
        }
        SymbolButton {
            objectName: "preview-next"
            text: "More windows"
            glyph: "chevron-right"
            enabled: panel.page + 1 < panel.pages
            onClicked: panel.page++
        }
    }
}
