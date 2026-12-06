import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The Strings track's page in the track's FX panel: the articulation, which sections play and
// how loud, tone, bowing and level. Every change goes straight to the track through StringsWrap;
// the strings rebuild in the background.
Item {
    id: root
    property var trackModel
    property int trackId: -1
    property string trackName: ""

    StringsWrap {
        id: bridge
        objectName: "stringsBridge"
        trackModel: root.trackModel ?? null
        trackId: root.trackId
    }

    readonly property var articulations: [
        { name: "Sustain", key: "C0", tip: "Long bowed notes; they hold while the key is down" },
        { name: "Spiccato", key: "D0", tip: "Short bounced notes" },
        { name: "Pizzicato", key: "E0", tip: "Plucked" },
        { name: "Tremolo", key: "F0", tip: "Fast bowing on one note; holds while the key is down" }
    ]
    readonly property var sections: ["Violins", "Violas", "Cellos", "Bass", "Solo violin"]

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
                Text { text: "Strings"; color: Theme.text; font.pixelSize: Theme.headingSize; font.bold: true }
                Text {
                    text: "A string section: violins, violas, cellos and bass, two loudness levels"
                    color: Theme.textMuted; font.pixelSize: Theme.smallSize
                    Layout.fillWidth: true; elide: Text.ElideRight
                }
            }
            PanelButton {
                objectName: "stringsReset"
                text: "Reset"
                tooltip: "Back to the default sound"
                onClicked: bridge.resetToDefaults()
            }
        }

        // Loading, or where the samples were looked for.
        Text {
            objectName: "stringsStatus"
            visible: bridge.status.length > 0
            text: bridge.status
            color: bridge.missing ? Theme.meterWarning : Theme.textMuted
            font.pixelSize: Theme.captionSize
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
        }

        SampleKitsButton {
            missing: bridge.missing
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

            ColumnLayout {
                id: body
                x: 16
                y: 12
                width: parent.width - 32
                spacing: 10

                SectionTitle { text: "ARTICULATION" }
                Flow {
                    Layout.fillWidth: true
                    spacing: 6
                    Repeater {
                        model: root.articulations
                        delegate: ToggleChip {
                            required property var modelData
                            required property int index
                            objectName: "stringsArticulation_" + modelData.name
                            text: modelData.name + (bridge.keyswitches ? "  ·  " + modelData.key : "")
                            active: bridge.articulation === index
                            textSize: Theme.smallSize
                            leftPadding: 10; rightPadding: 10
                            implicitHeight: 28
                            tooltip: modelData.tip
                            onClicked: bridge.articulation = index
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 18
                    ThemedSwitch {
                        objectName: "stringsKeyswitches"
                        text: "Key switches"
                        textSize: Theme.smallSize
                        checked: bridge.keyswitches
                        onToggled: bridge.keyswitches = checked
                        ToolTip.visible: hovered
                        ToolTip.text: "C0, D0, E0 and F0 change the articulation while you play"
                        ToolTip.delay: 600
                    }
                    ThemedSwitch {
                        objectName: "stringsModWheel"
                        text: "Mod wheel dynamics"
                        textSize: Theme.smallSize
                        checked: bridge.modWheel
                        onToggled: bridge.modWheel = checked
                        ToolTip.visible: hovered
                        ToolTip.text: "Sustain and tremolo: the mod wheel blends soft and loud playing. Off: how hard you play picks one"
                        ToolTip.delay: 600
                    }
                    ThemedSwitch {
                        objectName: "stringsSustain"
                        text: "Sustain"
                        textSize: Theme.smallSize
                        checked: bridge.sustain
                        onToggled: bridge.sustain = checked
                        ToolTip.visible: hovered
                        ToolTip.text: "Sustain and tremolo: a let-go note keeps sounding and slowly dies away over the sustain time; the next key you press cuts it short"
                        ToolTip.delay: 600
                    }
                    Item { Layout.fillWidth: true }
                }

                SectionTitle { text: "SECTIONS"; Layout.topMargin: 6 }
                GridLayout {
                    Layout.fillWidth: true
                    columns: root.width > 440 ? 2 : 1
                    columnSpacing: 24
                    rowSpacing: 8
                    Repeater {
                        model: root.sections
                        delegate: RowLayout {
                            id: sectionRow
                            required property string modelData
                            required property int index
                            Layout.fillWidth: true
                            spacing: 10
                            readonly property var entry: bridge.sections[index] ?? { on: false, level: 0 }
                            readonly property bool on: entry.on
                            readonly property real level: entry.level
                            ToggleChip {
                                objectName: "stringsSection_" + sectionRow.index
                                text: sectionRow.modelData
                                active: sectionRow.on
                                textSize: Theme.smallSize
                                implicitHeight: 28
                                Layout.preferredWidth: 92
                                tooltip: "Switch this section on or off"
                                onClicked: bridge.setSectionOn(sectionRow.index, !sectionRow.on)
                            }
                            ValueSlider {
                                objectName: "stringsSectionLevel_" + sectionRow.index
                                label: "Level"
                                from: bridge.minSectionLevel
                                to: bridge.maxSectionLevel
                                stepSize: 0.5
                                value: sectionRow.level
                                enabled: sectionRow.on
                                opacity: enabled ? 1 : 0.45
                                valueText: (value > 0 ? "+" : "") + value.toFixed(1) + " dB"
                                onMoved: v => bridge.setSectionLevel(sectionRow.index, v)
                            }
                        }
                    }
                }

                GridLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    columns: root.width > 440 ? 2 : 1
                    columnSpacing: 24
                    rowSpacing: 10

                    SectionTitle { text: "TONE"; Layout.columnSpan: parent.columns }
                    ValueSlider {
                        objectName: "stringsBrightness"
                        label: "Brightness"
                        value: bridge.brightness
                        stepSize: 0.01
                        valueText: value >= 1 ? "As recorded" : ValueFormatWrap.percent(value)
                        tooltip: "Lower is darker and softer"
                        onMoved: v => bridge.brightness = v
                    }
                    ValueSlider {
                        objectName: "stringsDynamics"
                        label: "Dynamics"
                        value: bridge.dynamics
                        stepSize: 0.01
                        valueText: ValueFormatWrap.percent(value)
                        tooltip: "How much quieter soft playing is (the tone changes either way)"
                        onMoved: v => bridge.dynamics = v
                    }

                    SectionTitle { text: "BOWING AND LEVEL"; Layout.columnSpan: parent.columns; Layout.topMargin: 6 }
                    ValueSlider {
                        objectName: "stringsAttack"
                        label: "Attack"
                        value: bridge.attack
                        stepSize: 0.01
                        valueText: bridge.attackText(value)
                        tooltip: "Sustain and tremolo: how slowly a note swells in"
                        onMoved: v => bridge.attack = v
                    }
                    ValueSlider {
                        objectName: "stringsRelease"
                        label: "Release"
                        value: bridge.release
                        stepSize: 0.01
                        valueText: bridge.releaseText(value)
                        tooltip: "Sustain and tremolo: how long a note fades after it is let go (the sustain pedal holds it)"
                        onMoved: v => bridge.release = v
                    }
                    ValueSlider {
                        objectName: "stringsSustainTime"
                        label: "Sustain time"
                        from: bridge.minSustainTime
                        to: bridge.maxSustainTime
                        stepSize: 0.5
                        value: bridge.sustainTime
                        enabled: bridge.sustain
                        opacity: enabled ? 1 : 0.45
                        valueText: value.toFixed(1) + " s"
                        tooltip: "With Sustain on: how long a let-go note takes to die away (in place of Release)"
                        onMoved: v => bridge.sustainTime = v
                    }
                    ValueSlider {
                        objectName: "stringsVolume"
                        label: "Volume"
                        from: bridge.minVolume
                        to: bridge.maxVolume
                        stepSize: 0.5
                        value: bridge.volume
                        valueText: (value > 0 ? "+" : "") + value.toFixed(1) + " dB"
                        onMoved: v => bridge.volume = v
                    }
                    ValueSlider {
                        objectName: "stringsBendRange"
                        label: "Bend range"
                        from: 0
                        to: bridge.maxBendRange
                        stepSize: 1
                        value: bridge.bendRange
                        valueText: value < 0.5 ? "Off" : "\u00b1" + Math.round(value) + (Math.round(value) === 1 ? " semitone" : " semitones")
                        tooltip: "How far the pitch wheel bends the notes either way; Off ignores the wheel"
                        onMoved: v => bridge.bendRange = Math.round(v)
                    }
                }
            }
        }
    }
}
