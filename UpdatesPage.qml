import QtQuick
import QtQuick.Layouts
import Asima.Ui

// Updates (D75): the newest update file of either edition, on any computer. On a computer running
// that edition, Asima Updater installs it; for another computer (one without internet, say) the
// file goes there on a USB stick and is opened in its Asima Updater, which checks it first.
DPage {
    id: page
    title: qsTr("Updates")
    subtitle: Backend.installedHere ? qsTr("Download new versions of Asima OS. Asima Updater checks and installs them.")
                                    : qsTr("Download an update file for a computer with Asima OS, to carry there on a USB stick.")

    readonly property var l: Backend.latest
    readonly property var d: Backend.download
    readonly property string name: page.l.name || (Backend.edition === "asimaos-lts" ? "Asima OS Cosmic LTS" : "Asima OS")

    headerActions: [
        EditionSwitch {},
        DButton {
            visible: Backend.configured
            text: qsTr("Check again")
            variant: "ghost"
            iconName: "view-refresh"
            enabled: Backend.feedState !== "loading"
            onClicked: Backend.refresh()
        }
    ]

    InfoBanner {
        visible: Backend.feedState === "unset"
        Layout.fillWidth: true
        tone: "warn"
        title: qsTr("No release server")
        text: qsTr("This copy of Asima Hub was built without the address of a release server. Get Asima Hub from the Asima OS website.")
    }
    InfoBanner {
        visible: Backend.feedState === "error"
        Layout.fillWidth: true
        tone: "error"
        title: qsTr("Can't check for updates")
        text: Backend.feedError
    }
    InfoBanner {
        visible: Backend.feedState === "ok" && !page.l.version
        Layout.fillWidth: true
        tone: "info"
        title: qsTr("No version of %1 on the release server yet").arg(page.name)
        text: qsTr("When one is published, it appears here. The news are on the What's new page.")
    }

    Card {
        visible: !!page.l.version
        Layout.fillWidth: true
        padding: 24
        RowLayout {
            Layout.fillWidth: true
            spacing: 20
            IconTile { name: page.l.newer ? "download" : "checkmark"; tone: page.l.newer ? "accent" : "ok"; size: 64 }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                RowLayout {
                    spacing: 10
                    UiText {
                        text: !Backend.installedHere ? qsTr("%1 %2").arg(page.name).arg(page.l.version)
                              : page.l.newer ? qsTr("%1 %2 is available").arg(page.name).arg(page.l.version)
                              : qsTr("%1 is up to date").arg(page.name)
                        variant: "title"
                    }
                    StatusPill {
                        visible: !!page.l.newer && !!page.l.test
                        text: qsTr("Test version")
                        tone: "warn"
                    }
                }
                UiText {
                    Layout.fillWidth: true
                    text: !Backend.installedHere ? qsTr("The newest version · released %1 · %2 to download").arg(page.l.date).arg(Theme.bytes(page.l.size))
                          : page.l.newer ? qsTr("Released %1 · %2 to download · you have %3").arg(page.l.date).arg(Theme.bytes(page.l.size)).arg(Backend.installed || qsTr("an unknown version"))
                          : qsTr("You have %1, the newest version.").arg(Backend.installed)
                    tone: "muted"
                    wrapMode: Text.WordWrap
                }
            }
        }

        ColumnLayout {
            visible: !!page.l.newer
            Layout.fillWidth: true
            Layout.topMargin: 8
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
                    text: page.d.received > 0 ? qsTr("Continue the download") : qsTr("Download")
                    variant: "primary"
                    iconName: "download"
                    onClicked: Backend.downloadLatest()
                }
                DButton {
                    visible: !!page.d.active
                    text: qsTr("Pause")
                    variant: "secondary"
                    iconName: "media-playback-pause"
                    onClicked: Backend.cancelDownload()
                }
                DButton {
                    visible: !!page.d.done && Backend.installedHere
                    text: qsTr("Open in Asima Updater")
                    variant: "primary"
                    iconName: "run-install"
                    onClicked: Backend.openInUpdater()
                }
                DButton {
                    visible: !!page.d.done
                    text: qsTr("Show the file")
                    variant: Backend.installedHere ? "ghost" : "primary"
                    iconName: "folder-open"
                    onClicked: Backend.showDownload("update")
                }
                UiText {
                    visible: !!page.d.done
                    Layout.fillWidth: true
                    text: Backend.installedHere ? qsTr("Downloaded and checked. Asima Updater installs it after checking its signature.")
                                                : qsTr("Downloaded and checked.")
                    color: Theme.ok
                    wrapMode: Text.WordWrap
                }
            }
        }
    }

    Card {
        visible: !Backend.installedHere && !!page.l.version
        Layout.fillWidth: true
        title: qsTr("Updating another computer")
        subtitle: qsTr("For an %1 computer that can't go online, or to save its download.").arg(page.name)
        icon: "drive-removable-media-usb"
        tone: "info"
        spacing: 6
        Repeater {
            model: [qsTr("Download the update file here and copy it to a USB stick."),
                    qsTr("On the %1 computer, open the file from the stick: Asima Updater opens it.").arg(page.name),
                    qsTr("Asima Updater checks the file's signature and edition, then installs it next to the version running now. The computer starts the new version at its next start, and keeps the old one in the start menu.")]
            delegate: UiText {
                required property string modelData
                required property int index
                Layout.fillWidth: true
                text: (index + 1) + ".  " + modelData
                wrapMode: Text.WordWrap
            }
        }
    }

    Card {
        visible: !!page.l.newer && (page.l.notes || []).length > 0
        Layout.fillWidth: true
        title: qsTr("What's new in %1").arg(page.l.version || "")
        icon: "view-calendar"
        tone: "info"
        spacing: 6
        Repeater {
            model: page.l.notes || []
            delegate: UiText {
                required property var modelData
                Layout.fillWidth: true
                text: "•  " + modelData
                wrapMode: Text.WordWrap
            }
        }
    }

    Card {
        visible: Backend.configured
        Layout.fillWidth: true
        title: qsTr("Test versions")
        subtitle: qsTr("Also offer beta versions, before they become stable. They help find problems, and may have some.")
        icon: "applications-science"
        actions: [
            DSwitch {
                checked: Backend.testVersions
                enabled: !page.d.active
                onToggled: Backend.testVersions = checked
                Accessible.name: qsTr("Test versions")
            }
        ]
    }

    InfoBanner {
        Layout.fillWidth: true
        tone: "info"
        title: qsTr("Safe to download")
        text: qsTr("Each download is checked against the release server's checksum, and Asima Updater checks the release signature and edition before it installs anything. A cut-off download continues where it stopped.")
    }
}
