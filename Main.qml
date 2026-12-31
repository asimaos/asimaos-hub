pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as B
import Asima.Ui

B.ApplicationWindow {
    id: win
    width: 1280
    height: 820
    minimumWidth: 980
    minimumHeight: 640
    visible: true
    title: qsTr("Asima Hub")
    color: Theme.window
    font.family: Theme.fontFamily

    property string startPage: "updates"
    property string themeMode: "system"
    // The same pages on every computer (D75). Away from Asima OS (Windows, another Linux) it opens
    // on Download; on Asima OS on Updates.
    property string page: startPage === "updates" && !Backend.installed ? "get" : startPage

    readonly property var pages: [
        { key: "get", label: qsTr("Download"), icon: "download" },
        { key: "usb", label: qsTr("USB stick"), icon: "drive-removable-media-usb" },
        { key: "updates", label: qsTr("Updates"), icon: "system-software-update",
          badge: Backend.installedHere && Backend.latest.newer && !Backend.download.done ? qsTr("New") : "", badgeTone: "accent" },
        { key: "news", label: qsTr("What's new"), icon: "view-calendar" },
        { key: "sources", label: qsTr("Sources"), icon: "network-server" }
    ]

    function notify(message, tone) { toast.show(message, tone) }

    Component.onCompleted: Theme.mode = themeMode

    RowLayout {
        anchors.fill: parent
        spacing: 0

        Sidebar {
            Layout.fillHeight: true
            appName: qsTr("Asima Hub")
            appSubtitle: qsTr("Download, USB stick, updates")   // the footer shows whether the release server answers
            appIcon: "hub"
            pages: win.pages
            current: win.page
            onNavigate: key => win.page = key

            DButton {
                visible: Backend.hubUpdate.newer
                Layout.fillWidth: true
                variant: "primary"
                enabled: Backend.hubUpdate.state !== "downloading"
                text: Backend.hubUpdate.state === "downloading"
                      ? qsTr("Updating Asima Hub… %1 %").arg(Math.round(100 * (Backend.hubUpdate.received || 0)
                                                                         / Math.max(1, Backend.hubUpdate.total || 1)))
                      : Backend.hubUpdate.state === "ready"
                        ? qsTr("Asima Hub %1 downloaded — show it").arg(Backend.hubUpdate.version || "")
                        : qsTr("Update Asima Hub to %1").arg(Backend.hubUpdate.version || "")
                onClicked: Backend.updateHub()
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: footer.implicitHeight + 24
                radius: Theme.radiusL - 2
                color: Theme.surface
                border.width: 1
                border.color: Theme.border
                RowLayout {
                    id: footer
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 10
                    StatusGlyph {
                        tone: Backend.feedState === "ok" ? "ok" : Backend.feedState === "loading" ? "info" : "warn"
                        size: 22
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        UiText {
                            text: Backend.feedState === "ok" ? qsTr("Connected")
                                  : Backend.feedState === "loading" ? qsTr("Connecting…")
                                  : Backend.feedState === "unset" ? qsTr("No release server") : qsTr("Offline")
                            variant: "small"
                            font.weight: Font.DemiBold
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }
                        UiText {
                            text: Backend.installed ? qsTr("This computer: %1 %2").arg(Backend.product === "asimaos-lts" ? "Asima OS Cosmic" : "Asima OS").arg(Backend.installed)
                                                    : qsTr("Not running on Asima OS")
                            variant: "caption"
                            tone: "muted"
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Loader {
                id: pageLoader
                anchors.fill: parent
                sourceComponent: win.page === "news" ? newsPage : win.page === "about" ? aboutPage
                               : win.page === "sources" ? sourcesPage : win.page === "get" ? getPage
                               : win.page === "usb" ? usbPage : updatesPage
                onLoaded: enter.restart()
            }
            ParallelAnimation {
                id: enter
                NumberAnimation { target: pageLoader.item; property: "opacity"; from: 0; to: 1; duration: Theme.normal; easing.type: Easing.OutCubic }
                NumberAnimation { target: pageLoader.item; property: "y"; from: 10; to: 0; duration: Theme.slow; easing.type: Easing.OutCubic }
            }
        }
    }

    Component { id: updatesPage; UpdatesPage {} }
    Component { id: newsPage; NewsPage {} }
    Component { id: sourcesPage; SourcesPage {} }
    Component { id: getPage; GetPage { onNavigate: key => win.page = key } }
    Component { id: usbPage; UsbPage { onNavigate: key => win.page = key } }
    Component { id: aboutPage; AboutPage { appName: qsTr("Asima Hub"); appIcon: "hub"; summary: qsTr("Download Asima OS, write it to a USB stick, and get its updates, on any computer.") } }

    Toast { id: toast }

    Connections {
        target: Backend
        function onToast(message, tone) { toast.show(message, tone) }
    }
}
