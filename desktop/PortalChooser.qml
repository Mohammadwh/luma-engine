pragma ComponentBehavior: Bound
import QtQuick

DesktopWindow {
    id: host
    objectName: "portal-chooser"
    readonly property var request: portalRequest.options
    property bool finished: false
    visible: false
    title: request.title || (request.save || request.saveMany ? "Save files" : request.foldersOnly ? "Select a folder" : "Choose files")
    iconName: "folder"
    minimumWidth: 360
    minimumHeight: 390
    width: Math.min(938, Math.max(minimumWidth, Screen.width - 54))
    height: Math.min(652, Math.max(minimumHeight, Screen.height - 110))

    // The request owns this window. Closing the caption, pressing Escape and
    // using Cancel all have the same result, including during an async scan.
    function cancel() {
        if (finished)
            return;
        finished = true;
        portalRequest.cancel();
    }
    onClosing: cancel()
    onVisibleChanged: if (visible && !finished && !picker.visible) picker.open()

    LumaPicker {
        id: picker
        request: host.request
        windowHeader: host.titleHeight
        multiple: !!request.multiple && !request.save && !request.saveMany
        foldersOnly: !!request.foldersOnly || !!request.saveMany
        currentFolder: request.currentFolder || home
        nameFilters: request.filters.map(filter => filter.name)
        acceptLabel: request.acceptLabel || (saving || request.saveMany ? "Save" : foldersOnly ? "Select" : "Open")
        onRejected: host.cancel()
        onAccepted: {
            if (host.finished)
                return;
            host.finished = true;
            portalRequest.accept(Array.from(selectedFiles), filterIndex, choiceValues(), readOnly);
        }
    }
}
