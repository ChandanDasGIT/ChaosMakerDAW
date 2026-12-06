import QtQuick
import QtQuick.Layouts

// Under an instrument page's "not found" line: downloads every sample kit, then offers a restart
// (the kits are read when the app starts).
RowLayout {
    id: root
    property bool missing: false
    readonly property string state: SampleKits.state
    visible: missing && SampleKits.available
    spacing: 8

    PanelButton {
        objectName: "sampleKitsDownload"
        visible: root.state === "idle" || root.state === "failed"
        text: root.state === "failed" ? "Try again" : "Download sample kits"
        primary: true
        tooltip: "Downloads the drum kit, the piano, the acoustic guitars and the other sampled instruments (about 490 MB)"
        onClicked: SampleKits.download()
    }
    PanelButton {
        objectName: "sampleKitsRestart"
        visible: root.state === "done"
        text: "Restart Chaos Maker"
        primary: true
        tooltip: "Closes and opens Chaos Maker again (you are asked to save first)"
        onClicked: SampleKits.requestRestart()
    }
    Text {
        objectName: "sampleKitsMessage"
        visible: text.length > 0
        text: root.state === "running" && SampleKits.progress >= 0
              ? "Downloading the sample kits... " + Math.round(SampleKits.progress * 100) + " %"
              : SampleKits.message
        color: root.state === "failed" ? Theme.meterWarning : Theme.textMuted
        font.pixelSize: Theme.captionSize
        wrapMode: Text.WordWrap
        Layout.fillWidth: true
    }
}
