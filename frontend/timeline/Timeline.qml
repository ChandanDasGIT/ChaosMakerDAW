import QtQuick
import QtQuick.Controls

Item {
    id: root
    property var transport: EngineController
    property int timeSignature: 4
    property int timeSignatureDenominator: 4
    property real bpm: 120
    property alias snapMode: editor.snapMode // Backend-owned bars/beats/subdivision/off choice.
    readonly property alias snapOn: editor.snapOn
    function toggleSnap() { editor.toggleSnap() }
    // The playhead and the time selection snap to the grid (Preferences > Timeline).
    property alias snapToGrid: editor.snapToGrid
    // Ripple editing (restMap G15): the app setting, bound in by the window. The toggles ask
    // for a change with rippleEdited; the window saves it.
    property alias ripple: editor.ripple
    signal rippleEdited(bool on)
    TimelineWrap {
        id: editor
        trackModel: root.trackModel ?? null
        numerator: root.timeSignature
        denominator: root.timeSignatureDenominator
        bpm: root.bpm
        takeBusy: root.transport.takeBusy
        projectLoading: root.transport.projectLoading
        recording: root.recording
        onSeekRequested: beat => root.transport.seekBeat(beat)
        onRepeatRangeRequested: (start, end) => editor.acceptRepeatRange(root.transport.setRepeatRange(start, end))
    }
    readonly property real snapStepBeats: editor.snapStepBeats
    // Pixel geometry and scroll/zoom state are presentation concerns.
    property real pixelsPerSecond: 96
    readonly property real beatWidth: pixelsPerSecond * editor.secondsPerBeat
    readonly property real playhead: root.transport.positionBeats * beatWidth
    readonly property bool playing: root.transport.playing
    readonly property bool recording: root.transport.recording
    readonly property bool repeating: root.transport.repeating
    readonly property real recordingTailX: playhead + width * 0.2
    property bool followPlayhead: true
    property real lastTransportPlayhead: 0
    // Go to start was used and the line has not arrived there yet.
    property bool goingToStart: false
    onPlayingChanged: { if (playing) followPlayhead = true }
    readonly property var selectedClipIds: editor.selectedClipIds
    readonly property int selectedClipId: editor.selectedClipId
    readonly property int selectedTrackId: editor.selectedTrackId
    readonly property var keyboardFocusItem: Window.window ? Window.window.activeFocusItem : null
    readonly property bool editingText: keyboardFocusItem instanceof TextInput || keyboardFocusItem instanceof TextEdit
    readonly property bool clipKeyboardActive: activeFocus && visible && enabled && !editingText && editor.keyboardAllowed
    readonly property bool canEditClipSelection: clipKeyboardActive && editor.canEditSelection
    // Delete: the selected clips, or with none selected the time selection (restMap G15).
    readonly property bool canDeleteSelection: clipKeyboardActive && editor.canDelete
    readonly property bool rangeMode: editor.rangeMode
    readonly property bool canCopy: clipKeyboardActive && editor.canCopy
    readonly property bool canCut: clipKeyboardActive && editor.canCut
    readonly property bool canPaste: clipKeyboardActive && editor.canPaste
    readonly property bool canDuplicate: clipKeyboardActive && editor.canDuplicate
    readonly property string editOperation: editor.editOperation
    readonly property real editDelta: editor.editDelta
    readonly property int editLaneDelta: editor.editLaneDelta
    readonly property bool canMergeSelection: editor.canMergeSelection
    readonly property bool selecting: editor.selecting
    readonly property bool hasSelection: editor.hasSelection
    readonly property bool clipSelectionDrag: editor.clipSelectionDrag
    property alias timeRangeStartBeat: editor.timeRangeStartBeat
    property alias timeRangeEndBeat: editor.timeRangeEndBeat
    readonly property real rangeStartBeat: editor.rangeStartBeat
    readonly property real rangeEndBeat: editor.rangeEndBeat

    signal openPianoRollRequested(int trackId, int clipId, string label, real lengthBeats)
    // Audio files dropped here (restMap E2): onto the track under the drop, at the drop's beat;
    // below the tracks, a new track per file. Needs the app's import job.
    property var importJob: null

    // Clip edit actions, shared by the keyboard shortcuts below and the Edit menu.
    // The menu does not need keyboard focus on the timeline; the backend still decides
    // whether each action is allowed (not while recording, busy, dragging or loading).
    readonly property bool editActionsAvailable: visible && enabled && !!root.trackModel
    readonly property bool menuCanCut: editActionsAvailable && editor.canCut
    readonly property bool menuCanCopy: editActionsAvailable && editor.canCopy
    readonly property bool menuCanPaste: editActionsAvailable && editor.canPaste
    readonly property bool menuCanDuplicate: editActionsAvailable && editor.canDuplicate
    readonly property bool menuCanDelete: editActionsAvailable && editor.canDelete
    readonly property bool menuCanSelectAll: editActionsAvailable && editor.keyboardAllowed
    function cutSelection() { editor.cutSelectedClips() }
    function copySelection() { editor.copySelectedClips() }
    // Paste at the playhead, on the selected track.
    function pasteAtPlayhead() { editor.pasteClips(root.transport.positionBeats, editor.selectedTrackId) }
    function duplicateSelection() { editor.duplicateSelectedClips() }
    function deleteSelection() { editor.deleteSelection() }
    function selectAllClips() { editor.selectAllClips() }
    // Clip effects (restMap R2). With a time selection, the clip of `trackId` under it is split
    // at the selection's edges and the piece inside gets its effect window.
    readonly property bool hasTimeSelection: rangeEndBeat > rangeStartBeat
    readonly property bool menuCanEffectsOnSelection: editActionsAvailable && !recording && hasTimeSelection && selectedTrackId >= 0
    function effectsOnSelection(trackId) {
        if (!root.trackModel || !root.hasTimeSelection) return
        const clip = root.trackModel.splitForRangeEffects(trackId >= 0 ? trackId : root.selectedTrackId,
                                                          root.rangeStartBeat, root.rangeEndBeat)
        if (clip >= 0) root.openClipEffects(clip)
    }
    function openClipEffects(clipId) {
        if (!root.trackModel || !root.trackModel.canHaveClipEffects(clipId)) return
        clipEffectsWindow.clipId = clipId
        clipEffectsWindow.open()
    }

    Shortcut {
        sequence: Shortcuts.keys["edit.delete"]
        enabled: root.canDeleteSelection
        autoRepeat: false
        onActivated: root.deleteSelection()
    }
    Shortcut {
        sequence: Shortcuts.keys["edit.cut"]
        enabled: root.canCut
        autoRepeat: false
        onActivated: root.cutSelection()
    }
    Shortcut {
        sequence: Shortcuts.keys["edit.copy"]
        enabled: root.canCopy
        autoRepeat: false
        onActivated: root.copySelection()
    }
    Shortcut {
        sequence: Shortcuts.keys["edit.paste"]
        enabled: root.canPaste
        autoRepeat: false
        onActivated: root.pasteAtPlayhead()
    }
    Shortcut {
        sequence: Shortcuts.keys["edit.duplicate"]
        enabled: root.canDuplicate
        autoRepeat: false
        onActivated: root.duplicateSelection()
    }
    Shortcut {
        sequence: Shortcuts.keys["timeline.nudgeLeft"]
        enabled: root.canEditClipSelection
        autoRepeat: true
        onActivated: editor.nudgeClips(-1)
    }
    Shortcut {
        sequence: Shortcuts.keys["timeline.nudgeRight"]
        enabled: root.canEditClipSelection
        autoRepeat: true
        onActivated: editor.nudgeClips(1)
    }
    Shortcut {
        sequence: Shortcuts.keys["edit.selectAll"]
        enabled: root.clipKeyboardActive
        autoRepeat: false
        onActivated: root.selectAllClips()
    }
    Shortcut {
        sequence: "Escape"
        enabled: root.clipKeyboardActive && root.selectedClipIds.length > 0
        autoRepeat: false
        onActivated: editor.deselectClips()
    }
    function beginSelection(x, y, clips) {
        forceActiveFocus()
        selectionStartX = x; selectionEndX = x
        selectionStartY = y; selectionEndY = y
        editor.beginSelection(x / beatWidth, rowCoordinate(y), clips)
    }
    function updateSelection(x, y) {
        selectionEndX = x; selectionEndY = y
        editor.updateSelection(x / beatWidth, rowCoordinate(y), Math.abs(x - selectionStartX) > 2)
    }
    function finishSelection() {
        editor.finishSelectionPixels(clipTop, clipBottom, 1)   // each track its own height (U9)
    }
    property real selectionStartX: 0
    property real selectionEndX: 0
    property real selectionStartY: 0
    property real selectionEndY: 0
    property var trackModel: null
    property int laneCount: 5
    property int laneHeight: 64
    // A clip fills its lane but for a thin gap above and below; its name sits on a bar across
    // the top, the waveform or notes below it.
    readonly property int clipTop: 2
    readonly property int clipBottom: 3
    readonly property int clipHeight: laneHeight - clipTop - clipBottom
    readonly property int clipBarHeight: 16
    property int envelopeLaneHeight: 64   // a volume lane under its track (restMap G6)
    property int rulerHeight: 38
    // Rows can be taller than laneHeight when a volume lane is shown under the track; the
    // backend's row layout (TrackLayout via the track model) says where every row is.
    Binding { target: root.trackModel ? root.trackModel : null; property: "trackRowHeight"; value: root.laneHeight; when: !!root.trackModel }
    Binding { target: root.trackModel ? root.trackModel : null; property: "envelopeLaneHeight"; value: root.envelopeLaneHeight; when: !!root.trackModel }
    function rowTop(row) {
        const tops = root.trackModel ? root.trackModel.rowTops : []
        if (row < 0 || tops.length === 0) return row * root.laneHeight
        if (row < tops.length) return tops[row]
        return tops[tops.length - 1] + (row - tops.length + 1) * root.laneHeight
    }
    function rowHeight(row) { return rowTop(row + 1) - rowTop(row) }
    // A track dragged in the track list (live reorder): each row's drawn offset from its place.
    function dragOffset(row) {
        const offsets = root.trackModel ? root.trackModel.dragOffsets : []
        return row >= 0 && row < offsets.length ? offsets[row] : 0
    }
    readonly property int draggedRow: root.trackModel ? root.trackModel.draggedRow : -1
    // Each track's own heights (restMap U9): its part of the row and its volume lane.
    function trackHeightAt(row) {
        const heights = root.trackModel ? root.trackModel.trackHeights : []
        return row >= 0 && row < heights.length ? heights[row] : root.laneHeight
    }
    function envelopeHeightAt(row) {
        const heights = root.trackModel ? root.trackModel.envelopeHeights : []
        return row >= 0 && row < heights.length ? heights[row] : root.envelopeLaneHeight
    }
    // A pan or effect lane's top, by its place among the row's lanes.
    function parameterLaneTop(row, lane) {
        const tops = root.trackModel ? root.trackModel.parameterLaneTops : []
        return row >= 0 && row < tops.length && lane >= 0 && lane < tops[row].length ? tops[row][lane] : rowTop(row)
    }
    function clipHeightAt(row) { return trackHeightAt(row) - clipTop - clipBottom }
    function takeLanesHeightAt(row) {
        const heights = root.trackModel ? root.trackModel.takeLanesHeights : []
        return row >= 0 && row < heights.length ? heights[row] : 0
    }
    function rowAt(y) { return root.trackModel ? root.trackModel.rowAtY(y) : Math.floor(y / root.laneHeight) }
    function rowCoordinate(y) { return root.trackModel ? root.trackModel.rowCoordinate(y) : y / root.laneHeight }
    readonly property real rowsHeight: root.trackModel ? root.trackModel.layoutHeight : root.laneCount * root.laneHeight
    readonly property real verticalScrollPosition: scroll.contentY
    readonly property real beatUnitWidth: beatWidth * editor.beatUnit
    readonly property real barWidth: beatWidth * editor.beatsPerBar
    readonly property real contentEndBars: editor.contentEndBars
    readonly property real contentWidth: Math.max(width, editor.scrollEndBeat * beatWidth, recordingTailX)
    // restMap G12: with tempo or meter changes the bars differ in width, so the grid comes as a
    // list of lines for what is on screen.
    readonly property var tempoGridLines: editor.tempoChanging && beatWidth > 0
        ? editor.gridLines(scroll.contentX / beatWidth - 1, (scroll.contentX + width) / beatWidth + 1, beatWidth) : []
    readonly property var tempoChanges: root.trackModel ? root.trackModel.tempoChanges : []
    // Which bar labels and grid lines to draw: backend rules (MusicalGrid via TimelineWrap).
    readonly property real barLabelStride: editor.lineStride(barWidth, 48)
    readonly property real firstVisibleBar: editor.firstVisibleLine(scroll.contentX, barWidth, barLabelStride)
    readonly property int visibleBarCount: editor.visibleLineCount(width, barWidth, barLabelStride)
    readonly property real gridStepBeats: editor.gridStepBeats
    readonly property real gridUnitWidth: gridStepBeats * beatWidth
    readonly property real beatGridStride: editor.lineStride(gridUnitWidth, 8)
    readonly property real firstVisibleBeat: editor.firstVisibleLine(scroll.contentX, gridUnitWidth, beatGridStride)
    readonly property int visibleBeatCount: editor.visibleLineCount(width, gridUnitWidth, beatGridStride)

    function scrollVertically(amount) {
        scroll.contentY = Math.max(0, Math.min(scroll.contentHeight - scroll.height, scroll.contentY + amount))
    }

    function scrollHorizontally(amount) {
        followPlayhead = false
        scroll.contentX = Math.max(0, Math.min(scroll.contentWidth - scroll.width, scroll.contentX + amount))
    }

    function zoomAtCursor(factor, cursorX) {
        followPlayhead = false
        const anchor = scroll.contentX + cursorX
        const nextPixelsPerSecond = Math.max(0.000001, pixelsPerSecond * factor)
        const scale = nextPixelsPerSecond / pixelsPerSecond
        pixelsPerSecond = nextPixelsPerSecond
        scroll.contentX = Math.max(0, Math.min(scroll.contentWidth - scroll.width, anchor * scale - cursorX))
    }

    Shortcut {
        sequence: Shortcuts.keys["timeline.split"]
        enabled: root.activeFocus && editor.canSplitSelection
        onActivated: root.trackModel.splitClipAtBeat(root.selectedTrackId, root.selectedClipId, root.transport.positionBeats)
    }
    // Markers and regions: Shift+M at the playhead, Shift+R over the time selection.
    Shortcut {
        sequence: Shortcuts.keys["timeline.addMarker"]
        enabled: root.activeFocus && !!root.trackModel
        onActivated: root.trackModel.addMarker(root.transport.positionBeats)
    }
    Shortcut {
        sequence: Shortcuts.keys["timeline.addRegion"]
        enabled: root.activeFocus && !!root.trackModel && root.hasTimeSelection
        onActivated: root.trackModel.addRegion(root.rangeStartBeat, root.rangeEndBeat)
    }
    ThemedMenu {
        id: clipContextMenu
        parent: root
        popupType: Popup.Item
        width: 160
        property int targetTrackId: -1
        property int targetClipId: -1
        property real targetStart: 0
        property real targetLength: 0
        property bool targetIsRecorded: false
        property string targetLabel: ""
        property int targetTakeCount: 1
        property bool targetTakeLanesShown: false
        property int targetActiveTake: 0

        ThemedMenuItem {
            id: openPianoRollAction
            objectName: "openPianoRollAction"
            text: "Open Piano Roll"
            visible: !clipContextMenu.targetIsRecorded
            enabled: visible
            implicitHeight: visible ? 30 : 0
            onTriggered: {
                root.openPianoRollRequested(clipContextMenu.targetTrackId, clipContextMenu.targetClipId,
                    clipContextMenu.targetLabel, clipContextMenu.targetLength)
            }
        }

        ThemedMenuSeparator {
            visible: openPianoRollAction.visible
        }

        ThemedMenuItem {
            id: cutClipAction
            text: "Cut"
            enabled: editor.canCut
            onTriggered: editor.cutSelectedClips()
        }
        ThemedMenuItem {
            id: copyClipAction
            text: "Copy"
            enabled: editor.canCopy
            onTriggered: editor.copySelectedClips()
        }
        ThemedMenuItem {
            id: pasteClipAction
            text: "Paste"
            enabled: editor.canPaste
            onTriggered: editor.pasteClips(root.transport.positionBeats, clipContextMenu.targetTrackId >= 0 ? clipContextMenu.targetTrackId : editor.selectedTrackId)
        }
        ThemedMenuItem {
            id: duplicateClipAction
            text: "Duplicate"
            enabled: editor.canDuplicate
            onTriggered: editor.duplicateSelectedClips()
        }
        // Linked pattern clips: a copy that shares the clip's notes, and back to its own notes.
        ThemedMenuItem {
            objectName: "duplicateLinkedAction"
            text: "Duplicate linked"
            visible: !!root.trackModel && clipContextMenu.visible
                     && root.trackModel.canDuplicateLinked(clipContextMenu.targetTrackId, clipContextMenu.targetClipId)
            enabled: visible
            implicitHeight: visible ? 30 : 0
            onTriggered: root.trackModel.duplicateLinked(clipContextMenu.targetTrackId, clipContextMenu.targetClipId)
        }
        ThemedMenuItem {
            objectName: "unlinkClipAction"
            text: "Unlink"
            visible: !!root.trackModel && clipContextMenu.visible
                     && root.trackModel.canUnlink(clipContextMenu.targetTrackId, clipContextMenu.targetClipId)
            enabled: visible
            implicitHeight: visible ? 30 : 0
            onTriggered: root.trackModel.unlinkClip(clipContextMenu.targetTrackId, clipContextMenu.targetClipId)
        }
        ThemedMenuItem {
            id: splitClipAction
            text: "Split at playhead"
            enabled: editor.canEditSelection && editor.canSplit(clipContextMenu.targetTrackId, clipContextMenu.targetClipId, root.transport.positionBeats)
            onTriggered: root.trackModel.splitClipAtBeat(clipContextMenu.targetTrackId, clipContextMenu.targetClipId, root.transport.positionBeats)
        }
        ThemedMenuItem {
            objectName: "mergeSelectedClips"
            text: "Merge selected clips"
            enabled: root.canMergeSelection
            onTriggered: root.trackModel.mergeSelectedClips(root.selectedClipIds)
        }
        ThemedMenuSeparator {}
        // Clip effects (restMap R2).
        ThemedMenuItem {
            objectName: "clipEffectsAction"
            text: "Clip effects…"
            enabled: !!root.trackModel && !root.recording && root.trackModel.canHaveClipEffects(clipContextMenu.targetClipId)
            onTriggered: root.openClipEffects(clipContextMenu.targetClipId)
        }
        ThemedMenuItem {
            objectName: "applyClipEffectsAction"
            text: "Apply clip effects"
            enabled: !!root.trackModel && !root.recording && !editor.applyingEffects
                     && root.trackModel.canApplyClipEffects(root.selectedClipIds)
            onTriggered: editor.applyClipEffects()
        }
        ThemedMenuItem {
            objectName: "effectsOnSelectionAction"
            text: "Effects on selection…"
            enabled: !!root.trackModel && !root.recording && root.hasTimeSelection
                     && root.trackModel.canHaveClipEffects(clipContextMenu.targetClipId)
            onTriggered: root.effectsOnSelection(clipContextMenu.targetTrackId)
        }
        ThemedMenuSeparator {}
        // Takes (restMap G11): which one the selected clips play; one undo step each.
        ThemedMenu {
            id: takesMenu
            objectName: "clipTakesMenu"
            title: clipContextMenu.targetTakeCount > 1
                   ? "Takes (" + (clipContextMenu.targetActiveTake + 1) + " of " + clipContextMenu.targetTakeCount + ")"
                   : "Takes"
            enabled: clipContextMenu.targetTakeCount > 1 && !!root.trackModel && !root.recording
            width: 190
            Instantiator {
                model: clipContextMenu.targetTakeCount > 1 ? clipContextMenu.targetTakeCount : 0
                delegate: ThemedMenuItem {
                    required property int index
                    objectName: "clipTake_" + index
                    text: "Take " + (index + 1)
                    checkable: true
                    checked: index === clipContextMenu.targetActiveTake
                    onTriggered: root.trackModel.takeAction(root.selectedClipIds, "set", index)
                }
                onObjectAdded: (index, object) => takesMenu.insertItem(index, object)
                onObjectRemoved: (index, object) => takesMenu.removeItem(object)
            }
            ThemedMenuSeparator {}
            ThemedMenuItem {
                objectName: "clipNextTakeAction"
                text: "Next take"
                shortcutText: Shortcuts.texts["timeline.nextTake"]
                onTriggered: root.trackModel.takeAction(root.selectedClipIds, "next")
            }
            ThemedMenuItem {
                objectName: "clipDeleteTakeAction"
                text: "Delete this take"
                onTriggered: root.trackModel.takeAction(root.selectedClipIds, "delete")
            }
            ThemedMenuItem {
                objectName: "clipCropTakesAction"
                text: "Crop to this take"
                onTriggered: root.trackModel.takeAction(root.selectedClipIds, "crop")
            }
            ThemedMenuSeparator {}
            ThemedMenuItem {
                objectName: "clipTakeLanesAction"
                text: "Show take lanes"
                checkable: true
                checked: clipContextMenu.targetTakeLanesShown
                onTriggered: root.trackModel.toggleTakeLanes(clipContextMenu.targetTrackId)
            }
        }
        ThemedMenuSeparator {}
        // Clip tools (restMap G14), on every selected audio clip; one undo step each.
        ThemedMenuItem {
            objectName: "clipReverseAction"
            text: "Reverse"
            enabled: !!root.trackModel && !root.recording && root.trackModel.canApplyClipTool(root.selectedClipIds)
            onTriggered: root.trackModel.applyClipTool(root.selectedClipIds, "reverse")
        }
        ThemedMenuItem {
            objectName: "clipNormaliseAction"
            text: "Normalise (peak to 0 dB)"
            enabled: !!root.trackModel && !root.recording && root.trackModel.canApplyClipTool(root.selectedClipIds)
            onTriggered: root.trackModel.applyClipTool(root.selectedClipIds, "normalise")
        }
        ThemedMenuItem {
            objectName: "clipPolarityAction"
            text: "Invert polarity"
            enabled: !!root.trackModel && !root.recording && root.trackModel.canApplyClipTool(root.selectedClipIds)
            onTriggered: root.trackModel.applyClipTool(root.selectedClipIds, "invertPolarity")
        }
        ThemedMenuSeparator {}
        ThemedMenuItem {
            id: deleteClipAction
            text: root.selectedClipIds.length > 1 ? "Delete selected clips" : "Delete"
            enabled: editor.canEditSelection
            onTriggered: {
                if (root.trackModel)
                    root.trackModel.editClips(root.selectedClipIds, "delete", 0)
            }
        }
    }

    ApplyEffectsDialog { job: editor }

    // A clip's own effects (restMap R2): the same window as a track's, for the clip's effects id.
    TrackEffectsPanel {
        id: clipEffectsWindow
        objectName: "clipEffectsPanel"
        property int clipId: -1
        readonly property var info: clipId >= 0 && root.trackModel
                                    ? (root.trackModel.clips, root.trackModel.clipEffectsInfo(clipId)) : ({})
        onInfoChanged: if (visible && info.effectsId === undefined) close()   // the clip went away
        trackModel: root.trackModel
        trackId: info.effectsId ?? -1
        trackName: (info.name ?? "") + " (clip)"
        trackType: "Clip"
        eqBands: info.eqBands ?? []
        effects: info.effects ?? []
        hasLiveInput: false
        recordDry: false
    }

    // Right-click on the ruler: a tempo / meter change from the bar under the pointer (restMap G12).
    function openRulerMenu(x, y) {
        rulerMenu.bar = root.trackModel ? root.trackModel.tempoChangeBarAt(x / root.beatWidth) : 2
        rulerMenu.beat = x / root.beatWidth
        const point = scroll.contentItem.mapToItem(root, x, y)
        rulerMenu.popup(point.x, point.y)
    }
    ThemedMenu {
        id: rulerMenu
        objectName: "rulerMenu"
        parent: root
        popupType: Popup.Item
        width: 230
        property int bar: 2
        property real beat: 0
        ThemedMenuItem {
            objectName: "addTempoChangeAction"
            text: "Tempo / meter change at bar " + rulerMenu.bar + "…"
            enabled: !!root.trackModel
            onTriggered: tempoChangeDialog.openAt(rulerMenu.bar)
        }
        ThemedMenuItem {
            objectName: "addMarkerAction"
            text: "Add marker here"
            enabled: !!root.trackModel
            onTriggered: root.trackModel.addMarker(rulerMenu.beat)
        }
        ThemedMenuItem {
            objectName: "addRegionAction"
            text: "Add region from time selection"
            enabled: !!root.trackModel && root.hasTimeSelection
            onTriggered: root.trackModel.addRegion(root.rangeStartBeat, root.rangeEndBeat)
        }
    }
    // A marker's or region's right-click menu.
    ThemedMenu {
        id: markMenu
        objectName: "markMenu"
        parent: root
        popupType: Popup.Item
        width: 160
        property int markId: -1
        property string markName: ""
        ThemedMenuItem {
            objectName: "renameMarkAction"
            text: "Rename…"
            onTriggered: markNameDialog.askFor(markMenu.markId, markMenu.markName)
        }
        ThemedMenuItem {
            objectName: "removeMarkAction"
            text: "Delete"
            onTriggered: root.trackModel.removeMark(markMenu.markId)
        }
    }
    function openMarkMenu(id, name, item, x, y) {
        markMenu.markId = id
        markMenu.markName = name
        const point = item.mapToItem(root, x, y)
        markMenu.popup(point.x, point.y)
    }
    NameDialog {
        id: markNameDialog
        namePrefix: "mark"
        renameTitle: "Rename"
        placeholder: "Name"
        property int markId: -1
        rename: (original, name) => root.trackModel.renameMark(markId, name)
        function askFor(id, name) { markId = id; ask("rename", name) }
    }
    TempoChangeDialog {
        id: tempoChangeDialog
        parent: Overlay.overlay
        anchors.centerIn: parent
        trackModel: root.trackModel
    }

    // The volume envelope's right-click menu (restMap G6).
    ThemedMenu {
        id: envelopeMenu
        objectName: "envelopeMenu"
        parent: root
        popupType: Popup.Item
        width: 180
        property var lane: null
        ThemedMenuItem {
            objectName: "envelopePlacementAction"
            text: envelopeMenu.lane && envelopeMenu.lane.overClips ? "Show in own lane" : "Show over clips"
            onTriggered: root.trackModel.setEnvelopeOverClips(envelopeMenu.lane.envelopeTrackId, !envelopeMenu.lane.overClips, envelopeMenu.lane.parameter)
        }
        ThemedMenuItem {
            objectName: "envelopeDeletePointAction"
            text: "Delete point"
            enabled: !!envelopeMenu.lane && envelopeMenu.lane.selectedPoint >= 0
            onTriggered: {
                const lane = envelopeMenu.lane, point = lane.selectedPoint
                lane.selectedPoint = -1
                root.trackModel.removeEnvelopePoint(lane.envelopeTrackId, point, lane.parameter)
            }
        }
        ThemedMenuItem {
            objectName: "envelopeBypassAction"
            text: "Bypass"
            checkable: true
            checked: !!envelopeMenu.lane && envelopeMenu.lane.bypassed
            onTriggered: {
                root.trackModel.setEnvelopeBypassed(envelopeMenu.lane.envelopeTrackId, !envelopeMenu.lane.bypassed, envelopeMenu.lane.parameter)
                checked = Qt.binding(() => !!envelopeMenu.lane && envelopeMenu.lane.bypassed)
            }
        }
    }
    // Right-click on an envelope point: the curve from it to the next point (restMap G6b).
    // The last point has no curve after it, so its shapes are greyed out.
    ThemedMenu {
        id: envelopePointMenu
        objectName: "envelopePointMenu"
        parent: root
        popupType: Popup.Item
        width: 160
        property var lane: null
        property int point: -1
        readonly property var pointData: lane && point >= 0 && point < lane.points.length ? lane.points[point] : null
        readonly property bool hasCurve: !!lane && point >= 0 && point < lane.points.length - 1
        readonly property var shapes: root.trackModel ? root.trackModel.envelopeShapes : []
        function choose(i) {
            if (lane && i < shapes.length) root.trackModel.setEnvelopePointShape(lane.envelopeTrackId, point, shapes[i].id, lane.parameter)
        }
        // One entry per shape, from the backend's list, in front of the separator.
        Instantiator {
            model: envelopePointMenu.shapes
            delegate: ThemedMenuItem {
                required property var modelData
                required property int index
                function current() { return !!envelopePointMenu.pointData && envelopePointMenu.pointData.shape === modelData.id }
                objectName: "envelopeShape_" + modelData.id
                text: modelData.name
                checkable: true
                enabled: envelopePointMenu.hasCurve
                checked: current()
                // A click toggles "checked" itself: put the binding back after choosing.
                onTriggered: { envelopePointMenu.choose(index); checked = Qt.binding(current) }
            }
            onObjectAdded: (index, object) => envelopePointMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => envelopePointMenu.removeItem(object)
        }
        ThemedMenuSeparator {}
        ThemedMenuItem {
            objectName: "envelopePointDeleteAction"
            text: "Delete point"
            onTriggered: {
                const lane = envelopePointMenu.lane, point = envelopePointMenu.point
                if (!lane) return
                lane.selectedPoint = -1
                root.trackModel.removeEnvelopePoint(lane.envelopeTrackId, point, lane.parameter)
            }
        }
    }
    // V shows / hides the selected track's volume envelope.
    Shortcut {
        sequence: Shortcuts.keys["timeline.envelope"]
        enabled: root.visible && !root.editingText && !!root.trackModel && root.trackModel.selectedTrackId >= 0
        autoRepeat: false
        onActivated: root.trackModel.toggleEnvelopeShown(root.trackModel.selectedTrackId)
    }
    // Next take on the selected clips (restMap G11; Ctrl+T by default).
    Shortcut {
        sequence: Shortcuts.keys["timeline.nextTake"]
        enabled: root.visible && !root.editingText && !!root.trackModel && !root.recording && root.selectedClipIds.length > 0
        autoRepeat: false
        onActivated: root.trackModel.takeAction(root.selectedClipIds, "next")
    }

    Connections {
        target: root.transport
        function onWentToStart() {
            root.followPlayhead = true
            root.goingToStart = true
            scroll.contentX = 0
        }
        function onTransportChanged() {
            if (root.goingToStart && root.playhead > scroll.width) return
            root.goingToStart = false
            const returnedToStart = root.playhead === 0 && root.lastTransportPlayhead > 0
            if (returnedToStart && (!root.playing || root.followPlayhead)) {
                scroll.contentX = 0
                if (!root.playing) root.followPlayhead = true
            } else if (root.followPlayhead)
                scroll.contentX = editor.followScroll(scroll.contentX, scroll.width, scroll.contentWidth, root.playhead, root.playing)
            root.lastTransportPlayhead = root.playhead
        }
    }

    Rectangle { anchors.fill: parent; color: Theme.windowBg }
    // Same wheel rules as the rest of the app: wheel = scroll the tracks, Shift = scroll
    // in time, Ctrl = zoom at the cursor. Vertical steps match the track list.
    WheelHandler {
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        blocking: true
        target: null
        onWheel: event => {
            const pixels = event.pixelDelta.y !== 0
            const delta = pixels ? event.pixelDelta.y : event.angleDelta.y
            if (event.modifiers & Qt.ControlModifier)
                root.zoomAtCursor(Math.pow(1.12, (pixels ? event.angleDelta.y : delta) / 120), point.position.x)
            else if (event.modifiers & Qt.ShiftModifier) root.scrollHorizontally(-delta)
            else root.scrollVertically(-(pixels ? delta : delta * 0.75))
        }
    }
    WheelHandler {
        orientation: Qt.Horizontal
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        blocking: true
        target: null
        onWheel: event => root.scrollHorizontally(-(event.pixelDelta.x !== 0 ? event.pixelDelta.x : event.angleDelta.x))
    }

    Flickable {
        id: scroll
        objectName: "timelineScroll"
        anchors.fill: parent
        clip: true
        contentWidth: root.contentWidth
        contentHeight: Math.max(height, root.rulerHeight + root.rowsHeight)
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.HorizontalFlick
        interactive: false

        Rectangle { x: 0; y: 0; width: root.contentWidth; height: root.rulerHeight; color: Theme.timeline.ruler }
        Repeater {
            model: editor.tempoChanging ? 0 : root.visibleBarCount
            delegate: Item {
                x: (root.firstVisibleBar + index * root.barLabelStride) * root.barWidth
                y: 0
                width: root.barWidth
                height: scroll.contentHeight
                Rectangle { width: 1; height: parent.height; color: Theme.timeline.rulerBarLine }
                Text {
                    x: 7; y: 9
                    text: editor.barLabel(root.firstVisibleBar + index * root.barLabelStride)
                    color: Theme.timeline.rulerLabel
                    font.pixelSize: Theme.bodySize
                }
            }
        }

        Repeater {
            model: root.laneCount
            delegate: Rectangle {
                readonly property bool isSelected: !!root.trackModel && root.trackModel.selectedRow === index
                x: 0
                y: root.rulerHeight + root.rowTop(index) + root.dragOffset(index)
                Behavior on y {
                    enabled: root.draggedRow >= 0 && index !== root.draggedRow
                    NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
                }
                width: root.contentWidth
                height: root.rowHeight(index)
                visible: height > 0                         // a track in a collapsed folder has no row
                color: isSelected ? Theme.timeline.laneSelected : (index % 2 ? Theme.timeline.laneAlt : Theme.timeline.lane)
                border.color: isSelected ? Theme.timeline.laneSelectedBorder : Theme.timeline.laneBorder
            }
        }

        // Beat ticks along the bottom of the ruler (the bar lines run through it already).
        Repeater {
            model: editor.tempoChanging ? 0 : root.visibleBeatCount
            delegate: Rectangle {
                readonly property real beatNumber: root.firstVisibleBeat + index * root.beatGridStride
                visible: !editor.isBarLine(beatNumber * root.gridStepBeats, editor.beatsPerBar)
                x: beatNumber * root.gridUnitWidth
                y: root.rulerHeight - height
                width: 1; height: 6
                color: Theme.timeline.rulerBarLine
            }
        }
        // Draw beat dividers over the lane backgrounds so every track shows the grid.
        Repeater {
            model: root.trackModel
            delegate: Rectangle {
                required property int index
                required property int trackId
                required property string trackColour   // "" = none
                objectName: "timelineLaneColour" + trackId
                x: 0; y: root.rulerHeight + root.rowTop(index) + root.dragOffset(index)
                Behavior on y {
                    enabled: root.draggedRow >= 0 && index !== root.draggedRow
                    NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
                }
                width: 3; height: root.rowHeight(index)
                color: trackColour.length > 0 ? trackColour : "transparent"
                z: 2
            }
        }
        // The grid with tempo or meter changes: bar lines with their labels, ticks and lane lines.
        Repeater {
            objectName: "tempoGridLines"
            model: root.tempoGridLines
            delegate: Item {
                required property var modelData
                x: modelData.beat * root.beatWidth
                y: 0; width: 1; height: scroll.contentHeight
                z: 1
                Rectangle {
                    visible: parent.modelData.isBar
                    width: 1; height: root.rulerHeight
                    color: Theme.timeline.rulerBarLine
                }
                Rectangle {
                    visible: !parent.modelData.isBar
                    y: root.rulerHeight - height; width: 1; height: 6
                    color: Theme.timeline.rulerBarLine
                }
                Text {
                    visible: parent.modelData.label
                    x: 7; y: 9
                    text: editor.barLabel(parent.modelData.bar)
                    color: Theme.timeline.rulerLabel
                    font.pixelSize: Theme.bodySize
                }
                Rectangle {
                    y: root.rulerHeight; width: 1; height: parent.height - root.rulerHeight
                    color: parent.modelData.isBar ? Theme.timeline.gridBar : Theme.timeline.gridBeat
                }
            }
        }
        Repeater {
            model: editor.tempoChanging ? 0 : root.visibleBeatCount
            delegate: Rectangle {
                property real beatNumber: root.firstVisibleBeat + index * root.beatGridStride
                x: beatNumber * root.gridUnitWidth
                y: root.rulerHeight
                width: 1
                height: scroll.contentHeight - root.rulerHeight
                color: editor.isBarLine(beatNumber * root.gridStepBeats, editor.beatsPerBar) ? Theme.timeline.gridBar : Theme.timeline.gridBeat
                z: 1
            }
        }

        // Only actual clips from the project model are drawn in the arrangement.
        Repeater {
            model: root.trackModel ? root.trackModel.clips : []
            delegate: Rectangle {
                id: clipItem
                required property int clipId
                required property int laneIndex
                required property int trackId
                required property real startBeat
                required property real lengthBeats
                required property string label
                required property bool effectsPrinted
                required property string trackColour   // "" = none: the clip is drawn in the neutral grey
                readonly property color baseColour: trackColour.length > 0 ? trackColour : Theme.timeline.clipNeutral
                readonly property bool isSelected: preview.selected ?? false
                // On the selected track: drawn a little lighter, like its lane.
                readonly property bool onSelectedTrack: !!root.trackModel && root.trackModel.selectedRow === (preview.laneIndex ?? laneIndex)
                required property bool isRecorded
                required property var notes
                required property bool reversed
                required property bool polarityInverted
                required property bool hasEffects
                required property real fadeInBeats
                required property real fadeOutBeats
                required property int takeCount
                required property int activeTake
                required property bool hiddenInFolder
                required property bool linked   // shares its notes with other clips
                visible: !hiddenInFolder
                // Fade handle drags (restMap G8): the dragged length in beats, -1 when not dragging.
                property real dragFadeIn: -1
                property real dragFadeOut: -1
                readonly property real shownFadeIn: dragFadeIn >= 0 ? dragFadeIn : fadeInBeats
                readonly property real shownFadeOut: dragFadeOut >= 0 ? dragFadeOut : fadeOutBeats
                objectName: "clipBlock" + clipId
                readonly property var preview: editor.previews[String(clipId)] ?? ({})
                x: (preview.startBeat ?? startBeat) * root.beatWidth + 4
                y: root.rulerHeight + root.rowTop(preview.laneIndex ?? laneIndex) + root.clipTop + root.dragOffset(preview.laneIndex ?? laneIndex)
                Behavior on y {
                    enabled: root.draggedRow >= 0 && (preview.laneIndex ?? laneIndex) !== root.draggedRow
                    NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
                }
                width: Math.max(4, (preview.lengthBeats ?? lengthBeats) * root.beatWidth - 8)
                height: root.clipHeightAt(preview.laneIndex ?? laneIndex)
                radius: Theme.controlRadius
                color: Qt.darker(baseColour, onSelectedTrack ? 2.1 : 2.4)
                border.color: isSelected ? Theme.accent : baseColour
                border.width: isSelected ? 2 : 1
                z: 3
                // The name bar: the clip's colour, brighter while the clip is selected.
                Rectangle {
                    objectName: "clipNameBar" + clipItem.clipId
                    x: clipItem.border.width; y: clipItem.border.width
                    width: Math.max(0, clipItem.width - 2 * clipItem.border.width)
                    height: root.clipBarHeight - clipItem.border.width
                    color: clipItem.isSelected ? Qt.darker(clipItem.baseColour, 1.15) : Qt.darker(clipItem.baseColour, 1.6)
                }
                Text {
                    anchors.left: parent.left; anchors.leftMargin: 12
                    y: 0; height: root.clipBarHeight
                    verticalAlignment: Text.AlignVCenter
                    text: label + (clipItem.effectsPrinted ? "" : " · Dry") + (clipItem.reversed ? " · Reversed" : "")
                          + (clipItem.polarityInverted ? " · Ø" : "") + (clipItem.linked ? " · Linked" : "")
                          + (clipItem.takeCount > 1 ? " · Take " + (clipItem.activeTake + 1) + "/" + clipItem.takeCount : ""); color: Theme.timeline.clipLabel; font.pixelSize: Theme.captionSize
                    elide: Text.ElideRight
                    width: Math.max(0, parent.width - 24 - (clipItem.hasEffects ? 28 : 0))
                }
                // Clip effects badge (restMap R2): click it to open them.
                Rectangle {
                    objectName: "clipEffectsBadge" + clipItem.clipId
                    visible: clipItem.hasEffects
                    anchors.right: parent.right; anchors.rightMargin: 12
                    anchors.top: parent.top; anchors.topMargin: 2
                    width: 24; height: 13; radius: 3
                    color: Theme.accentBg
                    border.color: Theme.accent
                    z: 2
                    Text { anchors.centerIn: parent; text: "FX"; color: Theme.accent; font.pixelSize: Theme.microSize; font.bold: true }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.openClipEffects(clipItem.clipId)
                        ToolTip.visible: containsMouse; ToolTip.delay: 450
                        ToolTip.text: "This clip has its own effects: click to open them"
                        hoverEnabled: true
                    }
                }
                Canvas {
                    id: waveform
                    objectName: "clipWaveform" + clipItem.clipId
                    // The drawn strip is two views wide and starts on a whole-view step, so while
                    // scrolling it just moves with the clip; new peaks are fetched (and painted)
                    // only when the view crosses a step, not on every frame (plan 5.3).
                    readonly property real step: Math.max(1, scroll.width)
                    readonly property bool onScreen: clipItem.x < scroll.contentX + scroll.width
                                                     && clipItem.x + clipItem.width > scroll.contentX
                    x: Math.max(0, Math.floor((scroll.contentX - clipItem.x) / step) * step)
                    y: root.clipBarHeight + 2
                    width: onScreen ? Math.max(0, Math.min(clipItem.width - x, 2 * step)) : 0
                    height: Math.max(0, clipItem.height - root.clipBarHeight - 4)
                    property var peaks: width > 0 && root.trackModel
                        ? root.trackModel.clipWaveform(clipItem.trackId, clipItem.clipId, Math.ceil(width),
                            x / clipItem.width, Math.min(1, (x + width) / clipItem.width)) : []
                    onPeaksChanged: requestPaint()
                    onHeightChanged: requestPaint()
                    onPaint: {
                        const ctx = getContext("2d")
                        ctx.clearRect(0, 0, width, height)
                        ctx.strokeStyle = Theme.timeline.waveform
                        ctx.lineWidth = 1
                        ctx.beginPath()
                        for (let i = 0; i < peaks.length; ++i) {
                            const px = (i + 0.5) * width / peaks.length
                            ctx.moveTo(px, height * (0.5 - Math.min(1, peaks[i][1]) * 0.48))
                            ctx.lineTo(px, height * (0.5 - Math.max(-1, peaks[i][0]) * 0.48) + 1)
                        }
                        ctx.stroke()
                    }
                }
                // Fades (restMap G8): the part a fade turns down is shaded above its curve.
                Repeater {
                    model: clipItem.isRecorded ? [false, true] : []
                    delegate: Canvas {
                        id: fadeCurve
                        required property bool modelData
                        readonly property bool atEnd: modelData
                        objectName: (atEnd ? "clipFadeOutCurve" : "clipFadeInCurve") + clipItem.clipId
                        readonly property real beats: atEnd ? clipItem.shownFadeOut : clipItem.shownFadeIn
                        width: Math.min(clipItem.width, Math.max(0, beats * root.beatWidth))
                        height: clipItem.height
                        x: atEnd ? clipItem.width - width : 0
                        visible: width >= 1
                        onPaint: {
                            const ctx = getContext("2d")
                            ctx.clearRect(0, 0, width, height)
                            const steps = Math.max(2, Math.ceil(width / 3))
                            const yAt = i => {
                                const t = i / steps
                                return height * (1 - Math.sin(Math.PI / 2 * (atEnd ? 1 - t : t)))
                            }
                            ctx.beginPath()
                            ctx.moveTo(0, 0)
                            for (let i = 0; i <= steps; ++i) ctx.lineTo(i * width / steps, yAt(i))
                            ctx.lineTo(width, 0)
                            ctx.closePath()
                            ctx.fillStyle = Qt.rgba(0, 0, 0, 0.35)
                            ctx.fill()
                            ctx.beginPath()
                            for (let i = 0; i <= steps; ++i) {
                                if (i === 0) ctx.moveTo(0, yAt(0)); else ctx.lineTo(i * width / steps, yAt(i))
                            }
                            ctx.strokeStyle = Theme.timeline.waveform
                            ctx.lineWidth = 1
                            ctx.stroke()
                        }
                        onWidthChanged: requestPaint()
                        onHeightChanged: requestPaint()
                    }
                }
                // Outlines of the pattern's notes. Vertical scale fits the clip's own
                // pitch range; only the visible part of the clip is painted (like the waveform).
                Canvas {
                    id: noteOutlines
                    objectName: "clipNotes" + clipItem.clipId
                    visible: !clipItem.isRecorded && clipItem.notes.length > 0
                    x: Math.max(0, scroll.contentX - clipItem.x)
                    y: root.clipBarHeight + 2
                    width: visible ? Math.max(0, Math.min(clipItem.width - x, scroll.width)) : 0
                    height: Math.max(0, clipItem.height - root.clipBarHeight - 5)
                    // Left-edge trim previews keep notes fixed in time; moves carry them along.
                    readonly property real trimShift: root.editOperation === "trimStart"
                        ? (clipItem.preview.startBeat ?? clipItem.startBeat) - clipItem.startBeat : 0
                    readonly property real visibleLength: clipItem.preview.lengthBeats ?? clipItem.lengthBeats
                    readonly property color noteColour: Qt.lighter(clipItem.baseColour, 1.7)
                    onPaint: {
                        const ctx = getContext("2d")
                        ctx.clearRect(0, 0, width, height)
                        const preview = editor.notePreview(clipItem.notes, trimShift, visibleLength)
                        if (preview.notes.length === 0) return
                        const rowH = height / preview.rows
                        const barH = Math.max(1.5, Math.min(6, rowH - 1))
                        ctx.fillStyle = Qt.rgba(noteColour.r, noteColour.g, noteColour.b, 0.55)
                        ctx.strokeStyle = noteColour
                        ctx.lineWidth = 1
                        for (const n of preview.notes) {
                            // Clip-local x (the block is drawn 4px right of its start beat)
                            const x0 = Math.max(0, n.start * root.beatWidth - 4) - x
                            const x1 = Math.min(clipItem.width, (n.start + n.length) * root.beatWidth - 4) - x
                            if (x1 <= 0 || x0 >= width) continue
                            const ny = n.row * rowH + (rowH - barH) / 2
                            const w = Math.max(2, x1 - x0)
                            ctx.fillRect(x0, ny, w, barH)
                            ctx.strokeRect(Math.round(x0) + 0.5, Math.round(ny) + 0.5, Math.max(1, Math.round(w) - 1), Math.max(1, Math.round(barH) - 1))
                        }
                    }
                    onWidthChanged: requestPaint()
                    onHeightChanged: requestPaint()
                    onXChanged: requestPaint()
                    onTrimShiftChanged: requestPaint()
                    onVisibleLengthChanged: requestPaint()
                    onNoteColourChanged: requestPaint()
                    Connections {
                        target: clipItem
                        function onNotesChanged() { noteOutlines.requestPaint() }
                    }
                    Connections {
                        target: root
                        function onBeatWidthChanged() { noteOutlines.requestPaint() }
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    cursorShape: pressedButtons & Qt.LeftButton ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                    property real pointerStartX: 0
                    property real originalBeat: 0
                    property int originalLane: 0
                    onPressed: mouse => {
                        if (mouse.button === Qt.LeftButton && (mouse.modifiers & Qt.ShiftModifier)) {
                            const point = mapToItem(scroll.contentItem, mouse.x, mouse.y)
                            root.beginSelection(point.x, point.y-root.rulerHeight, true)
                            return
                        }
                        editor.selectClip(clipItem.trackId, clipItem.clipId,
                            mouse.button === Qt.LeftButton && !!(mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)),
                            true)
                        root.forceActiveFocus()
                        pointerStartX = mapToItem(scroll.contentItem, mouse.x, mouse.y).x
                        originalBeat = clipItem.startBeat; originalLane = clipItem.laneIndex
                        if (mouse.button === Qt.LeftButton && !(mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier))) {
                            editor.beginEdit("move")
                        }
                    }
                    onPositionChanged: mouse => {
                        if (root.selecting && root.clipSelectionDrag) {
                            const point = mapToItem(scroll.contentItem, mouse.x, mouse.y)
                            root.updateSelection(point.x, point.y-root.rulerHeight)
                            return
                        }
                        if (!(pressedButtons & Qt.LeftButton) || root.recording || (mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier))) return
                        const delta = mapToItem(scroll.contentItem, mouse.x, mouse.y).x - pointerStartX
                        const pointerY = mapToItem(scroll.contentItem, mouse.x, mouse.y).y
                        editor.updateGroupLane(root.rowAt(pointerY-root.rulerHeight)-originalLane)
                        const verticalOnly = root.editLaneDelta !== 0 && Math.abs(delta) < Qt.styleHints.startDragDistance
                        editor.updateDrag(originalBeat, delta / root.beatWidth, verticalOnly)
                    }
                    onReleased: mouse => {
                        if (mouse.button === Qt.LeftButton) {
                            if (root.selecting) root.finishSelection()
                            else editor.commitGroupEdit()
                        }
                    }
                    onCanceled: { editor.cancelEdit(); editor.cancelSelection() }
                    onClicked: mouse => {
                        if (mouse.button !== Qt.RightButton) return
                        clipContextMenu.targetTrackId = clipItem.trackId
                        clipContextMenu.targetClipId = clipItem.clipId
                        clipContextMenu.targetStart = clipItem.startBeat
                        clipContextMenu.targetLength = clipItem.lengthBeats
                        clipContextMenu.targetIsRecorded = clipItem.isRecorded
                        clipContextMenu.targetLabel = clipItem.label
                        clipContextMenu.targetTakeCount = clipItem.takeCount
                        clipContextMenu.targetActiveTake = clipItem.activeTake
                        clipContextMenu.targetTakeLanesShown = root.trackModel.takeLanesShown(clipItem.trackId)
                        const position = mapToItem(root, mouse.x, mouse.y)
                        clipContextMenu.popup(position.x, position.y)
                    }
                    onDoubleClicked: mouse => {
                        if (mouse.button === Qt.LeftButton && !clipItem.isRecorded) {
                            root.openPianoRollRequested(clipItem.trackId, clipItem.clipId,
                                clipItem.label, clipItem.lengthBeats)
                        }
                    }
                }
                Rectangle {
                    anchors.left: parent.left; anchors.top: parent.top; anchors.bottom: parent.bottom
                    width: 8; radius: 3; color: leftTrim.containsMouse ? Theme.accent : Theme.timeline.trimHandle
                    MouseArea {
                        id: leftTrim
                        objectName: "clipLeftTrim" + clipItem.clipId
                        anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.LeftButton
                        cursorShape: Qt.SizeHorCursor
                        property real pointerStart: 0
                        property real originalStart: 0
                        property real originalEnd: 0
                        onPressed: mouse => {
                            editor.selectClip(clipItem.trackId, clipItem.clipId, false, true)
                            pointerStart = mapToItem(scroll.contentItem, mouse.x, mouse.y).x
                            originalStart = clipItem.startBeat
                            editor.beginEdit("trimStart")
                        }
                        onPositionChanged: mouse => {
                            if (!pressed || root.recording) return
                            const delta = (mapToItem(scroll.contentItem, mouse.x, mouse.y).x - pointerStart) / root.beatWidth
                            editor.updateDrag(originalStart, delta)
                        }
                        onReleased: editor.commitGroupEdit()
                        onCanceled: { editor.cancelEdit() }
                        ToolTip.visible: containsMouse; ToolTip.text: "Drag to trim the start"
                    }
                }
                // The top edge: drag it up or down for the clip's own gain. Audio clips only (gain
                // does nothing to notes); one undo step per drag.
                Rectangle {
                    x: 8; y: 0; z: 3
                    visible: clipItem.isRecorded
                    width: Math.max(0, clipItem.width - 16); height: 4
                    color: gainArea.containsMouse || gainArea.pressed ? Theme.accent : "transparent"
                    MouseArea {
                        id: gainArea
                        objectName: "clipGainEdge" + clipItem.clipId
                        anchors.fill: parent
                        hoverEnabled: true; acceptedButtons: Qt.LeftButton
                        cursorShape: Qt.SizeVerCursor
                        property real pointerStart: 0
                        property real original: 0
                        property real gainDb: 0
                        property bool stepStarted: false
                        function read() { gainDb = root.trackModel ? root.trackModel.clipGain(clipItem.trackId, clipItem.clipId) : 0 }
                        onEntered: read()
                        onPressed: mouse => {
                            if (mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)) { mouse.accepted = false; return }
                            editor.selectClip(clipItem.trackId, clipItem.clipId, false, true)
                            read()
                            pointerStart = mapToItem(root, mouse.x, mouse.y).y
                            original = gainDb
                            stepStarted = false
                        }
                        onPositionChanged: mouse => {
                            if (!pressed) return
                            const before = gainDb
                            editor.dragClipGain(clipItem.trackId, clipItem.clipId, original,
                                                pointerStart - mapToItem(root, mouse.x, mouse.y).y, stepStarted)
                            read()
                            if (gainDb !== before) stepStarted = true
                        }
                        onDoubleClicked: { editor.resetClipGain(clipItem.trackId, clipItem.clipId); read() }
                        ToolTip.visible: containsMouse || pressed; ToolTip.delay: pressed ? 0 : 450
                        ToolTip.text: editor.clipGainText(gainDb)
                    }
                }
                // Fade handles (restMap G8) in the top corners, at the end of each fade: drag them
                // sideways to set the fade. Audio clips only; one undo step per drag.
                Repeater {
                    model: clipItem.isRecorded ? [false, true] : []
                    delegate: Rectangle {
                        id: fadeHandle
                        required property bool modelData
                        readonly property bool atEnd: modelData
                        readonly property real fadePixels: (atEnd ? clipItem.shownFadeOut : clipItem.shownFadeIn) * root.beatWidth
                        width: 8; height: 8; radius: 2
                        y: 0; z: 4
                        x: atEnd ? Math.max(8, Math.min(clipItem.width - 16, clipItem.width - 16 - fadePixels))
                                 : Math.max(8, Math.min(clipItem.width - 16, 8 + fadePixels))
                        color: fadeArea.containsMouse || fadeArea.pressed ? Theme.accent : Theme.timeline.trimHandle
                        MouseArea {
                            id: fadeArea
                            objectName: (fadeHandle.atEnd ? "clipFadeOutHandle" : "clipFadeInHandle") + clipItem.clipId
                            anchors.fill: parent; anchors.margins: -3
                            hoverEnabled: true; acceptedButtons: Qt.LeftButton
                            cursorShape: Qt.SizeHorCursor
                            property real pointerStart: 0
                            property real original: 0
                            property bool moved: false
                            function dragged(mouse) {
                                const delta = (mapToItem(scroll.contentItem, mouse.x, mouse.y).x - pointerStart) / root.beatWidth
                                const other = fadeHandle.atEnd ? clipItem.fadeInBeats : clipItem.fadeOutBeats
                                return editor.fadeLength(original + (fadeHandle.atEnd ? -delta : delta), other,
                                                         clipItem.lengthBeats)
                            }
                            onPressed: mouse => {
                                editor.selectClip(clipItem.trackId, clipItem.clipId, false, true)
                                pointerStart = mapToItem(scroll.contentItem, mouse.x, mouse.y).x
                                original = fadeHandle.atEnd ? clipItem.fadeOutBeats : clipItem.fadeInBeats
                                moved = false
                            }
                            onPositionChanged: mouse => {
                                if (!pressed || root.recording) return
                                moved = true
                                if (fadeHandle.atEnd) clipItem.dragFadeOut = dragged(mouse)
                                else clipItem.dragFadeIn = dragged(mouse)
                            }
                            onReleased: mouse => {
                                const beats = dragged(mouse)
                                clipItem.dragFadeIn = -1; clipItem.dragFadeOut = -1
                                if (moved && !root.recording && root.trackModel)
                                    root.trackModel.setClipFade(clipItem.trackId, clipItem.clipId, fadeHandle.atEnd, beats)
                            }
                            onCanceled: { clipItem.dragFadeIn = -1; clipItem.dragFadeOut = -1 }
                            ToolTip.visible: containsMouse && !pressed; ToolTip.delay: 450
                            ToolTip.text: fadeHandle.atEnd ? "Drag to set the fade-out" : "Drag to set the fade-in"
                        }
                    }
                }
                Rectangle {
                    id: resizeGrip
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.right: parent.right
                    width: 8
                    color: resizeArea.containsMouse ? Theme.accent : Theme.timeline.trimHandle
                    radius: 3
                    MouseArea {
                        id: resizeArea
                        objectName: "clipRightTrim" + clipItem.clipId
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton
                        cursorShape: Qt.SizeHorCursor
                        property real pointerStartX: 0
                        property real lengthStart: 0

                        function updatePreview(mouseX) {
                            const pointerX = mapToItem(scroll.contentItem, mouseX, height / 2).x
                            const delta = (pointerX - pointerStartX) / root.beatWidth
                            editor.updateDrag(lengthStart, delta)
                        }

                        onPressed: mouse => {
                            editor.selectClip(clipItem.trackId, clipItem.clipId, false, true)
                            pointerStartX = mapToItem(scroll.contentItem, mouse.x, mouse.y).x
                            lengthStart = editor.clipEndBeat(clipItem.trackId, clipItem.clipId)
                            editor.beginEdit("resize")
                        }
                        onPositionChanged: mouse => {
                            if (pressed)
                                updatePreview(mouse.x)
                        }
                        onReleased: mouse => {
                            updatePreview(mouse.x)
                            editor.commitGroupEdit()
                        }
                        onCanceled: { editor.cancelEdit() }
                        ToolTip.visible: containsMouse
                        ToolTip.text: root.snapStepBeats > 0 ? "Drag to trim or extend on the snap grid" : "Drag to trim or extend freely"
                        ToolTip.delay: 450
                    }
                }
            }
        }

        MouseArea {
            objectName: "timelineRuler"
            x: 0; y: 0; width: root.contentWidth; height: root.rulerHeight; z: 3
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onPressed: mouse => {
                if (mouse.button === Qt.RightButton) { root.openRulerMenu(mouse.x, mouse.y); return }
                editor.seek(mouse.x / root.beatWidth)
            }
            onPositionChanged: mouse => { if (pressed && (pressedButtons & Qt.LeftButton)) editor.seek(mouse.x / root.beatWidth) }
            cursorShape: Qt.PointingHandCursor
        }
        // Regions: a band over the ruler with its name; drag the name to move it, click it to
        // go to its start, right-click it to rename or delete it.
        Repeater {
            model: root.trackModel ? root.trackModel.regions : []
            delegate: Rectangle {
                id: regionBand
                required property var modelData
                objectName: "region" + modelData.id
                property real dragBeats: 0
                x: (modelData.startBeat + dragBeats) * root.beatWidth
                y: 0; z: 4
                width: Math.max(2, (modelData.endBeat - modelData.startBeat) * root.beatWidth)
                height: root.rulerHeight
                color: Theme.timeline.region
                Rectangle { width: 1; height: parent.height; color: Theme.timeline.regionLabel }
                Text {
                    id: regionName
                    x: 4; y: 0
                    text: regionBand.modelData.name
                    color: Theme.timeline.regionLabel
                    font.pixelSize: Theme.microSize; font.bold: true
                    width: Math.min(implicitWidth, regionBand.width - 6)
                    elide: Text.ElideRight
                }
                MouseArea {
                    objectName: "regionHandle" + regionBand.modelData.id
                    x: 0; y: 0; width: Math.max(regionName.width + 8, 12); height: 12
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    cursorShape: Qt.SizeHorCursor
                    property real pressX: 0
                    onPressed: mouse => {
                        if (mouse.button === Qt.RightButton) { root.openMarkMenu(regionBand.modelData.id, regionBand.modelData.name, this, mouse.x, mouse.y); return }
                        pressX = mapToItem(scroll.contentItem, mouse.x, 0).x
                    }
                    onPositionChanged: mouse => { if (pressed) regionBand.dragBeats = (mapToItem(scroll.contentItem, mouse.x, 0).x - pressX) / root.beatWidth }
                    onReleased: mouse => {
                        if (mouse.button !== Qt.LeftButton) return
                        const moved = regionBand.dragBeats
                        regionBand.dragBeats = 0
                        if (root.trackModel.isMarkDrag(moved * root.beatWidth)) root.trackModel.moveMark(regionBand.modelData.id, regionBand.modelData.startBeat + moved)
                        else editor.seek(regionBand.modelData.startBeat)
                    }
                    ToolTip.visible: containsMouse && !pressed
                    ToolTip.text: regionBand.modelData.name + ". Click to go there, drag to move, right-click to rename or delete"
                    ToolTip.delay: 450
                    hoverEnabled: true
                }
            }
        }
        // Markers: a line through the ruler and a flag with the name; the same gestures.
        Repeater {
            model: root.trackModel ? root.trackModel.markers : []
            delegate: Item {
                id: markerFlag
                required property var modelData
                objectName: "marker" + modelData.id
                property real dragBeats: 0
                x: (modelData.beat + dragBeats) * root.beatWidth
                y: 0; z: 5
                width: flag.width; height: root.rulerHeight
                Rectangle { width: 1; height: parent.height; color: Theme.timeline.marker }
                Rectangle {
                    id: flag
                    y: 0; width: markerName.implicitWidth + 8; height: 12
                    color: Theme.timeline.marker
                    Text {
                        id: markerName
                        anchors.centerIn: parent
                        text: markerFlag.modelData.name
                        color: Theme.timeline.markerText
                        font.pixelSize: Theme.microSize; font.bold: true
                    }
                }
                MouseArea {
                    objectName: "markerHandle" + markerFlag.modelData.id
                    anchors.fill: flag
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    cursorShape: Qt.SizeHorCursor
                    hoverEnabled: true
                    property real pressX: 0
                    onPressed: mouse => {
                        if (mouse.button === Qt.RightButton) { root.openMarkMenu(markerFlag.modelData.id, markerFlag.modelData.name, this, mouse.x, mouse.y); return }
                        pressX = mapToItem(scroll.contentItem, mouse.x, 0).x
                    }
                    onPositionChanged: mouse => { if (pressed) markerFlag.dragBeats = (mapToItem(scroll.contentItem, mouse.x, 0).x - pressX) / root.beatWidth }
                    onReleased: mouse => {
                        if (mouse.button !== Qt.LeftButton) return
                        const moved = markerFlag.dragBeats
                        markerFlag.dragBeats = 0
                        if (root.trackModel.isMarkDrag(moved * root.beatWidth)) root.trackModel.moveMark(markerFlag.modelData.id, markerFlag.modelData.beat + moved)
                        else editor.seek(markerFlag.modelData.beat)
                    }
                    ToolTip.visible: containsMouse && !pressed
                    ToolTip.text: markerFlag.modelData.name + ". Click to go there, drag to move, right-click to rename or delete"
                    ToolTip.delay: 450
                }
            }
        }
        // Tempo and meter changes on the ruler (restMap G12): click one to edit or remove it.
        Repeater {
            model: root.tempoChanges
            delegate: Rectangle {
                id: marker
                required property var modelData
                objectName: "tempoChangeMarker" + modelData.bar
                x: modelData.beat * root.beatWidth + 1
                y: root.rulerHeight - 6 - height
                z: 4
                width: markerText.implicitWidth + 8
                height: 14
                radius: 3
                color: Theme.accent
                Text {
                    id: markerText
                    anchors.centerIn: parent
                    text: Math.round(marker.modelData.bpm * 100) / 100 + "  " + marker.modelData.numerator + "/" + marker.modelData.denominator
                    color: Theme.text
                    font.pixelSize: Theme.microSize
                    font.bold: true
                }
                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: tempoChangeDialog.openAt(marker.modelData.bar)
                    ToolTip.visible: containsMouse
                    ToolTip.text: "From bar " + marker.modelData.bar + ": " + marker.modelData.bpm + " BPM, "
                                  + marker.modelData.numerator + "/" + marker.modelData.denominator + ". Click to edit"
                    ToolTip.delay: 450
                }
            }
        }

        // Dragging selects a range, and the playhead follows the pointer (also while playing)
        // and stays where the mouse is let go; a click puts it there.
        // Shift-drag box-selects clips and leaves the playhead alone. Navigation is through the
        // scrollbars, not by dragging the arrangement background.
        MouseArea {
            objectName: "timelineBackground"
            x: 0; y: root.rulerHeight; width: root.contentWidth; height: scroll.contentHeight - root.rulerHeight; z: 1
            acceptedButtons: Qt.LeftButton
            onPressed: mouse => {
                const lane = root.rowAt(mouse.y)
                if (root.trackModel && lane >= 0 && lane < root.trackModel.count) {
                    root.trackModel.selectTrack(root.trackModel.trackIdAt(lane))
                }
                const clips = !!(mouse.modifiers & Qt.ShiftModifier)
                root.beginSelection(mouse.x, mouse.y, clips)
                if (!clips) editor.seek(mouse.x / root.beatWidth)
            }
            onPositionChanged: mouse => {
                if (!pressed) return
                root.updateSelection(mouse.x, mouse.y)
                if (!root.clipSelectionDrag) editor.seek(Math.max(0, mouse.x) / root.beatWidth)
            }
            onReleased: root.finishSelection()
            onCanceled: { editor.cancelSelection() }
            onDoubleClicked: mouse => editor.createClipAt(mouse.x / root.beatWidth, root.rowAt(mouse.y))
        }
        Rectangle {
            objectName: "timelineSelection"
            x: Math.min(root.selectionStartX, root.selectionEndX)
            y: root.rulerHeight + Math.min(root.selectionStartY, root.selectionEndY)
            width: Math.abs(root.selectionEndX-root.selectionStartX)
            height: Math.max(1,Math.abs(root.selectionEndY-root.selectionStartY))
            visible: root.clipSelectionDrag && root.selecting && width>2
            color: Theme.timeline.selectionBox; border.color: Theme.accent; z: 2
        }
        Rectangle {
            objectName: "timelineTimeRange"
            x: root.rangeStartBeat*root.beatWidth; y: root.rulerHeight
            width: Math.max(0,root.rangeEndBeat-root.rangeStartBeat)*root.beatWidth
            height: scroll.contentHeight-root.rulerHeight
            visible: width>0
            color: Theme.timeline.timeRange; border.color: Theme.accent; z: 2
        }

        // Take lanes: under a track, one lane per take of its clips. Click a take to
        // play it for its whole clip; drag across it to play it over just that stretch (comping).
        Repeater {
            model: root.trackModel
            delegate: Item {
                id: takeRow
                required property int index
                required property int trackId
                required property bool hiddenInFolder
                readonly property int lanes: root.trackModel && index >= 0 && index < root.trackModel.takeLaneCounts.length
                                             ? root.trackModel.takeLaneCounts[index] : 0
                objectName: "takeLanes" + trackId
                visible: lanes > 0 && !hiddenInFolder
                x: 0
                y: root.rulerHeight + root.rowTop(index) + root.trackHeightAt(index) + root.dragOffset(index)
                Behavior on y {
                    enabled: root.draggedRow >= 0 && index !== root.draggedRow
                    NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
                }
                width: root.contentWidth
                height: root.takeLanesHeightAt(index)
                z: 2.5
                Repeater {
                    model: takeRow.lanes
                    delegate: Rectangle {
                        required property int index
                        y: index * root.trackModel.takeLaneHeight
                        width: takeRow.width; height: root.trackModel.takeLaneHeight
                        color: index % 2 ? Theme.timeline.laneAlt : Theme.timeline.lane
                        border.color: Theme.timeline.laneBorder
                    }
                }
                Repeater {
                    model: takeRow.visible ? (root.trackModel.takeLanes[String(takeRow.trackId)] ?? []) : []
                    delegate: Rectangle {
                        id: takeBlock
                        required property var modelData
                        objectName: "takeBlock" + modelData.clipId + "_" + modelData.take
                        x: modelData.startBeat * root.beatWidth + 4
                        y: modelData.take * root.trackModel.takeLaneHeight + 2
                        width: Math.max(4, modelData.lengthBeats * root.beatWidth - 8)
                        height: root.trackModel.takeLaneHeight - 4
                        radius: Theme.controlRadius
                        color: modelData.active ? Theme.timeline.takeActive : Theme.timeline.take
                        border.color: modelData.active ? Theme.accent : Theme.timeline.takeBorder
                        Canvas {
                            objectName: "takeWaveform" + takeBlock.modelData.clipId + "_" + takeBlock.modelData.take
                            readonly property real step: Math.max(1, scroll.width)
                            readonly property bool onScreen: takeBlock.x < scroll.contentX + scroll.width
                                                             && takeBlock.x + takeBlock.width > scroll.contentX
                            x: Math.max(0, Math.floor((scroll.contentX - takeBlock.x) / step) * step)
                            y: 2
                            width: onScreen ? Math.max(0, Math.min(takeBlock.width - x, 2 * step)) : 0
                            height: takeBlock.height - 4
                            property var peaks: width > 0
                                ? root.trackModel.takeWaveform(takeRow.trackId, takeBlock.modelData.clipId, takeBlock.modelData.take,
                                                               Math.ceil(width), x / takeBlock.width, Math.min(1, (x + width) / takeBlock.width))
                                : []
                            onPeaksChanged: requestPaint()
                            onHeightChanged: requestPaint()
                            onPaint: {
                                const ctx = getContext("2d")
                                ctx.clearRect(0, 0, width, height)
                                ctx.strokeStyle = Theme.timeline.waveform
                                ctx.globalAlpha = takeBlock.modelData.active ? 0.9 : 0.55
                                ctx.lineWidth = 1
                                ctx.beginPath()
                                for (let i = 0; i < peaks.length; ++i) {
                                    const px = (i + 0.5) * width / peaks.length
                                    ctx.moveTo(px, height * (0.5 - Math.min(1, peaks[i][1]) * 0.48))
                                    ctx.lineTo(px, height * (0.5 - Math.max(-1, peaks[i][0]) * 0.48) + 1)
                                }
                                ctx.stroke()
                            }
                        }
                        Text {
                            x: 6; anchors.verticalCenter: parent.verticalCenter
                            text: takeBlock.modelData.label
                            color: Theme.timeline.clipLabel
                            font.pixelSize: Theme.captionSize
                        }
                        // The stretch being comped in, while dragging.
                        Rectangle {
                            objectName: "takeComp" + takeBlock.modelData.clipId + "_" + takeBlock.modelData.take
                            visible: compArea.dragging
                            x: Math.min(compArea.fromX, compArea.toX)
                            width: Math.abs(compArea.toX - compArea.fromX)
                            height: parent.height
                            color: Theme.timeline.takeComp
                        }
                        MouseArea {
                            id: compArea
                            objectName: "takeCompArea" + takeBlock.modelData.clipId + "_" + takeBlock.modelData.take
                            anchors.fill: parent
                            enabled: !root.recording
                            preventStealing: true
                            property real fromX: 0
                            property real toX: 0
                            property bool dragging: false
                            readonly property real originBeat: takeBlock.modelData.startBeat - 4 / root.beatWidth
                            function beatAt(x) { return editor.snapBeat(originBeat + x / root.beatWidth) }
                            onPressed: mouse => { fromX = toX = mouse.x; dragging = false }
                            onPositionChanged: mouse => {
                                toX = mouse.x
                                if (Math.abs(toX - fromX) >= Qt.styleHints.startDragDistance) dragging = true
                            }
                            onReleased: mouse => {
                                root.trackModel.pickTake(takeRow.trackId, takeBlock.modelData.clipId, takeBlock.modelData.take,
                                                         beatAt(Math.min(fromX, toX)), beatAt(Math.max(fromX, toX)), dragging)
                                dragging = false
                            }
                            onCanceled: dragging = false
                        }
                    }
                }
            }
        }

        // Volume envelopes (restMap G6): in the track's own lane under it, or over its clips.
        Repeater {
            model: root.trackModel
            delegate: VolumeEnvelopeLane {
                id: envelopeLane
                required property int index
                required property int trackId
                required property bool envelopeShown
                required property bool envelopeOverClips
                required property bool envelopeBypassed
                required property var envelopePoints
                required property bool hiddenInFolder
                objectName: "volumeEnvelope" + trackId
                visible: envelopeShown && !hiddenInFolder
                trackModel: root.trackModel
                envelopeTrackId: trackId
                points: envelopePoints
                bypassed: envelopeBypassed
                overClips: envelopeOverClips
                beatWidth: root.beatWidth
                viewX: scroll.contentX
                viewWidth: scroll.width
                x: 0
                y: root.rulerHeight + root.rowTop(index) + root.dragOffset(index)
                   + (envelopeOverClips ? root.clipTop : root.trackHeightAt(index) + root.takeLanesHeightAt(index))
                Behavior on y {
                    enabled: root.draggedRow >= 0 && index !== root.draggedRow
                    NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
                }
                width: root.contentWidth
                height: envelopeOverClips ? root.clipHeightAt(index) : root.envelopeHeightAt(index)
                z: envelopeOverClips ? 3.5 : 2.5
                onMenuRequested: (id, x, y) => {
                    envelopeMenu.lane = envelopeLane
                    const at = root.mapFromItem(null, x, y)
                    envelopeMenu.popup(at.x, at.y)
                }
                onPointMenuRequested: (point, x, y) => {
                    envelopePointMenu.lane = envelopeLane
                    envelopePointMenu.point = point
                    const at = root.mapFromItem(null, x, y)
                    envelopePointMenu.popup(at.x, at.y)
                }
            }
        }

        // Pan and effect envelopes, the same way: lanes under the volume lane, or over the clips.
        // A count model, so a drag that changes the points keeps the dragged lane.
        Repeater {
            model: root.trackModel
            delegate: Item {
                id: parameterRow
                required property int index
                required property int trackId
                required property var parameterEnvelopes
                required property bool hiddenInFolder
                visible: !hiddenInFolder
                z: 3.5
                Repeater {
                    model: parameterRow.parameterEnvelopes.length
                    delegate: VolumeEnvelopeLane {
                        id: parameterLane
                        required property int index
                        readonly property var info: parameterRow.parameterEnvelopes[index]
                            ?? ({ key: "", height: 0, lane: -1, overClips: false, bypassed: false, points: [] })
                        objectName: "parameterEnvelope" + parameterRow.trackId + "_" + info.key
                        trackModel: root.trackModel
                        envelopeTrackId: parameterRow.trackId
                        parameter: info.key
                        points: info.points
                        bypassed: info.bypassed
                        overClips: info.overClips
                        beatWidth: root.beatWidth
                        viewX: scroll.contentX
                        viewWidth: scroll.width
                        x: 0
                        y: root.rulerHeight + root.dragOffset(parameterRow.index)
                           + (info.overClips ? root.rowTop(parameterRow.index) + root.clipTop : root.parameterLaneTop(parameterRow.index, info.lane))
                        Behavior on y {
                            enabled: root.draggedRow >= 0 && parameterRow.index !== root.draggedRow
                            NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
                        }
                        width: root.contentWidth
                        height: info.overClips ? root.clipHeightAt(parameterRow.index) : info.height
                        onMenuRequested: (id, x, y) => {
                            envelopeMenu.lane = parameterLane
                            const at = root.mapFromItem(null, x, y)
                            envelopeMenu.popup(at.x, at.y)
                        }
                        onPointMenuRequested: (point, x, y) => {
                            envelopePointMenu.lane = parameterLane
                            envelopePointMenu.point = point
                            const at = root.mapFromItem(null, x, y)
                            envelopePointMenu.popup(at.x, at.y)
                        }
                    }
                }
            }
        }

        // Track and volume-lane heights (restMap U9): drag the bottom edge of a track, or of its
        // volume lane, up or down. The strips sit in the gap between clips, so clips keep their
        // own mouse handling. Heights are clamped by the backend (a track never below 64 px).
        Repeater {
            model: root.trackModel
            delegate: Item {
                id: resizeRow
                required property int index
                required property int trackId
                required property bool envelopeShown
                required property bool envelopeOverClips
                required property var parameterEnvelopes
                required property bool hiddenInFolder
                visible: !hiddenInFolder
                x: 0; y: 0; width: root.contentWidth; height: 0
                z: 6
                component EdgeHandle: Item {
                    id: edge
                    property real startY: 0
                    property real startHeight: 0
                    // The height this edge sets, and how to set it.
                    property real currentHeight: 0
                    property var apply: function(height) {}
                    readonly property bool active: edgeMouse.containsMouse || edgeMouse.pressed
                    width: root.contentWidth; height: 4
                    Rectangle {
                        anchors.left: parent.left; anchors.right: parent.right
                        anchors.bottom: parent.bottom; anchors.bottomMargin: 1
                        height: 2
                        visible: edge.active
                        color: Theme.accent
                    }
                    MouseArea {
                        id: edgeMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        preventStealing: true
                        cursorShape: Qt.SizeVerCursor
                        onPressed: mouse => {
                            edge.startY = mapToItem(root, mouse.x, mouse.y).y
                            edge.startHeight = edge.currentHeight
                        }
                        onPositionChanged: mouse => {
                            if (!pressed) return
                            edge.apply(edge.startHeight + mapToItem(root, mouse.x, mouse.y).y - edge.startY)
                        }
                    }
                }
                EdgeHandle {
                    objectName: "trackResizeHandle" + resizeRow.trackId
                    // From 3 px above the track's bottom (below its clips) to 1 px into the next row.
                    y: root.rulerHeight + root.rowTop(resizeRow.index) + root.trackHeightAt(resizeRow.index) - 3
                    currentHeight: root.trackHeightAt(resizeRow.index)
                    apply: function(height) { root.trackModel.setTrackHeight(resizeRow.trackId, height) }
                }
                EdgeHandle {
                    objectName: "envelopeResizeHandle" + resizeRow.trackId
                    visible: resizeRow.envelopeShown && !resizeRow.envelopeOverClips
                    y: root.rulerHeight + root.rowTop(resizeRow.index) + root.trackHeightAt(resizeRow.index)
                       + root.takeLanesHeightAt(resizeRow.index) + root.envelopeHeightAt(resizeRow.index) - 3
                    currentHeight: root.envelopeHeightAt(resizeRow.index)
                    apply: function(height) { root.trackModel.setTrackEnvelopeHeight(resizeRow.trackId, height) }
                }
                Repeater {
                    model: resizeRow.parameterEnvelopes.length
                    delegate: EdgeHandle {
                        required property int index
                        readonly property var info: resizeRow.parameterEnvelopes[index] ?? ({ key: "", height: 0, lane: -1 })
                        objectName: "envelopeResizeHandle" + resizeRow.trackId + "_" + info.key
                        visible: info.lane >= 0
                        y: root.rulerHeight + root.parameterLaneTop(resizeRow.index, info.lane) + info.height - 3
                        currentHeight: info.height
                        apply: function(height) { root.trackModel.setTrackEnvelopeHeight(resizeRow.trackId, height, info.key) }
                    }
                }
            }
        }

        Repeater {
          model: root.recording ? root.transport.recordingTracks : []
          delegate: Rectangle {
            id: recordingBox
            required property int modelData
            objectName: "recordingPreview" + modelData
            visible: !!root.trackModel
            x: root.transport.recordingStartBeats * root.beatWidth
            y: root.rulerHeight + root.rowTop(root.trackModel ? root.trackModel.indexOfTrack(modelData) : 0) + root.clipTop
            width: Math.max(2, root.playhead - x)
            height: root.clipHeightAt(root.trackModel ? root.trackModel.indexOfTrack(modelData) : 0)
            color: Theme.recordActiveBg; border.color: Theme.record; radius: Theme.controlRadius; z: 3
            Text { anchors.left: parent.left; anchors.leftMargin: 8; y: 0; height: root.clipBarHeight; verticalAlignment: Text.AlignVCenter; text: "Recording…"; color: Theme.text; font.pixelSize: Theme.captionSize }
            // The take's waveform as it is recorded (live), laid out like a clip's.
            // Only the visible part is fetched and painted; it refreshes as the box grows.
            Canvas {
                id: liveWaveform
                objectName: "recordingWaveform" + recordingBox.modelData
                x: Math.max(0, scroll.contentX - recordingBox.x)
                y: root.clipBarHeight + 2
                width: Math.max(0, Math.min(recordingBox.width, scroll.contentX + scroll.width - recordingBox.x) - x)
                height: Math.max(0, recordingBox.height - root.clipBarHeight - 4)
                property var peaks: width >= 1 && recordingBox.width > 0
                    ? root.transport.recordingWaveform(recordingBox.modelData, Math.ceil(width),
                                                       x / recordingBox.width, Math.min(1, (x + width) / recordingBox.width))
                    : []
                onPeaksChanged: requestPaint()
                onHeightChanged: requestPaint()
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.clearRect(0, 0, width, height)
                    ctx.strokeStyle = Theme.timeline.waveform
                    ctx.lineWidth = 1
                    ctx.beginPath()
                    for (let i = 0; i < peaks.length; ++i) {
                        const px = (i + 0.5) * width / peaks.length
                        ctx.moveTo(px, height * (0.5 - Math.min(1, peaks[i][1]) * 0.48))
                        ctx.lineTo(px, height * (0.5 - Math.max(-1, peaks[i][0]) * 0.48) + 1)
                    }
                    ctx.stroke()
                }
            }
          }
        }
        DropArea {
            objectName: "timelineFileDrop"
            x: 0; y: root.rulerHeight; width: root.contentWidth; height: scroll.contentHeight - root.rulerHeight; z: 5
            keys: ["text/uri-list"]
            enabled: !!root.importJob && !root.recording
            onDropped: drop => {
                const files = drop.urls.filter(url => root.importJob.isImportable(url))
                if (files.length === 0) return
                const row = root.rowAt(drop.y)
                const onTrack = root.trackModel && row >= 0 && row < root.trackModel.count
                root.importJob.importFiles(files, Math.max(0, drop.x / root.beatWidth),
                                           onTrack ? root.trackModel.trackIdAt(row) : -1)
                drop.acceptProposedAction()
            }
        }
        Rectangle { objectName: "timelinePlayhead"; x: root.playhead; y: 0; width: 2; height: scroll.contentHeight; color: Theme.record; z: 4 }

        ScrollBar.horizontal: ScrollBar {
            objectName: "timelineHorizontalScroll"
            policy: ScrollBar.AlwaysOn
            onPressedChanged: { if (pressed) root.followPlayhead = false }
        }
        ScrollBar.vertical: ScrollBar {
            objectName: "timelineVerticalScroll"
            policy: ScrollBar.AlwaysOn
            onPressedChanged: { if (pressed) root.followPlayhead = false }
        }
    }

}
