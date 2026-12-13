import QtQuick
import Asima.Ui

// Which edition a page shows (D75): Asima OS or Asima OS Cosmic LTS. The engine may refuse a switch
// (a download of the edition shown is running): the switch then follows the engine again.
SegmentedTabs {
    id: tabs
    options: [qsTr("Asima OS"), qsTr("Cosmic LTS")]
    segmentWidth: 140
    currentIndex: Backend.edition === "asimaos-lts" ? 1 : 0
    onActivated: index => {
        Backend.edition = index === 1 ? "asimaos-lts" : "asimaos"
        tabs.currentIndex = Qt.binding(() => Backend.edition === "asimaos-lts" ? 1 : 0)
    }
    Accessible.name: qsTr("Edition")
}
