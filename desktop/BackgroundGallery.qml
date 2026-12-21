pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore as Core

Column {
    id: gallery
    objectName: "background-gallery"
    spacing: 9
    readonly property var library: typeof wallpaperLibrary !== "undefined" ? wallpaperLibrary : null
    property string outputName: ""
    readonly property string custom: String(Theme.store?.outputWallpaperUrls?.[outputName] || "")
    readonly property bool rotating: !!Theme.options.rotationEnabled
    readonly property string title: library?.names[library.selected] || ""
    readonly property bool small: width < Theme.px(600)
    property int tab: 0
    property string editing: ""
    readonly property var rows: !library ? [] : tab === 0 ? library.builtins : library.pictures
    readonly property bool hasPictures: !!library && library.pictures.some(row => !row.live && !row.missing)
    onTabChanged: { editing = ""; photos.positionViewAtBeginning() }
    onTitleChanged: editing = ""
    function changeMode(mode) {
        editing = mode;
        entry.text = mode === "rename" ? title : "";
        if (mode !== "delete") { entry.forceActiveFocus();entry.selectAll() }
    }
    function confirm() {
        if (!library || !editing) return;
        if (editing === "delete" ? library.erase() : library.create(entry.text,editing==="rename")) editing="";
    }
    component Field: TextField {
        color: Theme.text
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        placeholderTextColor: Theme.muted
        selectByMouse: true
        Layout.fillWidth: true
        Layout.minimumWidth: 70
        implicitHeight: 36
        leftPadding: 11
        background: Rectangle {
            radius: 7; color: Qt.alpha(Theme.base,.65)
            border.color: parent.activeFocus ? Theme.tint : Theme.line
        }
    }
    LumaPicker {
        id: chooseFiles
        multiple: true
        title: "Add pictures to " + gallery.title
        currentFolder: Core.StandardPaths.writableLocation(Core.StandardPaths.PicturesLocation)
        nameFilters: ["Pictures (*.jpg *.jpeg *.png *.webp *.bmp *.avif *.JPG *.JPEG *.PNG *.WEBP)"]
        onAccepted: gallery.library.add(selectedFiles)
    }
    GridLayout {
        width: parent.width
        columns: gallery.small ? 1 : 2
        rowSpacing: 7
        columnSpacing: 12
        RowLayout {
            spacing: 5
            Layout.fillWidth: true
            Repeater {
                model: ["Included", "Collections"]
                QuickButton {
                    required property int index
                    required property string modelData
                    objectName: "wall-tab-" + index
                    text: modelData
                    font.pixelSize: Theme.px(gallery.width < 345 ? 12 : 14)
                    primary: gallery.tab === index
                    framed: true
                    Layout.preferredWidth: 120
                    Layout.minimumWidth: 66
                    Layout.fillWidth: true
                    onClicked: gallery.tab=index
                }
            }
        }
        QuickButton {
            objectName: "wall-open-app"
            text: "Open Luma Wallpaper"
            framed: true
            Layout.fillWidth: gallery.small
            visible: typeof appActions !== "undefined" && typeof appActions.openWallpapers === "function"
            onClicked: appActions.openWallpapers()
        }
    }
    GridLayout {
        width: parent.width
        columns: gallery.small ? 1 : 2
        visible: gallery.tab===1
        PreferenceSelect {
            objectName: "wall-collection"
            model: gallery.library?.names || []
            currentIndex: gallery.library?.selected ?? -1
            Accessible.name: "Collection"
            Layout.fillWidth: true; Layout.minimumWidth: 70
            onActivated: index => gallery.library.select(index)
        }
        Flow {
            Layout.fillWidth: true; Layout.preferredWidth: 340
            spacing: 6
            QuickButton { objectName:"wall-new"; text:"New"; framed:true; onClicked: gallery.changeMode("new") }
            QuickButton { text:"Rename"; framed:true; onClicked: gallery.changeMode("rename") }
            QuickButton { text:"Delete"; framed:true; enabled: gallery.library?.names.length > 1; onClicked: gallery.changeMode("delete") }
            QuickButton { objectName:"wall-add"; text:"Add pictures"; primary:true; onClicked: chooseFiles.open() }
        }
    }
    GridLayout {
        columns: gallery.small ? 1 : 2
        width: parent.width; visible: !!gallery.editing
        Field {
            id: entry
            objectName: "wall-name"
            maximumLength: 56
            visible: gallery.editing !== "delete"
            placeholderText: "Collection name"
            onAccepted: gallery.confirm()
            Keys.onEscapePressed: gallery.editing = ""
        }
        QuickLabel {
            visible: gallery.editing==="delete"; Layout.fillWidth: true; Layout.minimumWidth: 60
            wrapMode: Text.Wrap
            text: "Delete “"+gallery.title+"”? Original files stay on disk."
        }
        Row {
            spacing: 6
            QuickButton {
                text: gallery.editing==="delete" ? "Delete collection" : "Save"
                primary: true
                enabled: gallery.editing==="delete" || !!entry.text.trim()
                onClicked: gallery.confirm()
            }
            QuickButton { text:"Cancel"; framed:true; onClicked:gallery.editing="" }
        }
    }
    RowLayout {
        width: parent.width
        QuickLabel {
            Layout.fillWidth:true; Layout.minimumWidth:40
            text: gallery.tab===0 ? "Use + to add to “" + gallery.title + "”"
                 : photos.count + (photos.count===1 ? " wallpaper" : " wallpapers") + "   ·   Click to set as background"
            font.pixelSize: Theme.px(13); color: Theme.muted
        }
        QuickButton {
            text:"Next picture"; framed:true; enabled: gallery.hasPictures
            onClicked: gallery.outputName ? gallery.library.advanceOn(gallery.outputName) : gallery.library.advance()
        }
    }
    GridView {
        id: photos
        objectName: "background-cards"
        width: parent.width
        readonly property int columns: Math.max(1,Math.min(5,Math.floor(width/Theme.px(193))))
        cellWidth: Math.floor((width-9)/columns)
        cellHeight: Math.round(Math.min(175,cellWidth*.505))+(gallery.tab===1 ? 80 : 54)
        height: Math.min(544, Math.ceil(count/columns)*cellHeight)
        model: gallery.rows
        clip:true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        delegate: Rectangle {
            id: card
            required property int index
            required property var modelData
            readonly property bool live: !!modelData.live
            readonly property string label: modelData.name || ""
            readonly property bool current: (!!gallery.custom || Theme.options.wallpaperMode === 0)
                && (gallery.custom || String(Theme.store?.wallpaperUrl || Theme.wallpaperUrl)) === String(modelData.url)
            width: photos.cellWidth-6
            height: photos.cellHeight-7
            radius: 10
            border.width: current ? 2 : 1
            border.color: current ? Theme.tint : action.hovered ? Theme.muted : Theme.line
            color: action.hovered ? Theme.hover : "#0affffff"
            AbstractButton {
                id: action
                objectName:"wall-set-"+card.index
                anchors.fill: parent; anchors.margins: 5
                anchors.bottomMargin: gallery.tab===1 ? 35 : 5
                hoverEnabled:true
                activeFocusOnTab:true
                enabled: !card.modelData.missing
                Accessible.name: "Set as background · "+card.label
                ToolTip.visible: hovered && !!ToolTip.text
                ToolTip.delay: 450
                ToolTip.text: Accessible.name
                onClicked: {
                    if (gallery.outputName) Theme.store.setOutputWallpaper(gallery.outputName, card.modelData.url)
                    else gallery.library.choose(card.modelData.url)
                }
                background: Rectangle { radius: 6; color:"transparent"; border.color: action.visualFocus ? Theme.tint : "transparent" }
                contentItem: Item {
                    Image {
                        id: thumb
                        x: 2; y: 2
                        width: parent.width-4; height: parent.height-36
                        fillMode: Image.PreserveAspectCrop
                        asynchronous:true; autoTransform:true; clip:true; smooth:true
                        sourceSize: Qt.size(512,315)
                        source: card.modelData.missing ? "" : card.live ? card.modelData.thumb : card.modelData.url
                    }
                    Icon {
                        anchors.centerIn: thumb
                        visible: card.live && !card.modelData.missing && (!thumb.source.toString() || thumb.status===Image.Error)
                        name: "video-camera"
                        size: 32
                        color: Theme.muted
                    }
                    Rectangle {
                        anchors.left: thumb.left
                        anchors.top: thumb.top
                        anchors.margins: 7
                        visible: card.live && !card.modelData.missing
                        color: "#bb10131f"
                        radius: 5
                        width: badge.implicitWidth + 14
                        height: badge.implicitHeight + 7
                        QuickLabel {
                            id: badge
                            anchors.centerIn: parent
                            text: "Live"
                            color: "white"
                            font.pixelSize: Theme.px(11)
                            font.weight: Font.DemiBold
                        }
                    }
                    QuickLabel {
                        anchors.centerIn:thumb
                        visible: card.modelData.missing || (!card.live && thumb.status===Image.Error)
                        text:"Wallpaper unavailable"; font.pixelSize: Theme.px(12)
                    }
                    QuickLabel {
                        x: 5; y: thumb.height+4; height: 32
                        width: parent.width - (gallery.tab===1 ? 12 : 48)
                        text: (card.current ? "✓  " : "") + card.label
                        font.pixelSize: Theme.px(13)
                    }
                }
            }
            Row {
                height: 29; spacing: 3
                anchors.right: parent.right; anchors.rightMargin: 6
                anchors.bottom: parent.bottom; anchors.bottomMargin: 7
                visible: gallery.tab===0
                QuickButton {
                    width: 29; height: 29; iconSize: 16; glyph:"plus"; framed:true
                    text:"Add to "+gallery.title
                    onClicked: gallery.library.add([card.modelData.url])
                }
            }
            Row {
                visible: gallery.tab===1
                anchors.horizontalCenter: parent.horizontalCenter
                y: parent.height-32; spacing: 4
                Repeater {
                    model: [["chevron-left","Earlier",-1],["chevron-right","Later",1],["trash","Remove from collection",0]]
                    QuickButton {
                        required property var modelData
                        width: Math.min(42,(card.width-16)/3); height: 26
                        text: modelData[1]; glyph: modelData[0]; iconSize: 15; framed:true
                        enabled: card.index+modelData[2]>=0 && card.index+modelData[2]<photos.count
                        onClicked: gallery.library.edit(card.index,modelData[2])
                    }
                }
            }
        }
    }
    QuickLabel {
        text: gallery.library?.message || ""
        visible: !!text; wrapMode: Text.Wrap; color: Theme.tint; width: parent.width
        font.pixelSize: Theme.px(13)
    }
    Rectangle {
        visible: !gallery.outputName
        width: parent.width; height: slide.implicitHeight+20; radius: 9
        color:"#0bffffff"; border.color: Theme.line
        GridLayout {
            id: slide
            anchors.centerIn: parent; width: parent.width-22
            columns: gallery.small ? 1 : 3
            Column {
                Layout.fillWidth: true; Layout.minimumWidth: 30; spacing: 3
                QuickLabel { width:parent.width; text:"Slideshow   ·   "+gallery.title; font.weight: Font.DemiBold }
                QuickLabel { width: parent.width; text:"Rotates still pictures only"; color:Theme.muted; font.pixelSize:Theme.px(12) }
            }
            PreferenceSelect {
                objectName:"appearance-rotationPeriod"
                Accessible.name: "Change picture every"
                Layout.fillWidth: gallery.small
                model:["1 minute","5 minutes","10 minutes","15 minutes","30 minutes","1 hour","6 hours","1 day"]
                currentIndex: Theme.options.rotationPeriod ?? 2
                onActivated: index => Theme.store.apply({rotationPeriod:index})
            }
            QuickButton {
                objectName: "appearance-rotationEnabled"
                text: gallery.rotating ? "On" : "Off"; framed:true; primary: gallery.rotating
                Accessible.name: "Slideshow"; Accessible.checkable:true; Accessible.checked: gallery.rotating
                enabled: !!gallery.library
                onClicked: gallery.library.playback(!gallery.rotating)
            }
        }
    }
}
