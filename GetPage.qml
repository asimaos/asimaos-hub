pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Asima.Ui

// Download Asima OS (D39, D75): either edition's ISO, on any computer, after a look at what this PC
// gets. The USB stick is the next page; nothing here touches a disk.
DPage {
    id: page
    title: qsTr("Download")
    subtitle: qsTr("Choose an edition, see what this PC gets, and download the ISO to install it from.")

    signal navigate(string key)

    readonly property var iso: Backend.latest.iso || ({})
    readonly property var d: Backend.isoDownload

    // ── 1. The edition ───────────────────────────────────────────────────────
    Card {
        Layout.fillWidth: true
        title: qsTr("1. Choose an edition")
        subtitle: qsTr("Both are the same system underneath: the same apps, the same safe updates, the same protection. They differ in the desktop and in how fast they change.")
        icon: "preferences-desktop"
        spacing: 10
        Repeater {
            model: Backend.editions
            delegate: SelectCard {
                required property var modelData
                Layout.fillWidth: true
                iconName: modelData.id === "asimaos-lts" ? "preferences-desktop-theme-global" : "start-here-kde-plasma"
                title: modelData.name
                subtitle: modelData.summary
                detail: modelData.version ? qsTr("Newest version: %1").arg(modelData.version)
                                          : Backend.feedState === "ok" ? qsTr("Not published yet") : ""
                selected: Backend.edition === modelData.id
                enabled: !page.d.active
                onToggled: Backend.edition = modelData.id
            }
        }
    }

    // ── 2. This PC ───────────────────────────────────────────────────────────
    Card {
        Layout.fillWidth: true
        title: qsTr("2. What you'll get on this PC")
        subtitle: Backend.pcSummary
        icon: "computer"
        tone: Backend.pcCheck.some(i => i.blocks) ? "warn" : "ok"
        spacing: 0
        Repeater {
            model: Backend.pcCheck
            delegate: ListRow {
                required property var modelData
                required property int index
                Layout.fillWidth: true
                title: modelData.title
                subtitle: modelData.detail
                value: modelData.value
                tone: modelData.tone
                separator: index < Backend.pcCheck.length - 1
            }
        }
    }

    // ── 3. The ISO ───────────────────────────────────────────────────────────
    Card {
        Layout.fillWidth: true
        title: qsTr("3. Download %1").arg(Backend.latest.name || qsTr("Asima OS"))
        subtitle: page.iso.url ? qsTr("Version %1 · %2 · checked against the release server's signed list")
                                     .arg(Backend.latest.version).arg(Theme.bytes(page.iso.size))
               : Backend.feedState === "ok" ? qsTr("No ISO of this edition on the release server yet. It appears here once one is published.")
               : Backend.feedState === "loading" ? qsTr("Asking the release server…")
               : qsTr("The release server can't be reached right now.")
        icon: "download"
        tone: page.d.done ? "ok" : "info"
        ColumnLayout {
            visible: !!page.iso.url
            Layout.fillWidth: true
            spacing: 10
            DProgressBar {
                visible: !!page.d.active
                Layout.fillWidth: true
                value: page.d.total > 0 ? page.d.received / page.d.total : 0
            }
            UiText {
                visible: !!page.d.active
                text: qsTr("%1 of %2").arg(Theme.bytes(page.d.received)).arg(Theme.bytes(page.d.total))
                tone: "muted"
            }
            UiText {
                visible: !!page.d.error
                Layout.fillWidth: true
                text: page.d.error || ""
                color: Theme.error
                wrapMode: Text.WordWrap
            }
            RowLayout {
                spacing: 10
                DButton {
                    visible: !page.d.done && !page.d.active
                    text: page.d.received > 0 ? qsTr("Continue the download") : qsTr("Download the ISO")
                    variant: "primary"
                    iconName: "download"
                    onClicked: Backend.downloadIso()
                }
                DButton {
                    visible: !!page.d.active
                    text: qsTr("Pause")
                    variant: "secondary"
                    iconName: "media-playback-pause"
                    onClicked: Backend.cancelDownload()
                }
                DButton {
                    visible: !!page.d.done
                    text: qsTr("Write it to a USB stick")
                    variant: "primary"
                    iconName: "drive-removable-media-usb"
                    onClicked: page.navigate("usb")
                }
                DButton {
                    visible: !!page.d.done
                    text: qsTr("Show the file")
                    variant: "ghost"
                    iconName: "folder-open"
                    onClicked: Backend.showDownload("iso")
                }
                UiText {
                    visible: !!page.d.done
                    text: qsTr("Downloaded and checked")
                    color: Theme.ok
                }
            }
        }
    }

    InfoBanner {
        Layout.fillWidth: true
        tone: "info"
        title: qsTr("Already have the ISO?")
        text: qsTr("An ISO from the website or a mirror can go on a USB stick too: choose it on the USB stick page. Asima Hub checks it against the signed list first.")
    }
}
