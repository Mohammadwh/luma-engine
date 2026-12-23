import QtQuick
import QtTest
import "../../desktop" as Luma

Item {
    id: scene
    width: 800; height: 600
    Component { id: form; Item {} }
    Luma.LoginFace {
        id: face
        width: scene.width; height: scene.height
        wallpaper: ""
        animated: false
        signIn: form
        powerActions: [{id:"suspend",label:"Sleep",icon:"moon"},{id:"hibernate",label:"Hibernate",icon:"hibernate"},{id:"reboot",label:"Restart",icon:"restart"},{id:"poweroff",label:"Shut down",icon:"power"}]
    }
    TestCase {
    id: test
    name: "SharedLoginFace"
    when: windowShown
    SignalSpy { id: requests; target: face; signalName: "powerRequested" }
    function init() { requests.clear() }
    function test_motion_is_optional() {
        const loader = findChild(face, "login-motion")
        verify(loader && !loader.active && !loader.enabled)
        const preview = Qt.createComponent(Qt.resolvedUrl("../../desktop/Enfield.qml"))
        tryVerify(() => preview.status !== Component.Loading)
        compare(preview.status, Component.Ready, preview.errorString())
        face.signIn = null
        face.enfield = true
        verify(face.preview && !loader.active)
        face.enfield = false
        face.signIn = form
        verify(!face.preview && !loader.active)
    }
    function test_geometry() {
        let panel = findChild(face,"login-shared-form")
        let field = findChild(face,"login-shared-credentials")
        verify(panel && field)
        for (const dimensions of [[960,720],[480,640],[1920,1080]]) {
            face.width = dimensions[0]; face.height = dimensions[1]
            wait(30)
            const origin = panel.mapToItem(face,0,0)
            const bottom = panel.mapToItem(face,panel.width,panel.height)
            verify(origin.x >= 0 && origin.y >= 0)
            verify(bottom.x <= face.width && bottom.y <= face.height)
        }
        face.width=scene.width; face.height=scene.height; wait(50)
    }
    function test_template_wallpapers() {
        const files = ["login-eclipse.jpg", "login-bloom.jpg", "login-sunrise.jpg"]
        const panel = findChild(face,"login-shared-form")
        const backdrop = findChild(face,"login-backdrop")
        verify(panel && backdrop)
        for (const id of [1, 2, 3]) {
            face.templateId = id
            compare(face.showClock, id !== 2)
            tryCompare(backdrop, "status", Image.Ready)
            verify(backdrop.source.toString().endsWith("/" + files[id-1]))
            for (const size of [[1920,1080],[480,640],[800,600]]) {
                face.width = size[0]; face.height = size[1]
                wait(25)
                const a = panel.mapToItem(face,0,0)
                const b = panel.mapToItem(face,panel.width,panel.height)
                verify(a.x >= 0 && a.y >= 0 && b.x <= face.width && b.y <= face.height)
                verify(b.x - a.x <= 352, "Do not magnify the form on large displays")
                const avatar = findChild(face,"login-shared-avatar")
                verify(avatar.width*face.magnification <= 120)
                if (face.width === 1920) {
                    if (id === 1) verify(b.x < face.width / 2)
                    if (id === 2) verify(Math.abs(a.x+b.x-face.width) < 2)
                    if (id === 3) verify(a.x > face.width / 2)
                }
            }
        }
        face.customWallpaper = true
        compare(face.selectedWallpaper.toString(), face.wallpaper.toString())
        face.customWallpaper = false
        face.templateId = 0
        face.width = scene.width; face.height = scene.height
    }
    function test_daily_wallpaper_is_local_and_sunrise_only() {
        const daily = findChild(face,"login-daily")
        face.spotlightWallpaper = Qt.resolvedUrl("../../desktop/login-bloom.jpg")
        face.templateId = 3
        tryCompare(daily,"status",Image.Ready)
        verify(daily.visible)
        face.customWallpaper = true
        verify(!daily.visible)
        face.customWallpaper = false
        face.templateId = 2
        compare(daily.source.toString(),"")
        face.spotlightWallpaper = ""
        face.templateId = 0
    }

    function test_template_motion_switch() {
        const motion = findChild(face, "login-motion")
        face.templateId = 1
        verify(!motion.active)
        face.animated = true
        tryCompare(motion,"status",Loader.Ready)
        const player = motion.item
        compare(player.templateId,1)
        for (const id of [2,1,2]) {
            face.templateId = id
            verify(motion.item === player, "Keep the same player between live themes")
            tryCompare(player,"templateId",id)
        }
        face.customWallpaper = true
        verify(!motion.active)
        face.customWallpaper = false
        face.templateId = 3
        verify(!motion.active)
        face.templateId = 0
        face.animated = false
    }

    function test_power_confirmation() {
        const button = findChild(face,"login-shared-power")
        verify(button && button.enabled && button.visible)
        wait(50)
        mouseClick(button)
        const popup = findChild(face,"login-power-menu")
        tryVerify(() => popup.visible)
        const reboot = findChild(popup.contentItem,"login-power-reboot")
        verify(reboot)
        mouseClick(reboot)
        compare(requests.count,0)
        verify(reboot.text.indexOf("Confirm") === 0)
        mouseClick(reboot)
        tryCompare(requests,"count",1)
        compare(requests.signalArguments[0][0],"reboot")
        tryVerify(() => !popup.visible)
    }
}
}
