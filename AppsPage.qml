pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Asima.Ui

// The app groups from the signed feed (D39): apps that go well together. On Asima OS the person
// ticks them and Asima App Center installs them after asking (the Hub's sandbox reaches only App
// Center's session service). Elsewhere each opens in the computer's software store, or on
// Flathub's website.
DPage {
    id: page
    title: qsTr("Apps")
    subtitle: Backend.installed ? qsTr("Apps that go well together, picked by the Asima OS team. Tick the ones you want, and Asima App Center installs them.")
                                : qsTr("Apps that go well together, picked by the Asima OS team. Each opens in your software store.")

    // The ticked apps: "kind:id" → { kind, id, name }.
    property var ticked: ({})
    readonly property int tickedCount: Object.keys(page.ticked).length

    function keyOf(app) { return (app.kind || "flatpak") + ":" + app.id }
    function tick(app, on) {
        const next = Object.assign({}, page.ticked)
        if (on)
            next[keyOf(app)] = { kind: app.kind || "flatpak", id: app.id, name: app.name || app.id }
        else
            delete next[keyOf(app)]
        page.ticked = next
    }

    headerActions: [
        DButton {
            visible: !!Backend.installed
            enabled: page.tickedCount > 0
            text: page.tickedCount > 0 ? qsTr("Install %n app(s)", "", page.tickedCount) : qsTr("Install")
            variant: "primary"
            iconName: "download"
            onClicked: {
                Backend.installApps(Object.values(page.ticked))
                page.ticked = ({})
            }
        }
    ]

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
            icon: ({ gaming: "applications-games", office: "applications-office", developer: "applications-development",
                     system: "applications-system" })[modelData.id] || "applications-other"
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
                    DCheckBox {
                        visible: !!Backend.installed && (app.modelData.kind || "flatpak") === "flatpak"
                        checked: !!page.ticked[page.keyOf(app.modelData)]
                        // A tap sets `checked` itself; the binding comes back so "Install" clears it.
                        onToggled: {
                            page.tick(app.modelData, checked)
                            checked = Qt.binding(() => !!page.ticked[page.keyOf(app.modelData)])
                        }
                        Accessible.name: app.modelData.name || app.modelData.id
                    }
                    DButton {
                        text: qsTr("Open")
                        variant: Backend.installed ? "ghost" : "secondary"
                        onClicked: Backend.openApp(app.modelData.id)
                    }
                }
            }
        }
    }
}
