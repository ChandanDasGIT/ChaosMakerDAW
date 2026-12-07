import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The body of an acoustic guitar's page in the track's FX panel (SteelEditor, NylonEditor give
// the guitar and its bridge): tone, dynamics, release and level. Every change goes straight to
// the track; the guitar rebuilds in the background.
Item {
    id: root
    property var bridge
    property string title
    property string subtitle
    property string namePrefix                      // objectName prefix, "steelGuitar" / "nylonGuitar"

    // A labelled slider showing its value.
    component ValueSlider: ColumnLayout {
        id: valueSlider
        property string label
        property string valueText
        property real from: 0
        property real to: 1
        property real value: 0
        property real stepSize: 0
        property string tooltip: ""
        signal moved(real value)
        Layout.fillWidth: true
        spacing: 2
        RowLayout {
            Layout.fillWidth: true
            Text { text: valueSlider.label; color: Theme.textMuted; font.pixelSize: Theme.captionSize; Layout.fillWidth: true }
            Text { text: valueSlider.valueText; color: Theme.text; font.pixelSize: Theme.smallSize }
        }
        HardwareSlider {
            Layout.fillWidth: true
            from: valueSlider.from
            to: valueSlider.to
            stepSize: valueSlider.stepSize
            value: valueSlider.value
            onMoved: valueSlider.moved(value)
            ToolTip.visible: hovered && valueSlider.tooltip.length > 0
            ToolTip.text: valueSlider.tooltip
            ToolTip.delay: 600
        }
    }

    component SectionTitle: Text {
        color: Theme.text
        font.pixelSize: Theme.smallSize
        font.bold: true
        font.letterSpacing: 0.6
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 16
            Layout.bottomMargin: 4
            spacing: 10
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                Text { text: root.title; color: Theme.text; font.pixelSize: Theme.headingSize; font.bold: true }
                Text {
                    text: root.subtitle
                    color: Theme.textMuted; font.pixelSize: Theme.smallSize
                    Layout.fillWidth: true; elide: Text.ElideRight
                }
            }
            PanelButton {
                objectName: root.namePrefix + "Reset"
                text: "Reset"
                tooltip: "Back to the default sound"
                onClicked: root.bridge.resetToDefaults()
            }
        }

        // Loading, or where the samples were looked for.
        Text {
            objectName: root.namePrefix + "Status"
            visible: root.bridge.status.length > 0
            text: root.bridge.status
            color: root.bridge.missing ? Theme.meterWarning : Theme.textMuted
            font.pixelSize: Theme.captionSize
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
        }

        SampleKitsButton {
            missing: root.bridge.missing
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
        }

        Flickable {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentHeight: body.implicitHeight + 32
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}

            GridLayout {
                id: body
                x: 16
                y: 12
                width: parent.width - 32
                columns: root.width > 440 ? 2 : 1
                columnSpacing: 24
                rowSpacing: 10

                SectionTitle { text: "TONE"; Layout.columnSpan: parent.columns }
                ValueSlider {
                    objectName: root.namePrefix + "Brightness"
                    label: "Brightness"
                    value: root.bridge.brightness
                    stepSize: 0.01
                    valueText: value >= 1 ? "As recorded" : ValueFormatWrap.percent(value)
                    tooltip: "Lower is darker and softer"
                    onMoved: v => root.bridge.brightness = v
                }
                ValueSlider {
                    objectName: root.namePrefix + "Dynamics"
                    label: "Dynamics"
                    value: root.bridge.dynamics
                    stepSize: 0.01
                    valueText: ValueFormatWrap.percent(value)
                    tooltip: "How much quieter soft playing is (the tone changes either way)"
                    onMoved: v => root.bridge.dynamics = v
                }

                SectionTitle { text: "RELEASE AND LEVEL"; Layout.columnSpan: parent.columns; Layout.topMargin: 6 }
                ValueSlider {
                    objectName: root.namePrefix + "Release"
                    label: "Release"
                    value: root.bridge.release
                    stepSize: 0.01
                    valueText: root.bridge.releaseText(value)
                    tooltip: "How long a note rings after it is let go (the sustain pedal holds it)"
                    onMoved: v => root.bridge.release = v
                }
                ValueSlider {
                    objectName: root.namePrefix + "Volume"
                    label: "Volume"
                    from: root.bridge.minVolume
                    to: root.bridge.maxVolume
                    stepSize: 0.5
                    value: root.bridge.volume
                    valueText: (value > 0 ? "+" : "") + value.toFixed(1) + " dB"
                    onMoved: v => root.bridge.volume = v
                }
                ValueSlider {
                    objectName: root.namePrefix + "BendRange"
                    label: "Bend range"
                    from: 0
                    to: root.bridge.maxBendRange
                    stepSize: 1
                    value: root.bridge.bendRange
                    valueText: value < 0.5 ? "Off" : "\u00b1" + Math.round(value) + (Math.round(value) === 1 ? " semitone" : " semitones")
                    tooltip: "How far the pitch wheel bends the notes either way; Off ignores the wheel"
                    onMoved: v => root.bridge.bendRange = Math.round(v)
                }
                ToggleChip {
                    objectName: root.namePrefix + "Sustain"
                    Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
                    text: "Sustain"
                    textSize: Theme.smallSize; leftPadding: 10; rightPadding: 10; implicitHeight: 28
                    hoverHighlight: true
                    active: root.bridge.sustain
                    tooltip: "Let the strings ring, like a held sustain pedal. On a Chords track the last chord rings on when autoplay stops"
                    onClicked: root.bridge.sustain = !root.bridge.sustain
                }
            }
        }
    }
}
