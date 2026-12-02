pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Asima.Ui

// The app groups from the signed feed (D39, Stable 1.12): apps that go well together, as links.
// Each opens in the computer's own software store (Asima App Center or Discover on Asima OS), or on
// Flathub's website elsewhere; the Hub itself installs nothing.
DPage {
    id: page
    title: qsTr("Apps")
    subtitle: qsTr("Apps that go well together, picked by the Asima OS team. Each opens in your software store.")

    UiText {
        visible: Backend.groups.length === 0
        text: qsTr("The release server hasn't listed any app groups yet.")
        tone: "muted"
    }

    Repeater {
        model: Backend.groups
        delegate: Card {
            id: group
            required property var modelData
            Layout.fillWidth: true
            title: modelData.title
            subtitle: modelData.summary || ""
            icon: modelData.id === "gaming" ? "applications-games" : modelData.id === "office" ? "applications-office" : "folder-favorites"
            tone: "info"
            spacing: 0
            Repeater {
                model: group.modelData.apps || []
                delegate: ListRow {
                    id: app
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    iconName: "application-x-executable"
                    title: modelData.name || modelData.id
                    subtitle: modelData.id
                    separator: index < (group.modelData.apps || []).length - 1
                    DButton {
                        text: qsTr("Open")
                        variant: "secondary"
                        onClicked: Backend.openApp(app.modelData.id)
                    }
                }
            }
        }
    }
}
