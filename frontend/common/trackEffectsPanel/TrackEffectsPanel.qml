import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A track's FX panel: its insert effects and its instrument's own page. A window of its own,
// like the on-screen piano: it floats over the app, and the user moves it by its title bar
// (onto another screen too) and resizes it. open() shows it (centred on the app the first
// time), close(), the x button or Escape hide it; closed() follows every hide, and the
// app's window gets the keyboard back.
Window {
    id: root
    signal closed()
    property var trackModel
    property int trackId: -1
    property string trackName: ""
    property string trackType: ""
    property var eqBands: []
    property bool hasLiveInput: true
    property bool recordDry: false
    // The track's insert effects in processing order (TrackListModelWrap "effects" role).
    property var effects: []
    // The pedalboard model of the track shown, loaded only while the panel is open.
    readonly property var effectsModel: visible && supportsGuitarSuite ? EngineController.trackEffects(trackId) : null
    property alias selectedEffect: panelBridge.selectedEffect
    readonly property bool supportsGuitarSuite: panelBridge.supportsGuitarSuite
    readonly property bool supportsHarmonium: panelBridge.supportsHarmonium
    readonly property bool supportsDrumKit: panelBridge.supportsDrumKit
    readonly property bool supportsElectroDrums: panelBridge.supportsElectroDrums
    readonly property bool supportsPiano: panelBridge.supportsPiano
    readonly property bool supportsChords: panelBridge.supportsChords
    readonly property bool supportsSynth: panelBridge.supportsSynth
    readonly property bool supportsBassGuitar: panelBridge.supportsBassGuitar
    readonly property bool supportsSteelGuitar: panelBridge.supportsSteelGuitar
    readonly property bool supportsNylonGuitar: panelBridge.supportsNylonGuitar
    readonly property bool supportsStrings: panelBridge.supportsStrings
    // What "+ Add FX" offers; re-read whenever the chain changes.
    readonly property var addableEffects: (root.effects, root.trackModel && root.trackId >= 0
                                           ? root.trackModel.addableEffects(root.trackId) : [])
    // Only an instrument track has the Change instrument button (the backend says which).
    readonly property bool canChangeInstrument: (root.trackType, !!root.trackModel && root.trackId >= 0
                                                 && root.trackModel.canChangeInstrument(root.trackId))

    TrackEffectsPanelWrap {
        id: panelBridge
        trackId: root.trackId
        trackName: root.trackName
        trackType: root.trackType
        hasLiveInput: root.hasLiveInput
        recordDry: root.recordDry
        chain: root.effects
    }

    property bool placed: false                             // centred once; then where the user left it

    function open() {
        if (!placed) {
            const screenW = Screen.desktopAvailableWidth, screenH = Screen.desktopAvailableHeight
            width = Math.min(1120, screenW - 32)
            height = Math.min(680, screenH - 70)
            const host = transientParent
            x = host ? host.x + (host.width - width) / 2 : (screenW - width) / 2
            y = host ? host.y + (host.height - height) / 2 : (screenH - height) / 2
            placed = true
        }
        show()
        requestActivate()
    }
    onVisibleChanged: {
        if (visible) return
        // The window it floats over takes the keyboard back (shortcuts, KEYS, the transport).
        if (transientParent) transientParent.requestActivate()
        closed()
    }

    title: root.trackName + " · Effects"
    flags: Qt.Tool | Qt.WindowStaysOnTopHint
    width: 1120
    height: 680
    minimumWidth: 640
    minimumHeight: 420
    color: Theme.popupBg
    // A window of its own does not inherit the main window's palette: without these the
    // tooltips fall back to the system's black on yellow.
    palette.toolTipBase: Theme.tooltipBg
    palette.toolTipText: Theme.tooltipText

    Shortcut {
        sequences: [StandardKey.Cancel]
        onActivated: root.close()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 44
            color: Theme.effects.header
            // One line: the title, the recording mode in small text after it, then the buttons.
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 8
                spacing: 6
                Text { text: root.trackName + " · Effects"; color: Theme.text; font.pixelSize: Theme.headingSize; font.bold: true }
                Text {
                    objectName: "recordModeDescription"
                    text: panelBridge.recordModeDescription
                    color: Theme.textMuted
                    font.pixelSize: Theme.captionSize
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                    Layout.leftMargin: 6
                }
                PanelButton {
                    objectName: "exportChainButton"
                    visible: root.trackType !== "Clip"   // clip chains do not travel as .chaosfx yet
                    text: "Export chain…"
                    tooltip: "Save this track's effects, in order and with every setting, to a .chaosfx file"
                    onClicked: exportChainDialog.open()
                }
                PanelButton {
                    objectName: "importChainButton"
                    visible: root.trackType !== "Clip"
                    text: "Import chain…"
                    enabled: !EngineController.takeBusy
                    tooltip: "Replace this track's effects with the ones in a .chaosfx file"
                    onClicked: importChainDialog.open()
                }
                ThemedComboBox {
                    objectName: "trackRecordingMode"
                    visible: root.hasLiveInput
                    model: ["Print FX", "Dry · editable FX"]
                    currentIndex: root.recordDry ? 1 : 0
                    enabled: !EngineController.takeBusy
                    onActivated: index => root.trackModel.setRecordDry(root.trackId, index === 1)
                    ToolTip.visible: hovered
                    ToolTip.text: "Applies to new takes. Existing recordings keep their original mode."
                }
                CloseButton {
                    objectName: "closeTrackEffects"
                    implicitWidth: 28; implicitHeight: 28; glyphSize: 18
                    Accessible.name: "Close effects"
                    tooltip: "Close effects"
                    onClicked: root.close()
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0
            // The chain, top to bottom: select to edit, drag the grip to reorder, the remove button removes.
            Rectangle {
                Layout.preferredWidth: 220
                Layout.fillHeight: true
                color: Theme.effects.sidebar
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 8
                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "CHAIN"; color: Theme.textMuted; font.pixelSize: Theme.captionSize; font.letterSpacing: 1 }
                        Text { text: "top to bottom"; color: Theme.textMuted; font.pixelSize: Theme.microSize; Layout.fillWidth: true }
                        HoverHandler { id: chainHeaderHover }
                        ToolTip.visible: chainHeaderHover.hovered
                        ToolTip.text: "Effects run top to bottom. Your settings stay with this track."
                        ToolTip.delay: 450
                    }
                    Text {
                        objectName: "emptyChainHint"
                        visible: root.effects.length === 0
                        text: "No effects yet"
                        color: Theme.textMuted
                        font.pixelSize: Theme.smallSize
                    }
                    // A long chain scrolls (wheel or scroll bar; a drag moves a row) so Add FX
                    // always stays in the window.
                    Flickable {
                        id: chainScroll
                        objectName: "effectChainScroll"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.preferredHeight: chainArea.implicitHeight
                        Layout.maximumHeight: chainArea.implicitHeight
                        Layout.minimumHeight: Math.min(chainArea.implicitHeight, 2 * chainArea.rowStep)
                        contentWidth: width
                        contentHeight: chainArea.implicitHeight
                        clip: true
                        interactive: false
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar { policy: chainScroll.contentHeight > chainScroll.height + 1 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }
                        WheelHandler {
                            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                            onWheel: event => {
                                const delta = event.pixelDelta.y !== 0 ? event.pixelDelta.y : event.angleDelta.y / 2
                                chainScroll.contentY = Math.max(0, Math.min(chainScroll.contentHeight - chainScroll.height, chainScroll.contentY - delta))
                            }
                        }
                    Item {
                        id: chainArea
                        objectName: "effectChain"
                        readonly property real rowHeight: 58
                        readonly property real rowStep: rowHeight + 4
                        // Drop position while a row is dragged (-1: not dragging).
                        property int dropIndex: -1
                        width: chainScroll.width - (chainScroll.contentHeight > chainScroll.height + 1 ? 10 : 0)
                        height: implicitHeight
                        implicitHeight: Math.max(0, root.effects.length * rowStep - 4)
                        Repeater {
                            model: root.effects
                            delegate: Item {
                                id: slot
                                required property var modelData
                                required property int index
                                width: chainArea.width
                                height: chainArea.rowHeight
                                y: index * chainArea.rowStep
                                Rectangle {
                                    id: row
                                    objectName: "selectEffect_" + slot.modelData.type
                                    width: parent.width
                                    height: parent.height
                                    radius: Theme.panelRadius
                                    z: grip.drag.active ? 2 : 0
                                    readonly property bool selected: root.selectedEffect === slot.modelData.type
                                    color: selected ? Theme.effects.itemSelected : rowArea.containsMouse ? Theme.effects.itemHover : "transparent"
                                    border.color: selected || grip.drag.active ? Theme.accent : "transparent"
                                    MouseArea {
                                        id: rowArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        onClicked: panelBridge.selectEffect(slot.modelData.type)
                                    }
                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 4
                                        anchors.rightMargin: 6
                                        spacing: 4
                                        Text {
                                            objectName: "effectGrip_" + slot.modelData.type
                                            text: Icons.dragHandle
                                            color: grip.containsMouse || grip.drag.active ? Theme.text : Theme.textMuted
                                            font.pixelSize: Theme.headingSize
                                            Layout.preferredWidth: 18
                                            horizontalAlignment: Text.AlignHCenter
                                            Accessible.name: "Drag to reorder " + slot.modelData.title
                                            MouseArea {
                                                id: grip
                                                anchors.fill: parent
                                                anchors.margins: -4
                                                hoverEnabled: true
                                                cursorShape: drag.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                                                drag.target: row
                                                drag.axis: Drag.YAxis
                                                drag.minimumY: -slot.index * chainArea.rowStep
                                                drag.maximumY: (root.effects.length - 1 - slot.index) * chainArea.rowStep
                                                onPositionChanged: if (drag.active)
                                                    chainArea.dropIndex = Math.max(0, Math.min(root.effects.length - 1,
                                                        slot.index + Math.round(row.y / chainArea.rowStep)))
                                                onReleased: {
                                                    const target = chainArea.dropIndex
                                                    chainArea.dropIndex = -1
                                                    row.y = 0
                                                    if (target >= 0 && target !== slot.index)
                                                        root.trackModel.moveTrackEffect(root.trackId, slot.modelData.id, target)
                                                }
                                                ToolTip.visible: containsMouse && !drag.active
                                                ToolTip.text: "Drag to reorder"
                                                ToolTip.delay: 450
                                            }
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 4
                                            Text { text: slot.modelData.title; color: Theme.text; font.pixelSize: Theme.bodySize; font.bold: true }
                                            Text { text: slot.modelData.subtitle; color: Theme.textMuted; font.pixelSize: Theme.captionSize; Layout.fillWidth: true; elide: Text.ElideRight }
                                        }
                                        CloseButton {
                                            id: removeEffect
                                            objectName: "removeEffect_" + slot.modelData.type
                                            visible: slot.modelData.removable
                                            destructive: true
                                            implicitWidth: 22; implicitHeight: 22
                                            Accessible.name: "Remove " + slot.modelData.title
                                            tooltip: "Remove " + slot.modelData.title
                                            onClicked: root.trackModel.removeTrackEffect(root.trackId, slot.modelData.id)
                                        }
                                    }
                                }
                            }
                        }
                        // Where a dragged effect will land.
                        Rectangle {
                            visible: chainArea.dropIndex >= 0
                            width: parent.width
                            height: 2
                            color: Theme.accent
                            y: chainArea.dropIndex * chainArea.rowStep - 3
                        }
                    }
                    }
                    RowLayout {
                        spacing: 6
                        PanelButton {
                            id: addEffectButton
                            objectName: "addEffectButton"
                            text: Icons.plus + " Add FX"
                            enabled: root.addableEffects.length > 0
                            tooltip: enabled ? "Add an effect to this track" : "Every available effect is on this track"
                            onClicked: addEffectPopup.open()
                            Popup {
                                id: addEffectPopup
                                objectName: "addEffectPopup"
                                y: addEffectButton.height + 4
                                width: 196
                                padding: 6
                                background: Rectangle { color: Theme.popupBg; border.color: Theme.popupBorder; radius: Theme.panelRadius }
                                // The list scrolls when it is taller than the room under the button
                                // (the mixing plugins made it long).
                                contentItem: Flickable {
                                    id: addEffectList
                                    objectName: "addEffectList"
                                    implicitWidth: 184
                                    implicitHeight: Math.min(effectColumn.implicitHeight,
                                        Math.max(140, root.height - addEffectButton.mapToItem(null, 0, addEffectButton.height).y - 32))
                                    contentHeight: effectColumn.implicitHeight
                                    clip: true
                                    boundsBehavior: Flickable.StopAtBounds
                                    ScrollBar.vertical: ScrollBar { policy: addEffectList.contentHeight > addEffectList.height + 1 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }
                                  Column {
                                    id: effectColumn
                                    spacing: 2
                                    Repeater {
                                        model: root.addableEffects
                                        delegate: ItemDelegate {
                                            required property var modelData
                                            objectName: "addEffect_" + modelData.type
                                            width: 184
                                            implicitHeight: 44
                                            onClicked: {
                                                // Adding rebuilds this list (and this row), so take what we need first.
                                                const type = modelData.type, bridge = panelBridge, model = root.trackModel
                                                addEffectPopup.close()
                                                if (model.addTrackEffect(root.trackId, type) > 0) bridge.selectEffect(type)
                                            }
                                            background: Rectangle { radius: Theme.controlRadius; color: parent.hovered ? Theme.effects.itemHover : "transparent" }
                                            contentItem: Column {
                                                spacing: 2
                                                Text { text: modelData.title; color: Theme.text; font.pixelSize: Theme.bodySize; font.bold: true }
                                                Text { text: modelData.subtitle; color: Theme.textMuted; font.pixelSize: Theme.captionSize }
                                            }
                                        }
                                    }
                                  }
                                }
                            }
                        }
                        // The track's instrument is not an effect: this picks another one (as "+ > Instrument").
                        PanelButton {
                            id: changeInstrumentButton
                            objectName: "changeInstrumentButton"
                            visible: root.canChangeInstrument
                            text: "Change instrument"
                            tooltip: "Play this track with another instrument"
                            onClicked: changeInstrumentPicker.open()
                        }
                    }
                    InstrumentPicker {
                        id: changeInstrumentPicker
                        objectName: "changeInstrumentPopup"
                        startStage: "instrument"
                        namePrefix: "changeInstrument"
                        choicePrefix: "changeInstrument_"
                        trackModel: root.trackModel
                        listFor: function(stage, group) {
                            if (!root.trackModel) return []
                            return root.trackModel.changeInstrumentChoices(root.trackId, stage === "variant" && group ? group.id : "")
                        }
                        onPicked: id => {
                            const model = root.trackModel, bridge = panelBridge, track = root.trackId
                            if (model && model.changeInstrument(track, id)) bridge.selectEffect(model.instrumentPage(track))
                        }
                    }
                    Item { Layout.fillHeight: true }
                }
            }
            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: root.selectedEffect === "eq" ? 0
                            : root.selectedEffect === "guitarsuite" ? 1
                            : root.selectedEffect === "chaoseq" ? 2
                            : root.selectedEffect === "harmonium" ? 3
                            : root.selectedEffect === "drumkit" ? 4
                            : root.selectedEffect === "electrodrums" ? 5
                            : root.selectedEffect === "piano" ? 6
                            : root.selectedEffect === "chords" ? 7
                            : root.selectedEffect === "denoise" ? 9
                            : root.selectedEffect === "pitchmonitor" ? 10
                            : root.selectedEffect === "synth" ? 11
                            : root.selectedEffect === "bassguitar" ? 12
                            : root.selectedEffect === "steelguitar" ? 13
                            : root.selectedEffect === "nylonguitar" ? 14
                            : root.selectedEffect === "strings" ? 15
                            : root.trackModel && root.trackModel.isMixEffect(root.selectedEffect) ? 8 : 16
                Tenbandeq {
                    trackModel: root.trackModel
                    trackId: root.trackId
                    trackName: root.trackName
                    eqBands: root.eqBands
                }
                Loader {
                    active: root.supportsGuitarSuite && root.effectsModel !== null
                    sourceComponent: GuitarSuiteEditor {
                        objectName: "trackGuitarSuiteEditor" + root.trackId
                        trackName: root.trackName
                        // Keep the last model until the Loader unloads; it turns null first on close.
                        Binding on effectsModel {
                            value: root.effectsModel
                            when: root.effectsModel !== null
                            restoreMode: Binding.RestoreNone
                        }
                        monitoring: EngineController.monitoredTracks.indexOf(root.trackId) >= 0
                        levels: EngineController.trackLevels[String(root.trackId)] ?? ({})
                        onClearClipsRequested: EngineController.clearTrackClips(root.trackId)
                    }
                }
                ChaosEqEditor {
                    objectName: "trackChaosEq"
                    trackModel: root.trackModel
                    trackId: root.trackId
                    trackName: root.trackName
                    active: root.visible && root.selectedEffect === "chaoseq"
                }
                Loader {
                    active: root.supportsHarmonium
                    sourceComponent: HarmoniumEditor {
                        objectName: "trackHarmonium" + root.trackId
                        trackModel: root.trackModel
                        trackId: root.trackId
                        trackName: root.trackName
                    }
                }
                Loader {
                    active: root.supportsDrumKit
                    sourceComponent: DrumKitEditor {
                        objectName: "trackDrumKit" + root.trackId
                        trackModel: root.trackModel
                        trackId: root.trackId
                        trackName: root.trackName
                    }
                }
                Loader {
                    active: root.supportsElectroDrums
                    sourceComponent: ElectroDrumsEditor {
                        objectName: "trackElectroDrums" + root.trackId
                        trackModel: root.trackModel
                        trackId: root.trackId
                        trackName: root.trackName
                    }
                }
                Loader {
                    active: root.supportsPiano
                    sourceComponent: PianoEditor {
                        objectName: "trackPiano" + root.trackId
                        trackModel: root.trackModel
                        trackId: root.trackId
                        trackName: root.trackName
                    }
                }
                Loader {
                    active: root.supportsChords
                    sourceComponent: ChordsEditor {
                        objectName: "trackChords" + root.trackId
                        trackModel: root.trackModel
                        trackId: root.trackId
                        trackName: root.trackName
                    }
                }
                // The mixing plugins (restMap G7) share one page, filled from the backend spec.
                MixEffectEditor {
                    objectName: "trackMixEffect"
                    trackModel: root.trackModel
                    trackId: root.trackId
                    trackName: root.trackName
                    effectType: root.trackModel && root.trackModel.isMixEffect(root.selectedEffect)
                                && root.selectedEffect !== "denoise" && root.selectedEffect !== "pitchmonitor"
                                ? root.selectedEffect : ""
                    active: root.visible && effectType !== ""
                }
                // Noise Reduction (restMap G13) has a page of its own, with a spectrum.
                NoiseReductionEditor {
                    objectName: "trackNoiseReduction"
                    trackModel: root.trackModel
                    trackId: root.trackId
                    trackName: root.trackName
                    active: root.visible && root.selectedEffect === "denoise"
                }
                // Pitch Monitor (restMap G18): its own page, the pitch over the song.
                PitchMonitorEditor {
                    objectName: "trackPitchMonitor"
                    trackModel: root.trackModel
                    trackId: root.trackId
                    trackName: root.trackName
                    active: root.visible && root.selectedEffect === "pitchmonitor"
                }
                Loader {
                    active: root.supportsSynth
                    sourceComponent: SynthEditor {
                        objectName: "trackSynth" + root.trackId
                        trackModel: root.trackModel
                        trackId: root.trackId
                        trackName: root.trackName
                    }
                }
                Loader {
                    active: root.supportsBassGuitar
                    sourceComponent: BassEditor {
                        objectName: "trackBass" + root.trackId
                        trackModel: root.trackModel
                        trackId: root.trackId
                        trackName: root.trackName
                    }
                }
                Loader {
                    active: root.supportsSteelGuitar
                    sourceComponent: SteelEditor {
                        objectName: "trackSteelGuitar" + root.trackId
                        trackModel: root.trackModel
                        trackId: root.trackId
                        trackName: root.trackName
                    }
                }
                Loader {
                    active: root.supportsNylonGuitar
                    sourceComponent: NylonEditor {
                        objectName: "trackNylonGuitar" + root.trackId
                        trackModel: root.trackModel
                        trackId: root.trackId
                        trackName: root.trackName
                    }
                }
                Loader {
                    active: root.supportsStrings
                    sourceComponent: StringsEditor {
                        objectName: "trackStrings" + root.trackId
                        trackModel: root.trackModel
                        trackId: root.trackId
                        trackName: root.trackName
                    }
                }
                Item {
                    Text {
                        objectName: "addEffectHint"
                        anchors.centerIn: parent
                        text: "Add an effect to start"
                        color: Theme.textMuted
                        font.pixelSize: Theme.bodySize
                    }
                }
            }
        }
    }

    // ---- FX chain files (EngineController export / preview / import) ----
    FilePicker {
        id: exportChainDialog
        objectName: "exportChainDialog"
        title: "Export FX chain"
        fileMode: FilePicker.SaveFile
        nameFilters: ["FX chains (*.chaosfx)"]
        defaultSuffix: "chaosfx"
        onAccepted: root.exportChain(selectedFile)
    }
    FilePicker {
        id: importChainDialog
        objectName: "importChainDialog"
        title: "Import FX chain"
        fileMode: FilePicker.OpenFile
        nameFilters: ["FX chains (*.chaosfx)"]
        onAccepted: root.previewChain(selectedFile)
    }
    function exportChain(file) {
        const result = EngineController.exportEffectChain(root.trackId, file)
        chainMessage.show(result.ok ? "FX chain exported" : "Could not export",
                          result.ok ? panelBridge.chainExportedText(result.kept) : result.error)
    }
    function previewChain(file) {
        const result = EngineController.previewEffectChain(root.trackId, file)
        if (!result.ok) { chainMessage.show("Could not import", result.error); return }
        chainConfirm.file = file
        chainConfirm.kept = result.kept
        chainConfirm.skipped = result.skipped
        chainConfirm.sourceType = result.trackType
        chainConfirm.open()
    }

    // Asks before the track's effects are replaced (effect changes are not on the undo list).
    Popup {
        id: chainConfirm
        objectName: "chainImportConfirm"
        property url file
        property var kept: []
        property var skipped: []
        property string sourceType: ""
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: 380
        modal: true
        padding: 14
        background: Rectangle { color: Theme.popupBg; border.color: Theme.popupBorder; radius: Theme.panelRadius }
        contentItem: ColumnLayout {
            spacing: 10
            Text {
                text: "Replace " + root.trackName + "'s effects?"
                color: Theme.text; font.pixelSize: Theme.bodySize; font.bold: true
                wrapMode: Text.WordWrap; Layout.fillWidth: true
            }
            Text {
                objectName: "chainImportKept"
                text: chainConfirm.kept.length > 0
                      ? "From the " + (chainConfirm.sourceType.length > 0 ? chainConfirm.sourceType + " chain" : "file")
                        + ": " + chainConfirm.kept.join(", ") + "."
                      : "Nothing in the file fits this track; its addable effects will be removed."
                color: Theme.text; font.pixelSize: Theme.smallSize
                wrapMode: Text.WordWrap; Layout.fillWidth: true
            }
            Text {
                objectName: "chainImportSkipped"
                visible: chainConfirm.skipped.length > 0
                text: "Skipped, this track type can't take: " + chainConfirm.skipped.join(", ") + "."
                color: Theme.meterWarning; font.pixelSize: Theme.captionSize
                wrapMode: Text.WordWrap; Layout.fillWidth: true
            }
            Text {
                text: "This can't be undone."
                color: Theme.textMuted; font.pixelSize: Theme.captionSize
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                PanelButton { text: "Cancel"; onClicked: chainConfirm.close() }
                PanelButton {
                    objectName: "chainImportOk"
                    primary: true
                    text: "Replace"
                    onClicked: {
                        const result = EngineController.importEffectChain(root.trackId, chainConfirm.file)
                        chainConfirm.close()
                        if (!result.ok) chainMessage.show("Could not import", result.error)
                    }
                }
            }
        }
    }

    // A short result: what was exported, or why something failed.
    Popup {
        id: chainMessage
        objectName: "chainMessage"
        property string heading: ""
        property string detail: ""
        function show(heading, detail) { chainMessage.heading = heading; chainMessage.detail = detail; open() }
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: 360
        padding: 14
        background: Rectangle { color: Theme.popupBg; border.color: Theme.popupBorder; radius: Theme.panelRadius }
        contentItem: ColumnLayout {
            spacing: 10
            Text { text: chainMessage.heading; color: Theme.text; font.pixelSize: Theme.bodySize; font.bold: true }
            Text {
                objectName: "chainMessageDetail"
                text: chainMessage.detail
                color: Theme.textMuted; font.pixelSize: Theme.smallSize
                wrapMode: Text.WordWrap; Layout.fillWidth: true
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                PanelButton { objectName: "chainMessageOk"; primary: true; text: "OK"; onClicked: chainMessage.close() }
            }
        }
    }
}
