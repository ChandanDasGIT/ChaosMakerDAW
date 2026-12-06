import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

Rectangle {
    id: root
    property var trackModel: null
    property var timeline: null
    property bool mixerShown: true
    property bool pianoRollShown: false
    property bool pianoRollAvailable: false
    readonly property alias appSettings: appSettings
    readonly property var importJob: projectActions.importJob   // import / export (E2, F2)
    signal closeRequested()
    signal projectActionCancelled()
    signal exportRequested()
    signal toggleMixerRequested()
    signal togglePianoRollRequested()
    // Tools > Tap tempo: the window passes the tap on to the transport bar's BPM field.
    property real bpm: 120
    property int tapCount: 0
    signal tapTempoRequested()
    signal bpmEdited(real value)

    function requestProjectAction(action) {
        projectActions.requestAction(action)
    }

    Shortcut { sequence: Shortcuts.keys["edit.undo"]; enabled: !!root.trackModel && root.trackModel.canUndo; onActivated: root.trackModel.undo() }
    Shortcut { sequence: Shortcuts.keys["edit.redo"]; enabled: !!root.trackModel && root.trackModel.canRedo; onActivated: root.trackModel.redo() }
    Shortcut { sequence: Shortcuts.keys["edit.history"]; enabled: !!root.trackModel; onActivated: editMenu.openUndoHistory() }

    height: 48
    color: Theme.panelBg
    border.color: Theme.panelEdge
    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 6
        anchors.rightMargin: 10
        spacing: 0

        ProjectActions {
            id: projectActions
            trackModel: root.trackModel
            onCloseRequested: root.closeRequested()
            onActionCancelled: root.projectActionCancelled()
            onExportRequested: root.exportRequested()
        }

        EditMenu {
            id: editMenu
            trackModel: root.trackModel
            timeline: root.timeline
        }

        ViewMenu {
            id: viewMenu
            mixerShown: root.mixerShown
            pianoRollShown: root.pianoRollShown
            pianoRollAvailable: root.pianoRollAvailable
            onToggleMixerRequested: root.toggleMixerRequested()
            onTogglePianoRollRequested: root.togglePianoRollRequested()
        }

        ToolsMenu {
            id: toolsMenu
            bpm: root.bpm
            tapCount: root.tapCount
            trackModel: root.trackModel
            onTapTempoRequested: root.tapTempoRequested()
            onBpmEdited: value => root.bpmEdited(value)
        }
        AppSettings {
            id: appSettings
        }
        PanelTabs {
            id: panelTabs
            Layout.leftMargin: 16
            mixerShown: root.mixerShown
            pianoRollShown: root.pianoRollShown
            pianoRollAvailable: root.pianoRollAvailable
            onToggleMixerRequested: root.toggleMixerRequested()
            onTogglePianoRollRequested: root.togglePianoRollRequested()
        }
        Item { Layout.fillWidth: true }

        DeviceLine {
            Layout.maximumWidth: Math.max(80, root.width / 3)
            onPreferencesRequested: appSettings.openPreferences()
        }
    }
}
