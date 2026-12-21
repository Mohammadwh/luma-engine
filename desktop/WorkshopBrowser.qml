pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtWebEngine

Item {
    id: page
    required property var hub
    signal back()
    readonly property string startPage: "https://steamcommunity.com/workshop/browse/?appid=431960"
    readonly property bool compact: width < Theme.px(690)
    readonly property string selectedId: itemId(itemField.text)
    property bool failed: false
    property string notice: ""

    // Only numeric identifiers ever cross the boundary to the download helper.
    function numberParam(url, key) {
        const parts = url.split("#")[0].split("?")
        if (parts.length !== 2) return ""
        const fields = parts[1].split("&").filter(field => field.startsWith(key + "="))
        if (fields.length !== 1) return ""
        const value = fields[0].slice(key.length + 1)
        return /^[1-9][0-9]{0,19}$/.test(value) ? value : ""
    }
    function itemId(value) {
        const link = String(value).trim()
        if (/^[1-9][0-9]{0,19}$/.test(link)) return link
        if (!/^https:\/\/steamcommunity\.com\/sharedfiles\/filedetails\/?\?/.test(link)) return ""
        return numberParam(link, "id")
    }
    function allowed(value) {
        const link = String(value)
        if (!link.startsWith("https://steamcommunity.com/")) return false
        if (itemId(link)) return true
        const path = link.split(/[?#]/)[0].slice("https://steamcommunity.com".length)
        return /^\/app\/431960\/workshop\/?$/.test(path)
            || (/^\/workshop\/browse\/?$/.test(path) && numberParam(link, "appid") === "431960")
    }
    function download() {
        if (selectedId && !hub.busy) {
            notice = ""
            hub.downloadWorkshop(selectedId)
        }
    }
    function rejectDialog(request) {
        request.accepted = true
        request.dialogReject()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            QuickButton {
                objectName: "workshop-back"
                text: "Library"; framed: true
                onClicked: { page.hub.cancel(); page.back() }
            }
            QuickButton {
                text: "Back"; glyph: "arrow-left"
                enabled: browser.canGoBack && !page.hub.busy
                onClicked: browser.goBack()
            }
            QuickButton {
                text: "Forward"; glyph: "arrow-right"
                enabled: browser.canGoForward && !page.hub.busy
                visible: !page.compact
                onClicked: browser.goForward()
            }
            QuickButton {
                objectName: "workshop-refresh"
                text: "Refresh"; glyph: "refresh-cw"
                enabled: !page.hub.busy
                onClicked: browser.reload()
            }
            QuickLabel {
                Layout.fillWidth: true
                Layout.leftMargin: 6
                text: page.compact ? "Steam Workshop" : "Wallpaper Engine   ·   Steam Workshop"
                font.weight: Font.DemiBold
            }
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: Theme.panel
            radius: Theme.radius
            border.color: Theme.line
            WebEngineView {
                id: browser
                objectName: "workshop-web"
                anchors.fill: parent; anchors.margins: 1
                profile: wallpaperWeb.workshop
                url: page.startPage
                audioMuted: true
                backgroundColor: Theme.panel
                enabled: !page.hub.busy
                zoomFactor: page.compact ? 0.8 : 1
                settings.errorPageEnabled: false
                settings.unknownUrlSchemePolicy: WebEngineSettings.DisallowUnknownUrlSchemes
                settings.localContentCanAccessFileUrls: false
                settings.localContentCanAccessRemoteUrls: false
                settings.javascriptCanOpenWindows: false
                settings.javascriptCanAccessClipboard: false
                settings.javascriptCanPaste: false
                settings.navigateOnDropEnabled: false
                settings.fullScreenSupportEnabled: false
                settings.screenCaptureEnabled: false
                settings.pdfViewerEnabled: false
                settings.dnsPrefetchEnabled: false
                onNavigationRequested: request => {
                    if (!request.isMainFrame || !page.allowed(request.url)) {
                        request.reject()
                        if (request.isMainFrame) page.notice = "Only public Workshop pages open here."
                    }
                }
                onNewWindowRequested: request => {
                    if (request.userInitiated && page.allowed(request.requestedUrl))
                        browser.url = request.requestedUrl
                }
                onContextMenuRequested: request => request.accepted = true
                onFileDialogRequested: request => page.rejectDialog(request)
                onAuthenticationDialogRequested: request => page.rejectDialog(request)
                onJavaScriptDialogRequested: request => page.rejectDialog(request)
                onColorDialogRequested: request => page.rejectDialog(request)
                onPermissionRequested: permission => permission.deny()
                onWebAuthUxRequested: request => request.cancel()
                onFileSystemAccessRequested: request => request.reject()
                onRegisterProtocolHandlerRequested: request => request.reject()
                onFullScreenRequested: request => request.reject()
                onLoadingChanged: info => {
                    if (info.status === WebEngineLoadingInfo.LoadStartedStatus) {
                        page.failed = false
                        page.notice = ""
                    } else if (info.status === WebEngineLoadingInfo.LoadFailedStatus) {
                        page.failed = true
                    }
                }
                onRenderProcessTerminated: page.failed = true
                onUrlChanged: {
                    if (!itemField || !page.allowed(url)) return
                    page.notice = ""
                    itemField.text = page.itemId(url)
                    if (page.hub.error && !page.hub.busy) page.hub.cancel()
                }
            }
            Rectangle {
                height: 3; color: Theme.tint
                width: parent.width * browser.loadProgress / 100
                visible: browser.loading
            }
            Rectangle {
                anchors.fill: parent; anchors.margins: 1
                visible: page.failed
                radius: Theme.radius; color: Theme.panel
                Column {
                    anchors.centerIn: parent
                    width: parent.width - 32
                    spacing: 12
                    QuickLabel {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: "Couldn’t load the Workshop. Check your connection or paste an item link below."
                        wrapMode: Text.Wrap
                    }
                    QuickButton {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "Try again"; framed: true
                        onClicked: {
                            if (page.allowed(browser.url)) browser.reload()
                            else browser.url = page.startPage
                        }
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            TextField {
                id: itemField
                objectName: "workshop-id"
                Layout.fillWidth: true
                Layout.minimumWidth: 90
                implicitHeight: 38
                enabled: !page.hub.busy
                placeholderText: "Workshop link or item ID"
                Accessible.name: placeholderText
                maximumLength: 2048
                selectByMouse: true
                leftPadding: 12; rightPadding: 12
                color: Theme.text; placeholderTextColor: Theme.muted
                font.family: Theme.fontFamily; font.pixelSize: Theme.px(14)
                background: Rectangle {
                    color: Theme.panel; radius: Theme.radius
                    border.color: itemField.activeFocus ? Theme.tint : Theme.line
                }
                onAccepted: page.download()
                onTextEdited: {
                    page.notice = ""
                    if (page.hub.error) page.hub.cancel()
                }
            }
            QuickButton {
                objectName: "workshop-download"
                primary: !page.hub.busy; framed: page.hub.busy
                enabled: page.hub.busy || !!page.selectedId
                implicitHeight: 38
                text: page.hub.busy ? "Cancel" : page.compact ? "Download" : "Download original"
                onClicked: page.hub.busy ? page.hub.cancel() : page.download()
            }
        }
        QuickLabel {
            Layout.fillWidth: true
            font.pixelSize: Theme.px(13)
            wrapMode: Text.Wrap
            color: page.hub.error ? "#ffb195" : Theme.muted
            text: page.hub.error || page.hub.message || page.notice
                || (itemField.text.trim() && !page.selectedId ? "Enter a numeric ID or a Steam Workshop item link."
                    : "Direct downloads require a public original file from Steam. Supported formats include MP4, WebM, PKG and HTML.")
        }
    }
}
