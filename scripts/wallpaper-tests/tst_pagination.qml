import QtQuick
import QtTest
import "../../desktop" as Desktop

TestCase {
    id: test
    name: "WallpaperPagination"
    when: windowShown
    QtObject {
        id: steamMock
        property var items: [{name:"Steam sample", author:"Artist", steamId:"123", url:"file:///steam.mp4", thumb:"", live:true}]
        property bool busy: false
        property string message: ""
        property url folder: ""
        property bool clientInstalled: true
        property bool knownAccount: true
        function refresh() {}
    }
    QtObject {
        id: hubMock
        property var steam: steamMock
        property var interactive: [{name:"Web sample", url:"file:///sample.html", thumb:"", web:true}]
        property var items: []
        property var current: ({})
        property var collections: ["Saved"]
        property int revision: 0
        property bool busy: false
        property bool more: true
        property string message: ""
        property string error: ""
        property int pages: 0
        signal catalogChanged()
        signal downloaded()
        signal savedNow()
        signal applied()
        function entries(album) { return [] }
        function bookmarked(url) { return false }
        function cancel() { busy=false; error="" }
        function search(term, next) {
            if (next) { if (busy) throw Error("duplicate request"); pages++; busy=true; error=""; return }
            pages=0; busy=false; error=""; more=true; items=[]; catalogChanged()
            appendPage(24,true)
        }
        function appendPage(n, hasNext) {
            const rows = items.slice()
            for (let i=0;i<n;i++) rows.push({name:"Wallpaper "+(rows.length),url:"https://example.test/"+rows.length,thumb:"",live:true})
            items=rows; more=hasNext; catalogChanged(); busy=false
        }
    }
    QtObject {
        id: inboxMock
        property var items: [{name:"Local photo", url:"file:///photo.jpg",thumb:""}]
        property bool watching: false
        signal arrived(url file)
        function refresh() {}
        function stop() {}
    }
    property var wallHub: hubMock
    property var photoInbox: inboxMock
    Component { id: appComponent; Desktop.WallpaperApp {} }
    function test_pagination() {
        const app = createTemporaryObject(appComponent, test)
        verify(app !== null)
        // A previous run may have saved Steam as the last provider.
        app.switchSource("lively")
        const grid = findChild(app, "wall-grid")
        verify(grid !== null)
        tryCompare(grid, "count", 24)
        tryVerify(() => grid.itemAtIndex(0) !== null)
        compare(grid.itemAtIndex(0).text, "Wallpaper 0")
        wait(250)
        compare(hubMock.pages,0)
        grid.contentY = grid.originY + grid.contentHeight - grid.height - grid.cellHeight/2
        verify(!grid.atYEnd)
        tryCompare(hubMock,"pages",1)
        verify(hubMock.busy)
        const y = grid.contentY
        verify(y > 0)
        const last = grid.itemAtIndex(23)
        verify(last !== null)
        hubMock.appendPage(24,true)
        tryCompare(grid,"count",48)
        wait(300)
        compare(grid.contentY,y)
        compare(grid.itemAtIndex(23),last)
        compare(hubMock.pages,1)
        grid.positionViewAtEnd()
        tryCompare(hubMock,"pages",2)
        hubMock.error="Offline"
        hubMock.busy=false
        wait(400)
        compare(hubMock.pages,2)
        const retry = findChild(app, "wall-retry-page")
        verify(retry.visible)
        retry.clicked()
        tryCompare(hubMock,"pages",3)
        hubMock.appendPage(24,false)
        tryCompare(grid,"count",72)
        grid.positionViewAtEnd()
        wait(350)
        compare(hubMock.pages,3)
        app.changeTab(1)
        tryCompare(grid,"count",1)
        tryVerify(() => grid.itemAtIndex(0) !== null)
        compare(grid.itemAtIndex(0).text,"Local photo")
        app.changeTab(0)
        tryCompare(grid,"count",72)
        app.switchSource("steam")
        tryCompare(grid,"count",1)
        tryVerify(() => grid.itemAtIndex(0) !== null)
        compare(grid.itemAtIndex(0).text,"Steam sample")
        app.switchSource("web")
        tryCompare(grid,"count",1)
        tryVerify(() => grid.itemAtIndex(0) !== null)
        compare(grid.itemAtIndex(0).text,"Web sample")
        app.switchSource("lively")
        tryCompare(grid,"count",72)
        app.search()
        tryCompare(grid,"count",24)
        wait(250)
        compare(grid.contentY,grid.originY)
        compare(hubMock.pages,0)
        grid.positionViewAtEnd()
        tryCompare(hubMock,"pages",1)
        app.cancelLoading()
        wait(400)
        compare(hubMock.pages,1)
        verify(!hubMock.busy)
        app.switchSource("steam")
        const browser = findChild(app, "wall-public-workshop")
        const external = findChild(app, "wall-source-site")
        for (const w of [1080, 530]) {
            app.width = w
            tryCompare(app, "compact", w === 530)
            tryVerify(() => browser.visible && external.visible && browser.width > 0)
            verify(browser.mapToItem(app.contentItem,0,0).x >= 0)
            verify(external.mapToItem(app.contentItem,external.width,0).x <= app.width)
            compare(browser.glyph, app.compact ? "globe" : "")
        }
        steamMock.knownAccount = false
        tryCompare(browser,"visible",false)
        compare(external.text,"Browse Workshop")
        steamMock.knownAccount = true
        app.close()
    }
}
