import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Adds or edits a tempo and meter change on a bar (restMap G12). openAt() shows what the track
// model gives for that bar; saving and its rules are the backend's (saveTempoChange).
ThemedDialog {
    id: dialog
    objectName: "tempoChangeDialog"
    property var trackModel: null
    property int editedBar: -1                  // the change being edited (1-based), -1 for a new one
    property string problem: ""
    title: editedBar > 0 ? "Tempo / meter change" : "Add tempo / meter change"
    standardButtons: Dialog.Ok | Dialog.Cancel
    width: 300

    readonly property var limits: trackModel ? trackModel.tempoChangeLimits : ({})
    function openAt(bar) {
        const here = trackModel.tempoChangeOn(bar)
        editedBar = here.exists ? bar : -1
        barField.text = String(bar)
        bpmField.text = String(Math.round(here.bpm * 100) / 100)
        numeratorField.text = String(here.numerator)
        denominatorField.text = String(here.denominator)
        problem = ""
        open()
    }

    onAccepted: {
        problem = trackModel.saveTempoChange(editedBar, Number(barField.text), Number(bpmField.text),
                                             Number(numeratorField.text), Number(denominatorField.text))
        if (problem.length > 0) Qt.callLater(dialog.open)    // after the close that accepting does
    }

    component Field: TextField {
        Layout.preferredWidth: 64
        color: Theme.text
        font.pixelSize: Theme.bodySize
        selectByMouse: true
        horizontalAlignment: TextInput.AlignHCenter
        background: Rectangle {
            radius: Theme.controlRadius
            color: Theme.transport.field
            border.color: parent.activeFocus ? Theme.accent : Theme.transport.fieldBorder
        }
    }
    component Label: Text { color: Theme.textMuted; font.pixelSize: Theme.smallSize }

    contentItem: ColumnLayout {
        spacing: 10
        GridLayout {
            columns: 2
            columnSpacing: 12
            rowSpacing: 8
            Label { text: "From bar" }
            Field { id: barField; objectName: "tempoChangeBar"; validator: IntValidator { bottom: dialog.limits.firstBar ?? 1 } }
            Label { text: "BPM" }
            Field { id: bpmField; objectName: "tempoChangeBpm"; validator: DoubleValidator { bottom: dialog.limits.minBpm ?? 0; top: dialog.limits.maxBpm ?? 1e9; decimals: 2 } }
            Label { text: "Time signature" }
            RowLayout {
                spacing: 4
                Field { id: numeratorField; objectName: "tempoChangeNumerator"; Layout.preferredWidth: 40; validator: IntValidator { bottom: 1; top: dialog.limits.maxNumerator ?? 1e9 } }
                Text { text: "/"; color: Theme.textMuted; font.pixelSize: Theme.bodySize }
                Field { id: denominatorField; objectName: "tempoChangeDenominator"; Layout.preferredWidth: 40; validator: IntValidator { bottom: 1; top: dialog.limits.maxDenominator ?? 1e9 } }
            }
        }
        Text {
            objectName: "tempoChangeProblem"
            visible: dialog.problem.length > 0
            text: dialog.problem
            color: Theme.record
            font.pixelSize: Theme.smallSize
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
        PanelButton {
            objectName: "tempoChangeRemove"
            visible: dialog.editedBar > 0
            text: "Remove this change"
            onClicked: { dialog.trackModel.removeTempoChange(dialog.editedBar); dialog.close() }
        }
        Text {
            text: "Audio clips stay where they are in time; MIDI notes follow the beats."
            color: Theme.textMuted
            font.pixelSize: Theme.microSize
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
    }
}
