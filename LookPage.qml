pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Asima.Ui

// "Reinvent Asima OS UI": a look from the signed feed (a KDE global theme and its parts, KWin
// scripts, a few settings) that Asima App Center puts into the person's home after asking, with
// Undo here and in App Center. Plain KDE stays the default (D51); this is the person's choice.
DPage {
    id: page
    title: qsTr("Reinvent Asima OS UI")
    subtitle: qsTr("A new look for your desktop in one step, picked by the Asima OS team. It goes into your home folder only, and Undo puts your earlier look back.")

    readonly property var look: Backend.look
    readonly property var applied: Backend.appliedLook
    readonly property bool inUse: !!page.look.id && page.applied.id === page.look.id

    readonly property var kinds: ({
        "global-theme": [qsTr("Global theme"), "preferences-desktop-theme-global"],
        "plasma-style": [qsTr("Plasma style"), "preferences-desktop-plasma-theme"],
        "color-scheme": [qsTr("Colours"), "preferences-desktop-color"],
        "window-decoration": [qsTr("Window decorations"), "preferences-system-windows"],
        "icons": [qsTr("Icons"), "preferences-desktop-icons"],
        "cursors": [qsTr("Cursors"), "preferences-desktop-cursors"],
        "kwin-script": [qsTr("KWin script"), "preferences-system-windows-actions"]
    })

    // App Center may have changed the look while the Hub waited in the background.
    Component.onCompleted: Backend.refreshLook()
    Connections {
        target: Window.window
        function onActiveChanged() { if (Window.window && Window.window.active) Backend.refreshLook() }
    }

    InfoBanner {
        visible: !page.look.id
        Layout.fillWidth: true
        tone: "info"
        title: qsTr("No look published yet")
        text: qsTr("When the Asima OS team publishes one, it appears here.")
    }

    Card {
        visible: !!page.look.id
        Layout.fillWidth: true
        title: page.look.title || ""
        subtitle: page.look.summary || ""
        icon: "preferences-desktop-theme-global"
        tone: "accent"
        spacing: 0
        actions: [ StatusPill { visible: page.inUse; text: qsTr("In use"); tone: "ok" } ]
        Repeater {
            model: page.look.parts || []
            delegate: ListRow {
                required property var modelData
                required property int index
                Layout.fillWidth: true
                iconName: (page.kinds[modelData.kind] || ["", "preferences-desktop-theme-global"])[1]
                title: modelData.name
                subtitle: (page.kinds[modelData.kind] || [""])[0]
                separator: index < (page.look.parts || []).length - 1
            }
        }
        RowLayout {
            Layout.topMargin: 12
            spacing: 10
            DButton {
                text: page.inUse ? qsTr("Apply again") : qsTr("Apply this look")
                variant: "primary"
                iconName: "preferences-desktop-theme-global"
                onClicked: Backend.applyLook()
            }
            DButton {
                visible: !!page.applied.id
                text: qsTr("Undo")
                variant: "secondary"
                iconName: "edit-undo"
                onClicked: Backend.undoLook()
            }
        }
    }

    InfoBanner {
        Layout.fillWidth: true
        tone: "info"
        title: qsTr("Asima App Center makes the change")
        text: qsTr("It shows what will change and asks you first. Reset settings in Asima Maintenance takes the look out too.")
    }
}
