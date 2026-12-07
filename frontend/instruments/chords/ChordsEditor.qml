import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The Chords track's page in the FX panel: autoplay, the key and ready-made progressions, then
// the eight chord strips (ChordStrips). A press plays the strip's chord in the autoplay pattern
// at the project's tempo until another strip is pressed or the same one again; with autoplay
// off a strip sounds while held. A MIDI keyboard or KEYS plays the strips too (chords on the
// white keys C4 .. C5, their low / high zones on C0 .. C1 / C6 .. C7 or after the zone keys
// F#2 G#2 A#2, bass on C2 .. C3), and recording keeps the presses. Everything goes through
// ChordsWrap.
Item {
    id: root
    property var trackModel
    property int trackId: -1
    property string trackName: ""
    property int editing: -1                                   // the strip whose chord menu is open

    ChordsWrap {
        id: bridge
        objectName: "chordsBridge"
        trackModel: root.trackModel ?? null
        trackId: root.trackId
        engine: EngineController
        watchActive: root.visible
    }

    component SectionTitle: Text {
        color: Theme.textMuted
        font.pixelSize: Theme.captionSize
        font.bold: true
        font.letterSpacing: 0.6
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                Text { text: "Chords AutoPlay"; color: Theme.text; font.pixelSize: Theme.headingSize; font.bold: true }
                Text {
                    text: "Press a strip: it plays at the project's tempo until you press another, or the same one again"
                    color: Theme.textMuted; font.pixelSize: Theme.smallSize
                    Layout.fillWidth: true; elide: Text.ElideRight
                }
            }
            PanelButton {
                objectName: "chordsReset"
                text: "Reset"
                tooltip: "Back to the key chords of C major, comping"
                onClicked: bridge.resetToDefaults()
            }
        }

        // Instrument, autoplay, key, progressions.
        Flow {
            Layout.fillWidth: true
            spacing: 18
            RowLayout {
                spacing: 6
                SectionTitle { text: "INSTRUMENT" }
                ThemedComboBox {
                    objectName: "chordsInstrument"
                    implicitWidth: 130
                    model: bridge.instrumentNames
                    currentIndex: bridge.instrument
                    onActivated: index => bridge.instrument = index
                    ToolTip.visible: hovered
                    ToolTip.text: "What the strips play. The guitars strum and pick; each instrument keeps its own settings and its page after this one"
                }
            }
            RowLayout {
                spacing: 6
                SectionTitle { text: "AUTOPLAY" }
                // A menu: Off, then the styles; hovering a style opens its variations.
                ThemedMenuButton {
                    id: autoplayButton
                    objectName: "chordsAutoplay"
                    readonly property var current: bridge.autoplayModes[bridge.autoplayChoice] ?? null
                    readonly property string displayText: current ? current.title : ""
                    implicitWidth: 190
                    text: displayText
                    menu: autoplayMenu
                    ToolTip.visible: hovered && !autoplayMenu.visible && !!current
                    ToolTip.text: current ? current.description : ""
                    ToolTip.delay: 450

                    ThemedMenu {
                        id: autoplayMenu
                        objectName: "chordsAutoplayMenu"
                        y: parent.height + 4
                        width: 170
                        // The styles' entries: in the same tick column as Off, the playing style ticked.
                        delegate: ThemedMenuItem {
                            checkable: true
                            checked: !!subMenu && subMenu.objectName === "chordsAutoplayStyle" + bridge.autoplay
                        }

                        ThemedMenuItem {
                            objectName: "chordsAutoplayOff"
                            text: "Off"
                            checkable: true
                            checked: bridge.autoplay === 0
                            ToolTip.visible: hovered
                            ToolTip.text: bridge.autoplayModes[0].description
                            ToolTip.delay: 450
                            onTriggered: bridge.setAutoplayChoice(0)
                        }
                        ThemedMenuSeparator {}

                        Instantiator {
                            model: bridge.autoplayStyles
                            delegate: ThemedMenu {
                                id: styleMenu
                                required property var modelData
                                objectName: "chordsAutoplayStyle" + modelData.mode
                                title: modelData.title
                                width: 200
                                Instantiator {
                                    model: styleMenu.modelData.variations
                                    delegate: ThemedMenuItem {
                                        required property var modelData
                                        objectName: "chordsAutoplayChoice" + modelData.index
                                        text: modelData.name
                                        checkable: true
                                        checked: bridge.autoplayChoice === modelData.index
                                        ToolTip.visible: hovered
                                        ToolTip.text: modelData.description
                                        ToolTip.delay: 450
                                        onTriggered: {
                                            bridge.setAutoplayChoice(modelData.index)
                                            autoplayMenu.close()
                                        }
                                    }
                                    onObjectAdded: (index, object) => styleMenu.insertItem(index, object)
                                    onObjectRemoved: (index, object) => styleMenu.removeItem(object)
                                }
                            }
                            onObjectAdded: (index, object) => autoplayMenu.insertMenu(index + 2, object)
                            onObjectRemoved: (index, object) => autoplayMenu.removeMenu(object)
                        }
                    }
                }
            }
            RowLayout {
                spacing: 6
                SectionTitle { text: "VOLUME" }
                ToggleChip {
                    objectName: "chordsDynamicsEven"
                    text: "Same"; textSize: Theme.smallSize; leftPadding: 10; rightPadding: 10; implicitHeight: 28
                    hoverHighlight: true
                    active: bridge.dynamics === 0
                    tooltip: "Every note of every chord at the same volume"
                    onClicked: bridge.dynamics = 0
                }
                ToggleChip {
                    objectName: "chordsDynamicsTop"
                    text: "Top note"; textSize: Theme.smallSize; leftPadding: 10; rightPadding: 10; implicitHeight: 28
                    hoverHighlight: true
                    active: bridge.dynamics === 1
                    tooltip: "The chord's highest note louder, on every chord (in arpeggios, every note of that name)"
                    onClicked: bridge.dynamics = 1
                }
                ToggleChip {
                    objectName: "chordsDynamicsMeter"
                    text: "Meter accents"; textSize: Theme.smallSize; leftPadding: 10; rightPadding: 10; implicitHeight: 28
                    hoverHighlight: true
                    active: bridge.dynamics === 2
                    tooltip: "By the time signature: the bar's first beat loudest, then each group's first beat, the other beats, and the off-beats softest"
                    onClicked: bridge.dynamics = 2
                }
                ToggleChip {
                    objectName: "chordsBassWithChords"
                    text: "Bass with chords"; textSize: Theme.smallSize; leftPadding: 10; rightPadding: 10; implicitHeight: 28
                    hoverHighlight: true
                    active: bridge.bassWithChords
                    tooltip: bridge.bassWithChords ? "On: a chord (or its name) plays its bass part too. Click for the right hand only"
                                                   : "Off: a chord plays the right hand only. Click to add its bass part"
                    onClicked: bridge.bassWithChords = !bridge.bassWithChords
                }
                ToggleChip {
                    objectName: "chordsClickFixed"
                    text: "Fixed click"; textSize: Theme.smallSize; leftPadding: 10; rightPadding: 10; implicitHeight: 28
                    hoverHighlight: true
                    active: bridge.fixedClickVelocity
                    tooltip: "A mouse click on a strip plays at the same loudness wherever you click (a MIDI keyboard keeps its own)"
                    onClicked: bridge.fixedClickVelocity = true
                }
                ToggleChip {
                    objectName: "chordsClickHeight"
                    text: "By click height"; textSize: Theme.smallSize; leftPadding: 10; rightPadding: 10; implicitHeight: 28
                    hoverHighlight: true
                    active: !bridge.fixedClickVelocity
                    tooltip: "A mouse click on a strip plays softer near its top and louder near its bottom"
                    onClicked: bridge.fixedClickVelocity = false
                }
            }
            RowLayout {
                spacing: 6
                SectionTitle { text: "KEY" }
                ThemedComboBox {
                    objectName: "chordsKeyTonic"
                    implicitWidth: 76
                    model: bridge.tonicNames
                    currentIndex: bridge.keyTonic
                    onActivated: index => bridge.setKey(index, bridge.keyMinor)
                    ToolTip.visible: hovered
                    ToolTip.text: "The key: the strips follow it, with the progression in the new key"
                }
                ToggleChip {
                    objectName: "chordsKeyMajor"
                    text: "Major"; textSize: Theme.smallSize; leftPadding: 10; rightPadding: 10; implicitHeight: 28
                    hoverHighlight: true
                    active: !bridge.keyMinor
                    onClicked: bridge.setKey(bridge.keyTonic, false)
                }
                ToggleChip {
                    objectName: "chordsKeyMinor"
                    text: "Minor"; textSize: Theme.smallSize; leftPadding: 10; rightPadding: 10; implicitHeight: 28
                    hoverHighlight: true
                    active: bridge.keyMinor
                    onClicked: bridge.setKey(bridge.keyTonic, true)
                }
            }
            RowLayout {
                spacing: 6
                SectionTitle { text: "PROGRESSION" }
                ThemedComboBox {
                    objectName: "chordsProgression"
                    implicitWidth: 230
                    model: bridge.progressions
                    textRole: "name"
                    currentIndex: bridge.currentProgression
                    displayText: currentIndex >= 0 ? currentText : "Custom"
                    onActivated: index => bridge.applyProgression(index)
                    ToolTip.visible: hovered
                    ToolTip.text: currentIndex >= 0 ? bridge.progressions[currentIndex].description + ", in " + bridge.keyName
                                                    : "Chords of your own. Picking a progression, key or mode replaces them"
                }
            }
        }

        ChordStrips {
            objectName: "chordStrips"
            bridge: bridge
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 220
            onEditRequested: (strip, anchor) => chordMenu.edit(strip, anchor)
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Text {
                text: "MIDI keyboard / KEYS: chords on the white keys C4–C5 (low zone C0–C1, high C6–C7, or zone keys F#2 G#2 A#2), bass on C2–C3 · arm the track (REC) to record what you play"
                color: Theme.textMuted; font.pixelSize: Theme.captionSize
                Layout.fillWidth: true; elide: Text.ElideRight
            }
            PanelButton {
                objectName: "chordsConvert"
                text: "Convert clip to piano notes"
                enabled: root.trackModel && root.trackModel.selectedClipId >= 0
                tooltip: "Plays the selected clip of this track out as notes on a new Piano track, to edit them one by one"
                onClicked: bridge.convertClipToPianoTrack(root.trackModel.selectedClipId)
            }
        }
        Text {
            objectName: "chordsError"
            visible: bridge.lastError.length > 0
            text: bridge.lastError
            color: Theme.meterWarning
            font.pixelSize: Theme.captionSize
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
    }

    // Changes one strip's chord: the key's chords, every chord by root, or a bass note under the
    // strip's chord. The entries come from ChordsWrap.chordMenu; each names the chord it sets.
    component ChordEntry: ThemedMenuItem {
        required property var modelData
        required property int index
        text: modelData.label
        enabled: modelData.enabled
        checkable: true
        checked: modelData.checked
        ToolTip.visible: hovered && ToolTip.text.length > 0
        ToolTip.text: modelData.tooltip
        ToolTip.delay: 450
        onTriggered: chordMenu.pick(modelData.chord)
    }

    ThemedMenu {
        id: chordMenu
        objectName: "chordMenu"
        property var entries: ({})
        width: 190
        function edit(strip, anchor) {
            root.editing = strip
            entries = bridge.chordMenu(strip)
            popup(anchor, 0, anchor.height + 4)
        }
        function pick(chord) {
            bridge.setChord(root.editing, chord)
            close()
        }
        // A submenu's entry is ticked when the strip's chord is in it.
        delegate: ThemedMenuItem {
            checkable: true
            checked: !!subMenu && subMenu.ticked === true
        }

        ThemedMenuItem {
            objectName: "chordMenuKeyTitle"
            text: chordMenu.entries.keyTitle ?? ""
            enabled: false
        }
        Instantiator {
            model: chordMenu.entries.keyChords ?? []
            delegate: ChordEntry { objectName: "chordMenuKey" + index }
            onObjectAdded: (index, object) => chordMenu.insertItem(index + 1, object)
            onObjectRemoved: (index, object) => chordMenu.removeItem(object)
        }
        ThemedMenu {
            id: seventhsMenu
            objectName: "chordMenuSevenths"
            readonly property bool ticked: chordMenu.entries.seventhsChecked === true
            title: "Sevenths"
            width: 190
            Instantiator {
                model: chordMenu.entries.sevenths ?? []
                delegate: ChordEntry { objectName: "chordMenuSeventh" + index }
                onObjectAdded: (index, object) => seventhsMenu.insertItem(index, object)
                onObjectRemoved: (index, object) => seventhsMenu.removeItem(object)
            }
        }
        ThemedMenuSeparator {}
        ThemedMenu {
            id: allChordsMenu
            objectName: "chordMenuAll"
            readonly property bool ticked: chordMenu.entries.rootsChecked === true
            title: "All chords"
            width: 120
            delegate: ThemedMenuItem {
                checkable: true
                checked: !!subMenu && subMenu.ticked === true
            }
            Instantiator {
                model: chordMenu.entries.roots ?? []
                delegate: ThemedMenu {
                    id: rootMenu
                    required property var modelData
                    required property int index
                    readonly property bool ticked: modelData.checked
                    objectName: "chordMenuRoot" + index
                    title: modelData.title
                    width: 130
                    Instantiator {
                        model: rootMenu.modelData.chords
                        delegate: ChordEntry { objectName: "chordMenuRoot" + rootMenu.index + "_" + index }
                        onObjectAdded: (index, object) => rootMenu.insertItem(index, object)
                        onObjectRemoved: (index, object) => rootMenu.removeItem(object)
                    }
                }
                onObjectAdded: (index, object) => allChordsMenu.insertMenu(index, object)
                onObjectRemoved: (index, object) => allChordsMenu.removeMenu(object)
            }
        }
        ThemedMenu {
            id: bassMenu
            objectName: "chordMenuBass"
            title: "Bass note"
            width: 170
            Instantiator {
                model: chordMenu.entries.basses ?? []
                delegate: ChordEntry { objectName: "chordMenuBass" + index }
                onObjectAdded: (index, object) => bassMenu.insertItem(index, object)
                onObjectRemoved: (index, object) => bassMenu.removeItem(object)
            }
        }
        ThemedMenuSeparator {}
        ThemedMenuItem {
            objectName: "chordMenuClear"
            text: "Clear strip"
            enabled: chordMenu.entries.canClear === true
            onTriggered: chordMenu.pick("")
        }
    }
}
