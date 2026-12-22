import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// What "Apply clip effects" is doing, and how it ended.
Popup {
    id: root
    objectName: "applyEffectsPopup"
    required property TimelineWrap job
    parent: Overlay.overlay
    x: Math.round((parent.width - width) / 2)
    y: 56
    width: 420
    padding: 12
    closePolicy: Popup.CloseOnEscape
    background: Rectangle { color: Theme.panelBg; border.color: Theme.divider; radius: Theme.panelRadius }

    Connections {
        target: root.job
        function onApplyChanged() { if (root.job.applyingEffects && root.job.applyProgress === 0) root.open() }
        function onApplyFinished() { root.open() }
    }

    contentItem: ColumnLayout {
        spacing: 8
        Text {
            objectName: "applyEffectsText"
            Layout.fillWidth: true
            text: root.job.applyStatus
            color: Theme.text
            font.pixelSize: Theme.bodySize
            wrapMode: Text.WordWrap
        }
        ProgressBar {
            Layout.fillWidth: true
            visible: root.job.applyingEffects
            value: root.job.applyProgress
        }
        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            PanelButton {
                objectName: "applyEffectsCancel"
                visible: root.job.applyingEffects
                text: "Cancel"
                onClicked: root.job.cancelApplyEffects()
            }
            PanelButton {
                objectName: "applyEffectsClose"
                visible: !root.job.applyingEffects
                text: "Close"
                onClicked: root.close()
            }
        }
    }
}
