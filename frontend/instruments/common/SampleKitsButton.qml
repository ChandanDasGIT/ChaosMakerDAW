import QtQuick
import QtQuick.Layouts

// Under an instrument page's "not found" line: downloads every sample kit, then offers a restart
// (the kits are read when the app starts).
RowLayout {
    id: root
    property bool missing: false
    readonly property var view: SampleKits.view
    visible: missing && SampleKits.available
    spacing: 8

    PanelButton {
        objectName: "sampleKitsDownload"
        visible: root.view.download
        text: root.view.downloadText
        primary: true
        tooltip: "Downloads the drum kit, the piano, the acoustic guitars and the strings (about 900 MB)"
        onClicked: SampleKits.download()
    }
    PanelButton {
        objectName: "sampleKitsRestart"
        visible: root.view.restart
        text: "Restart Chaos Maker"
        primary: true
        tooltip: "Closes and opens Chaos Maker again (you are asked to save first)"
        onClicked: SampleKits.requestRestart()
    }
    Text {
        objectName: "sampleKitsMessage"
        visible: text.length > 0
        text: root.view.message
        color: root.view.warning ? Theme.meterWarning : Theme.textMuted
        font.pixelSize: Theme.captionSize
        wrapMode: Text.WordWrap
        Layout.fillWidth: true
    }
}
