pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import Asima.Ui

// The USB stick (D39, D75): an ISO of either edition, downloaded here or chosen from the computer
// (written only when its SHA-256 matches the signed list), onto a stick the person picks. The
// installer on the stick chooses the disk; nothing here touches a disk except the stick.
DPage {
    id: page
    title: qsTr("USB stick")
    subtitle: qsTr("Write an Asima OS ISO to a USB stick, then start the computer you want to install it on from that stick.")

    signal navigate(string key)

    readonly property bool busy: Writer.state === "writing" || Writer.state === "verifying"
    readonly property bool checking: Backend.isoCheck.state === "checking"
    // The ISO chosen: the one picked here (or chosen from the computer, once it is checked);
    // else the edition shown elsewhere in the Hub; else the first ready one.
    property string chosenIso: ""
    readonly property var iso: Backend.isoFiles.find(f => f.file === page.chosenIso)
                               || Backend.isoFiles.find(f => f.edition === Backend.edition)
                               || Backend.isoFiles[0] || ({})
    // The stick being written stays chosen; only a listed stick that holds the ISO can be written.
    property string chosen: Writer.target
    readonly property bool chosenFits: Writer.drives.some(s => s.id === page.chosen && !page.tooSmall(s))
    function tooSmall(stick) { return page.iso.size > 0 && stick.size < page.iso.size }

    // ── 1. The ISO ───────────────────────────────────────────────────────────
    Card {
        Layout.fillWidth: true
        title: qsTr("1. Choose the ISO")
        subtitle: Backend.isoFiles.length > 0 ? qsTr("Each one has been checked against the release server's signed list.")
                                              : qsTr("Download one on the Download page, or choose an ISO you already have.")
        icon: "media-optical"
        tone: Backend.isoFiles.length > 0 ? "ok" : "info"
        actions: [ DButton {
            text: qsTr("Choose an ISO file…")
            variant: "ghost"
            iconName: "document-open"
            enabled: !page.busy && !page.checking && Backend.feedState === "ok"
            onClicked: isoDialog.open()
        } ]
        Repeater {
            model: Backend.isoFiles
            delegate: SelectCard {
                required property var modelData
                Layout.fillWidth: true
                iconName: "media-optical"
                title: modelData.name
                subtitle: modelData.detail
                detail: Theme.bytes(modelData.size)
                selected: page.iso.file === modelData.file
                enabled: !page.busy
                onToggled: page.chosenIso = modelData.file
            }
        }
        ColumnLayout {
            visible: page.checking || Backend.isoCheck.state === "error"
            Layout.fillWidth: true
            spacing: 8
            DProgressBar {
                visible: page.checking
                Layout.fillWidth: true
                value: Backend.isoCheck.progress || 0
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                UiText {
                    Layout.fillWidth: true
                    text: Backend.isoCheck.message || ""
                    color: Backend.isoCheck.state === "error" ? Theme.error : Theme.textMuted
                    wrapMode: Text.WordWrap
                }
                DButton {
                    visible: page.checking
                    text: qsTr("Stop")
                    variant: "secondary"
                    iconName: "process-stop"
                    onClicked: Backend.cancelIsoCheck()
                }
            }
        }
        DButton {
            visible: Backend.isoFiles.length === 0 && !page.checking
            text: qsTr("Go to Download")
            variant: "secondary"
            iconName: "download"
            onClicked: page.navigate("get")
        }
        FileDialog {
            id: isoDialog
            title: qsTr("An Asima OS ISO")
            nameFilters: [qsTr("ISO files (*.iso)")]
            onAccepted: {
                // Its path, as the check will list it: chosen here once the check accepts it.
                page.chosenIso = decodeURIComponent(selectedFile.toString().replace(/^file:\/\//, ""))
                Backend.chooseIso(selectedFile)
            }
        }
    }

    // ── 2. The USB stick ─────────────────────────────────────────────────────
    Card {
        Layout.fillWidth: true
        title: qsTr("2. Choose the USB stick")
        subtitle: qsTr("The whole stick is erased. Use one of at least 8 GB with nothing on it that you need.")
        icon: "drive-removable-media-usb"
        tone: Writer.state === "done" ? "ok" : Writer.state === "error" ? "error" : "info"
        actions: [ DButton {
            text: qsTr("Look again")
            variant: "ghost"
            iconName: "view-refresh"
            enabled: !page.busy
            onClicked: Writer.refreshDrives()
        } ]

        UiText {
            visible: Writer.drives.length === 0
            Layout.fillWidth: true
            text: qsTr("No USB stick found. Plug one in, then press \"Look again\".")
            tone: "muted"
            wrapMode: Text.WordWrap
        }
        Repeater {
            model: Writer.drives
            delegate: SelectCard {
                required property var modelData
                Layout.fillWidth: true
                iconName: "drive-removable-media-usb"
                title: modelData.name
                subtitle: modelData.detail
                selected: page.chosen === modelData.id
                enabled: !page.busy
                disabledLabel: page.tooSmall(modelData) ? qsTr("Too small") : ""
                disabledReason: page.tooSmall(modelData) ? qsTr("This ISO needs a bigger stick.") : ""
                onToggled: page.chosen = modelData.id
            }
        }
    }

    // ── 3. Writing ───────────────────────────────────────────────────────────
    Card {
        Layout.fillWidth: true
        title: qsTr("3. Write and check")
        subtitle: page.iso.name ? qsTr("%1 is written to the stick, then read back and compared with the signed list's checksum.").arg(page.iso.name)
                                : qsTr("Choose an ISO and a stick first.")
        icon: "media-flash"
        tone: Writer.state === "done" ? "ok" : Writer.state === "error" ? "error" : "info"
        DProgressBar {
            visible: page.busy
            Layout.fillWidth: true
            value: Writer.progress
        }
        UiText {
            visible: !!Writer.message
            Layout.fillWidth: true
            text: Writer.message
            color: Writer.state === "error" ? Theme.error : Writer.state === "done" ? Theme.ok : Theme.textMuted
            wrapMode: Text.WordWrap
        }
        RowLayout {
            spacing: 10
            DButton {
                text: qsTr("Write to the stick")
                variant: "danger"
                iconName: "media-flash"
                enabled: page.chosenFits && !!page.iso.file && !page.busy && !page.checking
                onClicked: confirm.ask({
                    title: qsTr("Erase this stick?"),
                    text: qsTr("Everything on it is deleted, then %1 is written to it and checked. Type ERASE to go on.").arg(page.iso.name),
                    tone: "error",
                    icon: "edit-delete-shred",
                    confirmText: qsTr("Erase and write"),
                    requiredWord: "ERASE"
                }, () => {
                    page.chosenIso = page.iso.file
                    Writer.write(page.chosen, page.iso.file, page.iso.sha256)
                })
            }
            DButton {
                visible: page.busy
                text: qsTr("Stop")
                variant: "secondary"
                iconName: "process-stop"
                onClicked: Writer.cancel()
            }
        }
    }

    InfoBanner {
        Layout.fillWidth: true
        tone: "info"
        title: qsTr("Installing from the stick")
        text: qsTr("Start the computer from the stick (often F12, F11, F8 or Esc right after switching it on opens the start menu) and choose \"Install Asima OS\". The installer asks which disk to use and erases only that one: back up first, or install on a second disk to keep what is on the first.")
    }

    ConfirmDialog { id: confirm }
}
