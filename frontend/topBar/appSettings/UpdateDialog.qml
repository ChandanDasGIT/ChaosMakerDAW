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
    closePolicy: busy ? Popup.NoAutoClose : Popup.CloseOnEscape | Popup.CloseOnPressOutside
    background: Rectangle { color: Theme.popupBg; border.color: Theme.popupBorder; radius: Theme.panelRadius }

    readonly property bool downloading: AppUpdater.downloading
    readonly property bool installing: AppUpdater.installing
    readonly property bool installed: AppUpdater.installed
    readonly property bool unfinished: AppUpdater.unfinished
    readonly property bool busy: downloading || installing
    readonly property bool found: AppUpdater.version !== ""
    readonly property string checkState: AppUpdater.checkState
    readonly property bool failed: AppUpdater.error !== "" || unfinished
    // Only the check's answer to show: checking, the newest already, or GitHub not reached.
    readonly property bool checkOnly: !found || checkState === "checking" || checkState === "latest" || checkState === "failed"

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
            text: root.checkOnly ? "Updates"
                : root.installed ? "Version " + AppUpdater.version + " is installed"
                : root.installing ? "Installing version " + AppUpdater.version
                : root.downloading ? "Downloading version " + AppUpdater.version
                : root.unfinished ? "The update did not finish"
                : "Update available"
            color: Theme.text; font.pixelSize: Theme.bodySize; font.bold: true
            wrapMode: Text.WordWrap
        }

        Text {
            objectName: "updateText"
            Layout.fillWidth: true
            visible: text !== ""
            text: root.checkState === "checking" ? "Looking for a new version..."
                : root.checkState === "latest" ? "Chaos Maker " + AppUpdater.runningVersion + " is the newest version."
                : root.checkState === "failed" ? "Could not reach GitHub. Check the internet connection and try again."
                : !root.found ? ""
                : root.installed ? "Restart Chaos Maker to use it. Unsaved changes are asked about first."
                : root.busy ? ""
                : root.unfinished ? (AppUpdater.canInstall
                                     ? "Version " + AppUpdater.version + " did not install: this is still version " + AppUpdater.runningVersion + ". Try again, or get it from its page."
                                     : "Version " + AppUpdater.version + " did not install: this is still version " + AppUpdater.runningVersion + ". Get it from its page.")
                : AppUpdater.canInstall ? "Version " + AppUpdater.version + " is available. You have version " + AppUpdater.runningVersion + "."
                : "Version " + AppUpdater.version + " is available. You have version " + AppUpdater.runningVersion + ". Get it from its page."
            color: Theme.textMuted; font.pixelSize: Theme.smallSize
            wrapMode: Text.WordWrap
        }

        // What's new (the release's notes), before updating.
        ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(notes.implicitHeight, 220)
            visible: notes.text !== "" && !root.checkOnly && !root.busy && !root.installed && !root.unfinished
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
            visible: root.busy && !root.checkOnly
            implicitHeight: 6
            radius: 3
            color: Theme.faderSlot
            Rectangle {
                width: parent.width * (root.installing ? 1 : AppUpdater.progress / 100)
                height: parent.height
                radius: 3
                color: Theme.accent
            }
        }
        Text {
            Layout.fillWidth: true
            visible: root.busy && !root.checkOnly
            text: root.installing ? "Checking and installing..." : AppUpdater.progress + " %"
            color: Theme.textMuted; font.pixelSize: Theme.captionSize
        }

        Text {
            objectName: "updateError"
            Layout.fillWidth: true
            visible: AppUpdater.error !== "" && !root.checkOnly
            text: AppUpdater.error
            color: Theme.meterWarning; font.pixelSize: Theme.captionSize
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            PanelButton {
                objectName: "updateSkip"
                visible: !root.checkOnly && !root.failed && !root.busy && !root.installed
                text: "Skip this version"
                onClicked: { AppUpdater.skipThisVersion(); root.close() }
            }
            PanelButton {
                objectName: "updatePage"
                visible: !root.checkOnly && !root.busy && !root.installed && (root.failed || !AppUpdater.canInstall)
                text: "Release page"
                onClicked: { AppUpdater.openDownloadPage(); root.close() }
            }
            Item { Layout.fillWidth: true }
            PanelButton {
                objectName: "updateLater"
                visible: !root.installing
                text: root.downloading ? "Cancel" : root.checkOnly ? "Close" : "Later"
                onClicked: root.close()
            }
            PanelButton {
                objectName: "updateAction"
                visible: root.checkState === "failed"
                         || (!root.checkOnly && !root.busy && (root.installed || AppUpdater.canInstall))
                primary: true
                text: root.checkState === "failed" ? "Try again"
                    : root.installed ? "Restart now"
                    : root.failed ? "Try again"
                    : "Update"
                onClicked: {
                    if (root.checkState === "failed") AppUpdater.checkNow()
                    else if (root.installed) AppUpdater.restartNow()
                    else AppUpdater.startUpdate()
                }
            }
        }
    }
}
