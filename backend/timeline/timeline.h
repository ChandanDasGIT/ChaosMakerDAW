#pragma once

#include "common/session/tracklist.h"

#include <optional>
#include <string_view>

// Musical edit/selection state, independent of Qt and pixel rendering.
class Timeline {
public:
    struct EditRequest { std::vector<int> ids; std::string operation; double delta; int lanes; };
    struct CreationRequest { int trackId; double start, length; };
    struct RepeatRange { double start = 0, end = 0; };
    struct Preview { int clipId, lane; double start, length; bool selected; };

    void setTracks(TrackList* tracks);
    void sync();
    void setMeter(int numerator, int denominator);
    void setBpm(double bpm);
    void setSnapMode(int mode);
    // The playhead and each time-selection edge go to the nearest grid line (the user's
    // setting, on by default); off, or with the magnet off, they go exactly where the pointer is.
    void setSnapToGrid(bool on) { m_snapToGrid = on; }
    bool snapToGrid() const { return m_snapToGrid; }
    // Where a click or drag at `beat` puts the playhead (never before 0).
    double playheadBeat(double beat) const;
    int snapMode() const { return m_snapMode; }
    // The transport's magnet: on while the grid is anything but Off; switching it on picks Beats.
    bool snapOn() const;
    void toggleSnap();
    double snapStep() const;
    double beatUnit() const { return 4.0 / m_denominator; }
    double secondsPerBeat() const { return 60.0 / m_bpm; }
    double clipEndBeat(int trackId, int clipId) const;
    double beatsPerBar() const { return m_numerator * beatUnit(); }
    double gridStep() const { return snapStep() > 0 ? snapStep() : beatUnit(); }
    double contentEndBars() const;
    // Where the arrangement's scroll area ends: the bar line one bar past the last clip's bar.
    double scrollEndBeat() const;
    double beatAtBar(double bar) const;
    double snap(double beat, std::string_view direction = {}) const;
    // The project's tempo map when it has tempo or meter changes (restMap G12), else null: the
    // grid then follows its sections instead of this timeline's one meter.
    const TempoMap* changingTempo() const;
    double snapStepAt(double beat) const;
    // With tempo or meter changes the bars are not all the same width: the grid lines between
    // two beats at a zoom, each bar line with its bar (0-based) and whether it is labelled
    // (labels at least 48 px apart). At most `limit` lines.
    struct GridLine { double beat; bool bar; int barIndex; bool label; };
    std::vector<GridLine> gridLines(double fromBeat, double toBeat, double pixelsPerBeat, std::size_t limit = 4000) const;
    bool isBarLine(double beat) const;
    static bool isBarLine(double beat, double beatsPerBar);
    // A clip's fade dragged to `proposed` beats: never negative, never into the other fade.
    static double fadeLength(double proposed, double otherFade, double clipLength);
    // Following the playhead, in the view's pixels: where to scroll so the playing line is in
    // view. It is kept left of 82 % of the width; off to the left (back to the start, a repeat)
    // the view goes back to it. Unchanged while the line is in view or nothing plays.
    static double followScroll(double scrollX, double viewWidth, double contentWidth, double playheadX, bool playing);
    // A clip's own gain, set by dragging its top edge: one step a pixel, up is louder.
    static constexpr double minClipGainDb = -24.0, maxClipGainDb = 24.0, defaultClipGainDb = 0.0, clipGainStepDb = 0.5;
    static double clipGainAfterDrag(double startDb, double pixelsUp);
    static std::string clipGainText(double gainDb);   // "Clip gain +3.5 dB; double-click for 0 dB"
    std::string barLabel(double bar) const;
    bool hasOverlap(int trackId, double start, double length) const;
    std::optional<CreationRequest> createClip(double beat, int lane) const;
    bool canSplit(int trackId, int clipId, double beat) const;

