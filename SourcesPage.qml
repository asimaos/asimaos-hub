pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Asima.Ui

// Where Asima Hub goes online (Stable 1.12). Services move and close over the years: the person
// can add sources of their own (and switch off or remove those); this version's own address stays,
// and only an update of the Hub changes it. The feed and the downloads are signed and checked, so a
// mirror can't change what you get.
DPage {
    id: page
    title: qsTr("Sources")
    subtitle: qsTr("Where Asima Hub gets the news, the versions and the downloads. Everything is checked against Asima OS's signature, whichever source sends it.")

    Card {
        Layout.fillWidth: true
        title: qsTr("Release information")
        subtitle: qsTr("This version's address first, then yours, until one answers.")
        icon: "network-server"
        spacing: 0
        Repeater {
            model: Backend.feedSources
            delegate: ListRow {
                id: feed
                required property var modelData
                required property int index
                Layout.fillWidth: true
                title: modelData.url
                subtitle: modelData.builtin ? qsTr("Built into this version") : qsTr("Added by you")
                DButton {
                    visible: !feed.modelData.builtin
                    text: qsTr("Remove")
                    variant: "ghost"
                    onClicked: Backend.removeFeedSource(feed.modelData.url)
                }
                StatusPill { visible: !!feed.modelData.builtin; text: qsTr("Comes with Asima Hub"); tone: "neutral" }
                DSwitch {
                    visible: !feed.modelData.builtin
                    checked: !!feed.modelData.enabled
                    onToggled: Backend.setFeedSourceEnabled(feed.modelData.url, checked)
                    Accessible.name: feed.modelData.url
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 10
            spacing: 10
            DTextField {
                id: feedUrl
                Layout.fillWidth: true
                placeholderText: qsTr("https://… (a mirror's feed.json)")
                inputMethodHints: Qt.ImhUrlCharactersOnly
            }
            DButton {
                text: qsTr("Add")
                variant: "secondary"
                enabled: feedUrl.text.startsWith("https://")
                onClicked: {
                    Backend.addFeedSource(feedUrl.text)
                    feedUrl.text = ""
                }
            }
        }
    }

    Card {
        Layout.fillWidth: true
        title: qsTr("Download mirrors")
        subtitle: qsTr("Used when a file's own address doesn't answer: the same file name in this folder.")
        icon: "download"
        spacing: 0
        Repeater {
            model: Backend.downloadSources
            delegate: ListRow {
                id: mirror
                required property var modelData
                required property int index
                Layout.fillWidth: true
                title: modelData.url
                DButton {
                    text: qsTr("Remove")
                    variant: "ghost"
                    onClicked: Backend.removeDownloadSource(mirror.modelData.url)
                }
            }
        }
        UiText {
            visible: Backend.downloadSources.length === 0
            text: qsTr("None: files come from the addresses the release server gives.")
            tone: "muted"
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 10
            spacing: 10
            DTextField {
                id: mirrorUrl
                Layout.fillWidth: true
                placeholderText: qsTr("https://… (a folder with the update and USB stick files)")
                inputMethodHints: Qt.ImhUrlCharactersOnly
            }
            DButton {
                text: qsTr("Add")
                variant: "secondary"
                enabled: mirrorUrl.text.startsWith("https://")
                onClicked: {
                    Backend.addDownloadSource(mirrorUrl.text)
                    mirrorUrl.text = ""
                }
            }
        }
    }
}
