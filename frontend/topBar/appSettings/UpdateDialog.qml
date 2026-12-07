import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A new version of the app: offers it with what's new, shows its download, then the restart. A
// copy that cannot install it itself (a build of the source...) points to the release's page; so
// does any failure, next to "Try again". "Check for updates now" opens it at once, to say how
// the check went.
Popup {
    id: root
    objectName: "updateDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: 400
    modal: true
    focus: true
    padding: 16
    // A click beside the dialog does not stop a download or an install.
    closePolicy: view.closable ? Popup.CloseOnEscape | Popup.CloseOnPressOutside : Popup.NoAutoClose
    background: Rectangle { color: Theme.popupBg; border.color: Theme.popupBorder; radius: Theme.panelRadius }

    readonly property var view: AppUpdater.view

    onClosed: AppUpdater.cancel()            // what was downloaded stays, for next time

    Connections {
        target: AppUpdater
        function onUpdateAvailable() { root.open() }
    }

    function checkNow() {
        AppUpdater.checkNow()
        open()
    }

    contentItem: ColumnLayout {
        spacing: 10

        Text {
            objectName: "updateTitle"
            Layout.fillWidth: true
            text: root.view.title
            color: Theme.text; font.pixelSize: Theme.bodySize; font.bold: true
            wrapMode: Text.WordWrap
        }

        Text {
            objectName: "updateText"
            Layout.fillWidth: true
            visible: text !== ""
            text: root.view.text
            color: Theme.textMuted; font.pixelSize: Theme.smallSize
            wrapMode: Text.WordWrap
        }

        // What's new (the release's notes), before updating.
        ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(notes.implicitHeight, 220)
            visible: root.view.notes
            clip: true
            contentWidth: availableWidth
            Text {
                id: notes
                objectName: "updateNotes"
                width: parent.width
                text: AppUpdater.notes
                textFormat: Text.MarkdownText
                color: Theme.text; font.pixelSize: Theme.smallSize
                wrapMode: Text.WordWrap
                onLinkActivated: link => Qt.openUrlExternally(link)
            }
        }

        // The download, then the install.
        Rectangle {
            objectName: "updateProgress"
            Layout.fillWidth: true
            visible: root.view.progress
            implicitHeight: 6
            radius: 3
            color: Theme.faderSlot
            Rectangle {
                width: parent.width * root.view.progressFill
                height: parent.height
                radius: 3
                color: Theme.accent
            }
        }
        Text {
            Layout.fillWidth: true
            visible: root.view.progress
            text: root.view.progressText
            color: Theme.textMuted; font.pixelSize: Theme.captionSize
        }

        Text {
            objectName: "updateError"
            Layout.fillWidth: true
            visible: root.view.error
            text: AppUpdater.error
            color: Theme.meterWarning; font.pixelSize: Theme.captionSize
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            PanelButton {
                objectName: "updateSkip"
                visible: root.view.skip
                text: "Skip this version"
                onClicked: { AppUpdater.skipThisVersion(); root.close() }
            }
            PanelButton {
                objectName: "updatePage"
                visible: root.view.page
                text: "Release page"
                onClicked: { AppUpdater.openDownloadPage(); root.close() }
            }
            Item { Layout.fillWidth: true }
            PanelButton {
                objectName: "updateLater"
                visible: root.view.later
                text: root.view.laterText
                onClicked: root.close()
            }
            PanelButton {
                objectName: "updateAction"
                visible: root.view.action
                primary: true
                text: root.view.actionText
                onClicked: AppUpdater.act()
            }
        }
    }
}