    void setBusy(bool busy) { m_busy = busy; }
    void setProjectLoading(bool loading) { m_loading = loading; }
    void setRecording(bool recording) { m_recording = recording; }
    int numerator() const { return m_numerator; }
    int denominator() const { return m_denominator; }
    double bpm() const { return m_bpm; }
    bool busy() const { return m_busy; }
    bool loading() const { return m_loading; }
    bool recording() const { return m_recording; }
    bool keyboardAllowed() const;
    bool canEditSelection() const;
    bool canMergeSelection() const;
    bool canSplitSelection() const;
    bool canCopySelection() const;
    bool canCutSelection() const;
    bool canDeleteSelection() const;   // selected clips, or the time selection (G15)
    bool canPaste() const;
    bool canDuplicateSelection() const;
    // restMap G15. Cut / copy / delete work on the selected clips; with none selected and a
    // time selection, on everything inside it on every track (clips and envelope points).
    bool hasTimeRange() const { return m_range.end > m_range.start; }
    bool rangeMode() const { return m_selectedIds.empty() && hasTimeRange(); }
    // What a clipboard edit works on now; where a paste goes (the selected track, else the
    // first; never before the song); then the clips it made selected, each on its own track
    // (added: all on `trackId`); and the selection cleared when the selected clips went.
    TrackList::Selection clipboardSelection() const;
    // A MIDI clip's notes as its block shows them: those inside the visible part (shifted by
    // the trim), each on a row counted from the top, with at least an octave of rows so a
    // single note does not fill the block.
    struct PreviewNote {
        double start = 0.0, length = 0.0;
        int row = 0;
    };
    struct NotePreview {
        int rows = 0;
        std::vector<PreviewNote> notes;
    };
    static NotePreview notePreview(const std::vector<MidiNote>& notes, double trimShift, double visibleLength);
    int pasteTrack(int requested) const;
    static double pasteBeat(double beat) { return beat < 0.0 ? 0.0 : beat; }
    void selectPasted(const std::vector<int>& clips, int trackId);
    void selectAdded(const std::vector<int>& clips, int trackId);
    void afterRemoval(const TrackList::Selection& selection, bool removed);
    // Ripple editing (the user's toggle, off by default): deletes close their gap, pastes and
    // duplicates make room.
    void setRipple(bool on) { m_ripple = on; }
    bool ripple() const { return m_ripple; }
    bool deleteSelection();
    const std::vector<int>& selectedIds() const { return m_selectedIds; }
    int selectedClipId() const { return m_selectedClipId; }
    int selectedTrackId() const;
    bool selectTrack(int trackId);
    void deselect();
    void selectAll();
    void selectClip(int trackId, int clipId, bool toggle, bool preserve);
    bool copySelectedClips();
    std::vector<int> cutSelectedClips();
    std::vector<int> pasteClips(double targetBeat = -1, int targetTrackId = -1);
    std::vector<int> duplicateSelectedClips(double beatOffset = 0.0);
    void beginEdit(const std::string& operation);
    void updateEdit(double delta);
    void updateDrag(double originalBeat, double deltaBeats, bool verticalOnly = false);
    void updateLane(int delta);
    void cancelEdit();
    const std::string& editOperation() const { return m_operation; }
    double editDelta() const { return m_delta; }
    int editLaneDelta() const { return m_lanes; }
    std::optional<EditRequest> commitEdit();
    std::optional<EditRequest> nudge(int direction) const;
    std::vector<Preview> previews() const;

    void beginSelection(double beat, double lane, bool clips);
    void updateSelection(double beat, double lane, bool dragged);
    // Insets/padding are normalized lane geometry supplied by the presentation layer.
    std::optional<RepeatRange> finishSelection(double topInset, double bottomInset, double padding);
    // The same with the insets and padding in pixels (restMap U9): each lane turns them into
    // its own fraction from its track's height, so a tall track is not trimmed more.
    std::optional<RepeatRange> finishSelectionPixels(double topInset, double bottomInset, double padding);
    void acceptRepeatRange(bool accepted);
    void cancelSelection();
    bool selecting() const { return m_selecting; }
    bool hasSelection() const { return m_hasSelection; }
    bool selectingClips() const { return m_clipSelection; }
    double rangeStart() const;
    double rangeEnd() const;
    double savedRangeStart() const { return m_range.start; }
    double savedRangeEnd() const { return m_range.end; }
    void setRangeStart(double value);
    void setRangeEnd(double value);

private:
    TrackList* m_tracks = nullptr;
    // A lane's height in pixels: its track's row height (restMap U9), the default past the rows.
    double laneHeightPixels(int lane) const;
    std::optional<RepeatRange> finishSelectionWith(double topPx, double bottomPx, double paddingPx, bool pixels);
    int m_snapMode = 1, m_numerator = 4, m_denominator = 4;
    double m_bpm = 120;
    bool m_busy = false, m_loading = false, m_recording = false;
    bool m_snapToGrid = true, m_ripple = false;
    std::vector<int> m_selectedIds;
    int m_selectedClipId = -1, m_selectedTrackId = -1;
    std::string m_operation;
    double m_delta = 0;
    int m_lanes = 0;
    bool m_selecting = false, m_hasSelection = false, m_clipSelection = false, m_dragged = false;
    double m_startBeat = 0, m_endBeat = 0, m_startLane = 0, m_endLane = 0;
    RepeatRange m_range;
    std::optional<RepeatRange> m_pendingRange;
    bool selected(int id) const;
};
