pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtCore as Core

Column {
    id: editor
    objectName: "login-editor"
    spacing: 9
    readonly property bool compact: width < 570
    readonly property var backend: spec.service
    readonly property bool ready: !!backend?.available && !backend.busy
    readonly property bool owner: !!backend?.active && !!backend.owner
    readonly property string picture: Theme.options.loginPicture || ""
    readonly property bool enfield: picture.endsWith("/luma/store/login/enfield/background.jpg")
    readonly property var templates: [
        { title:"Eclipse Night", layout:1, style:1, clock:true, detail:"Left · eclipse" },
        { title:"Blue Bloom", layout:0, style:1, clock:false, detail:"Centered · blue ribbon" },
        { title:"Sunrise", layout:2, style:0, clock:true, detail:"Right · daily Microsoft Spotlight" }
    ]
    readonly property var presets: [
        { title: "Eclipse", detail: "Glass · centered", settings: {loginStyle:0,loginLayout:0,loginDim:24,loginClock:true,loginAvatar:true} },
        { title: "Focus", detail: "Minimal · left", settings: {loginStyle:1,loginLayout:1,loginDim:42,loginClock:false,loginAvatar:false} },
        { title: "Studio", detail: "Solid · right", settings: {loginStyle:2,loginLayout:2,loginDim:18,loginClock:true,loginAvatar:true} }
    ]
    LoginSync { id: spec; autoSync: false }

    function applyTemplate(index) {
        const design = templates[index];
        Theme.store.apply({
            loginTemplate:index+1, loginPicture:"", loginFollow:false,
            loginAccent:"#2aabee", loginSurface:"#172533", loginDim:4,
            loginLayout:design.layout, loginStyle:design.style,
            loginClock:design.clock, loginAvatar:true
        });
    }
    function pictureName() {
        if (spec.templateId) return templates[spec.templateId-1].title;
        if (enfield) return "Enfield · Poster";
        if (!picture) return "Eclipse wallpaper";
        const name = picture.split("/").pop();
        try { return decodeURIComponent(name); } catch (e) { return name; }
    }
    function publish() {
        if (!ready) return;
        const data = JSON.parse(spec.signature);
        data.Wallpaper = picture;
        data.Enfield = enfield;
        backend.apply(data);
    }
    LumaPicker {
        id: picker
        title: "Choose a login picture"
        acceptLabel: "Choose"
        currentFolder: Core.StandardPaths.writableLocation(Core.StandardPaths.PicturesLocation)
        nameFilters: ["Pictures (*.jpg *.jpeg *.png *.webp *.JPG *.JPEG *.PNG *.WEBP)"]
        onAccepted: Theme.store.apply({loginPicture:selectedFile.toString(),loginTemplate:0})
    }

    component Detail: QuickLabel {
        wrapMode: Text.Wrap
        elide: Text.ElideNone
        color: Theme.muted
        font.pixelSize: Theme.px(13)
    }
    component Card: Rectangle {
        width: editor.width
        radius: 9
        border.color: Theme.line
        color: "#0affffff"
    }

    Item {
        id: hero
        width: editor.width
        height: preview.height + (editor.compact ? styles.height + 9 : 0)
        Rectangle {
            id: preview
            color: Theme.line
            radius: 7
            width: parent.width - (editor.compact ? 0 : styles.width + 10)
            height: Math.max(editor.compact ? 120 : 206, Math.min(356,Math.round(width*9/16)))
            LoginFace {
                id: face
                objectName: "login-preview"
                anchors.fill: parent
                anchors.margins: 1
                templateId: spec.templateId
                customWallpaper: !!editor.picture
                accent: spec.accent
                surface: spec.surface
                ink: spec.ink
                placement: spec.layout
                style: spec.style
                dimming: spec.dim
                showClock: spec.clockVisible
                clock12: spec.twelveHour
                showPower: spec.powerVisible
                showAvatar: spec.avatarVisible
                wallpaper: editor.picture || "file:///usr/share/sddm/themes/luma-eclipse/wallpaper.png"
                previewName: typeof lumaSession !== "undefined" && lumaSession && !lumaSession.anonymous
                             ? lumaSession.displayName || "Luma" : "User"
            }

        }
        Grid {
            id: styles
            x: editor.compact ? 0 : parent.width - width
            y: editor.compact ? preview.height + 9 : 0
            width: editor.compact ? parent.width : Math.min(236,Math.max(178,parent.width*.28))
            columns: editor.compact ? 3 : 1
            spacing: 6
            Repeater {
                model: editor.presets
                AbstractButton {
                    id: preset
                    required property int index
                    required property var modelData
                    objectName: "login-preset-" + index
                    width: editor.compact ? (styles.width-12)/3 : styles.width
                    height: editor.compact ? 37 : (preview.height-12)/3
                    text: modelData.title
                    Accessible.name: text + " · " + modelData.detail
                    Accessible.selected: chosen
                    hoverEnabled: true
                    readonly property bool chosen: !spec.templateId && !editor.enfield &&
                                                   Object.keys(modelData.settings).every(k => Theme.options[k] === modelData.settings[k])
                    onClicked: Theme.store.apply(Object.assign({},modelData.settings,{loginTemplate:0},
                                                               editor.enfield ? {loginPicture:""} : {}))
                    background: Rectangle {
                        radius: 8
                        color: preset.chosen ? Qt.alpha(Theme.selection,.36) : preset.hovered ? Theme.hover : "#0affffff"
                        border.color: preset.visualFocus ? Theme.text : preset.chosen ? Theme.tint : Theme.line
                    }
                    contentItem: Item {
                        Rectangle {
                            visible: !editor.compact
                            anchors.verticalCenter: parent.verticalCenter
                            x: 9
                            width: 42; height: 30
                            radius: 4
                            gradient: Gradient {
                                GradientStop { position:0; color:spec.accent }
                                GradientStop { position:1; color:spec.surface }
                            }
                            Rectangle {
                                width: 13; height: 17; radius: 3
                                anchors.centerIn: parent
                                anchors.horizontalCenterOffset: [0,-9,9][preset.index]
                                color: ["#73ffffff","transparent",spec.surface][preset.index]
                                Rectangle { width:5; height:5; radius:3; color:"white"; x:4; y:3 }
                                Rectangle { width:9; height:2; radius:1; color:"#ddffffff"; x:2; y:11 }
                            }
                        }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            x: editor.compact ? 3 : 60
                            width: parent.width-x-4
                            spacing: 3
                            QuickLabel {
                                width: parent.width
                                horizontalAlignment: editor.compact ? Text.AlignHCenter : Text.AlignLeft
                                font.weight: Font.DemiBold
                                text: preset.text
                            }
                            QuickLabel {
                                visible: !editor.compact
                                width: parent.width
                                color: Theme.muted
                                font.pixelSize: Theme.px(12)
                                text: preset.modelData.detail
                            }
                        }
                    }
                }
            }
        }
    }

    QuickLabel {
        width: editor.width
        text: "Sign-in templates"
        font.weight: Font.DemiBold
    }
    Row {
        id: designs
        objectName: "appearance-loginTemplate"
        width: editor.width
        spacing: editor.compact ? 6 : 10
        Repeater {
            model: editor.templates
            AbstractButton {
                id: design
                required property int index
                required property var modelData
                readonly property bool selected: spec.templateId === index+1
                objectName: "login-template-" + (index+1)
                text: modelData.title
                Accessible.name: text + " · " + modelData.detail
                Accessible.selected: selected
                activeFocusOnTab: true
                hoverEnabled: true
                width: (designs.width - designs.spacing*2)/3
                height: thumbnail.height + caption.implicitHeight + 22
                padding: 5
                onClicked: editor.applyTemplate(index)
                Keys.onReturnPressed: clicked()
                ToolTip.visible: hovered && caption.truncated
                ToolTip.text: text
                background: Rectangle {
                    radius: 9
                    border.color: design.visualFocus ? Theme.text : design.selected ? Theme.tint : Theme.line
                    border.width: design.selected || design.visualFocus ? 2 : 1
                    color: design.selected ? Qt.alpha(Theme.selection,.36) : design.hovered ? Theme.hover : "#0affffff"
                }
                contentItem: Item {
                    // Use the real presentation in preview mode. No sign-in
                    // components, power actions or password fields are created.
                    LoginFace {
                        id: thumbnail
                        width: parent.width
                        height: Math.max(1,Math.round(width*9/16))
                        enabled: false
                        templateId: design.index+1
                        placement: design.modelData.layout
                        style: design.modelData.style
                        showClock: design.modelData.clock
                        clock12: spec.twelveHour
                        dimming: 4
                        previewName: face.previewName
                        ink: "#ffffff"
                    }
                    QuickLabel {
                        id: caption
                        anchors.top: thumbnail.bottom
                        anchors.topMargin: 6
                        width: parent.width
                        text: design.text
                        horizontalAlignment: Text.AlignHCenter
                        font.pixelSize: Theme.px(editor.compact ? 12 : 13)
                        font.weight: design.selected ? Font.DemiBold : Font.Medium
                        color: design.selected ? Theme.tint : Theme.text
                    }
                    Rectangle {
                        visible: design.selected
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 4
                        width: 19; height: 19; radius: 10
                        color: Theme.tint
                        Icon { anchors.centerIn: parent; size: 13; name: "check"; color: Theme.base }
                    }
                }
            }
        }
    }

    Detail {
        width: editor.width
        visible: spec.templateId === 3
        text: "Sunrise updates daily from Microsoft Spotlight. If no photo is available, Luma tries Bing’s daily image and keeps the last photo offline."
    }
    Card {
        height: pictureRow.height+20
        Flow {
            id: pictureRow
            width: parent.width-22
            x: 11; y: 10; spacing: 7
            Column {
                width: editor.compact ? parent.width : parent.width - choose.width - clear.width - 14
                spacing: 1
                QuickLabel { width: parent.width; text: "Login picture"; font.weight: Font.DemiBold }
                QuickLabel { width: parent.width; text: editor.pictureName(); color: Theme.muted; font.pixelSize: Theme.px(13) }
            }
            QuickButton {
                id: choose
                objectName: "login-browse"
                text: editor.compact ? "Choose…" : "Choose picture…"
                framed: true
                onClicked: picker.open()
            }
            QuickButton {
                id: clear
                objectName: "login-default"
                text: "Use default"
                enabled: !!editor.picture || spec.templateId !== 0
                onClicked: Theme.store.apply({loginPicture:"", loginTemplate:0})
            }
        }
    }
    Card {
        height: status.height+22
        Column {
            id: status
            x: 11; y: 11; width: parent.width-22
            spacing: 7
            QuickLabel {
                width: parent.width
                text: editor.owner ? "Active on this computer" : editor.backend?.active ? "Luma is active on this computer" : "Login preview"
                font.weight: Font.DemiBold
                color: editor.owner ? Theme.tint : Theme.text
            }
            Detail {
                width: parent.width
                text: !editor.backend?.available ? "To apply this preview, open Settings in an installed Luma session with SDDM and its Luma theme."
                    : editor.enfield ? "This preview shows the poster. Apply Enfield to play its video behind the Luma sign-in and lock screens. The first installation needs administrator approval."
                    : editor.owner ? "Colors and layout sync automatically. Apply to update the picture for everyone on this computer."
                    : "Apply to use this login screen and picture for all accounts on this computer. Administrator approval is required."
            }
            Flow {
                width: parent.width
                spacing: 7
                QuickButton {
                    objectName: "login-apply"
                    primary: true
                    text: editor.backend?.busy ? "Please wait…" : "Apply login screen"
                    enabled: editor.ready
                    onClicked: editor.publish()
                }
                QuickButton {
                    objectName: "login-restore"
                    visible: !!editor.backend?.active
                    enabled: editor.ready
                    framed: true
                    text: "Restore previous theme"
                    onClicked: editor.backend.restore()
                }
            }
            Detail {
                objectName: "login-feedback"
                visible: text.length > 0
                width: parent.width
                text: editor.backend?.message || ""
                color: Theme.tint
            }
        }
    }
}
