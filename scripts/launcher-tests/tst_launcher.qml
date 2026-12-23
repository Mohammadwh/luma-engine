import QtQuick
import QtTest
import "../../desktop" as Desktop

Item {
    width: 618
    height: 565
    QtObject {
        id: catalog
        property string userName: "Tester"
        property string popup: "launcher"
        property bool runMode: false
        property var apps: []
        property var tasks: []
        property int refreshes: 0
        function refreshApps() { ++refreshes }
        function taskPinned(id) { return false }
    }
    Desktop.Launcher {
        id: start
        anchors.fill: parent
        property var desk: catalog
    }
    TestCase {
        name: "LauncherRefresh"
        when: windowShown
        readonly property var a: ({id:"app:a", name:"Example A"})
        readonly property var b: ({id:"app:b", name:"Example B"})
        readonly property var c: ({id:"app:c", name:"Example C"})
        function init() {
            catalog.apps = [b, c];
            catalog.refreshes = 0;
            start.customPins = ["app:c", "app:b"];
            start.showPage("start");
        }
        function test_refresh_preserves_filter() {
            const field = findChild(start, "launcher-filter");
            const button = findChild(start, "launcher-refresh");
            verify(button.visible && button.enabled);
            start.showPage("all");
            field.text = "Example";
            mouseClick(button);
            compare(catalog.refreshes, 1);
            verify(field.activeFocus);
            keyClick(Qt.Key_F5);
            tryCompare(catalog, "refreshes", 2);
            compare(start.page, "all");
            compare(field.text, "Example");
        }
        function test_live_search() {
            findChild(start, "launcher-filter").text = "example";
            const list = findChild(start, "launcher-list");
            tryCompare(list, "count", 2);
            keyClick(Qt.Key_Down);
            compare(start.shown[start.current].id, c.id);
            catalog.apps = [a, b, c];
            tryCompare(list, "count", 3);
            compare(start.current, 2);
            compare(start.shown[start.current].id, c.id);
            start.openMenu(c, start);
            catalog.apps = [a, b, {id:c.id, name:"Example Changed"}];
            compare(start.menuApp.name, "Example Changed");
            catalog.apps = [a, b];
            compare(start.menu, "");
            compare(start.shown[start.current].id, b.id);
            catalog.apps = [];
            tryCompare(list, "count", 0);
            compare(start.current, 0);
            verify(!start.navigating);
            catalog.apps = [c];
            tryCompare(list, "count", 1);
            compare(start.shown[start.current].id, c.id);
        }
        function test_live_pins() {
            const pins = findChild(start, "launcher-grid");
            tryCompare(pins, "count", 2);
            catalog.apps = [a, b];
            tryCompare(pins, "count", 1);
            compare(start.pinned[0].id, b.id);
            catalog.apps = [b, c];
            tryCompare(pins, "count", 2);
            compare(start.pinned[0].id, c.id);
            compare(start.pinned[1].id, b.id);
        }
    }
}
