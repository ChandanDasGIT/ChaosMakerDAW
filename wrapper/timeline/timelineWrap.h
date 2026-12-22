#pragma once

#include "common/transport/musicalgrid.h"
#include "timeline/timeline.h"
#include "wrapper/common/trackListModelWrap.h"
#include <QFuture>
#include <QObject>
#include <QPointer>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <memory>

class TimelineWrap : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(TrackListModelWrap* trackModel READ trackModel WRITE setTrackModel NOTIFY trackModelChanged)
    Q_PROPERTY(int snapMode READ snapMode WRITE setSnapMode NOTIFY stateChanged)
    Q_PROPERTY(bool snapOn READ snapOn NOTIFY stateChanged)
    // The magnets for the playhead and the time selection (Preferences > Timeline).
    Q_PROPERTY(bool snapToGrid READ snapToGrid WRITE setSnapToGrid NOTIFY stateChanged)
    Q_PROPERTY(int numerator READ numerator WRITE setNumerator NOTIFY stateChanged)
    Q_PROPERTY(int denominator READ denominator WRITE setDenominator NOTIFY stateChanged)
    Q_PROPERTY(double bpm READ bpm WRITE setBpm NOTIFY stateChanged)
    Q_PROPERTY(bool takeBusy READ takeBusy WRITE setTakeBusy NOTIFY stateChanged)
    Q_PROPERTY(bool projectLoading READ projectLoading WRITE setProjectLoading NOTIFY stateChanged)
    Q_PROPERTY(bool recording READ recording WRITE setRecording NOTIFY stateChanged)
    Q_PROPERTY(double snapStepBeats READ snapStepBeats NOTIFY stateChanged)
    Q_PROPERTY(double gridStepBeats READ gridStepBeats NOTIFY stateChanged)
    Q_PROPERTY(double beatUnit READ beatUnit NOTIFY stateChanged)
    Q_PROPERTY(double secondsPerBeat READ secondsPerBeat NOTIFY stateChanged)
    Q_PROPERTY(double beatsPerBar READ beatsPerBar NOTIFY stateChanged)
    Q_PROPERTY(double contentEndBars READ contentEndBars NOTIFY stateChanged)
    // restMap G12: the project has tempo or meter changes; the view then draws gridLines()
    // instead of one bar width.
    Q_PROPERTY(bool tempoChanging READ tempoChanging NOTIFY stateChanged)
    Q_PROPERTY(double scrollEndBeat READ scrollEndBeat NOTIFY stateChanged)
    Q_PROPERTY(QVariantList selectedClipIds READ selectedClipIds NOTIFY stateChanged)
    Q_PROPERTY(int selectedClipId READ selectedClipId NOTIFY stateChanged)
    Q_PROPERTY(int selectedTrackId READ selectedTrackId NOTIFY stateChanged)
    Q_PROPERTY(bool keyboardAllowed READ keyboardAllowed NOTIFY stateChanged)
    Q_PROPERTY(bool canEditSelection READ canEditSelection NOTIFY stateChanged)
    Q_PROPERTY(bool canMergeSelection READ canMergeSelection NOTIFY stateChanged)
    Q_PROPERTY(bool canSplitSelection READ canSplitSelection NOTIFY stateChanged)
    Q_PROPERTY(bool canCopy READ canCopy NOTIFY stateChanged)
    Q_PROPERTY(bool canCut READ canCut NOTIFY stateChanged)
    Q_PROPERTY(bool canPaste READ canPaste NOTIFY stateChanged)
    // restMap G15: with no clip selected and a time selection, cut / copy / delete take what is
    // inside it on every track; ripple closes gaps / makes room.
    Q_PROPERTY(bool canDelete READ canDelete NOTIFY stateChanged)
    Q_PROPERTY(bool rangeMode READ rangeMode NOTIFY stateChanged)
    Q_PROPERTY(bool ripple READ ripple WRITE setRipple NOTIFY stateChanged)
    Q_PROPERTY(bool canDuplicate READ canDuplicate NOTIFY stateChanged)
    Q_PROPERTY(QString editOperation READ editOperation NOTIFY stateChanged)
    Q_PROPERTY(double editDelta READ editDelta NOTIFY stateChanged)
    Q_PROPERTY(int editLaneDelta READ editLaneDelta NOTIFY stateChanged)
    Q_PROPERTY(QVariantMap previews READ previews NOTIFY stateChanged)
    Q_PROPERTY(bool selecting READ selecting NOTIFY stateChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY stateChanged)
    Q_PROPERTY(bool clipSelectionDrag READ clipSelectionDrag NOTIFY stateChanged)
    Q_PROPERTY(double rangeStartBeat READ rangeStartBeat NOTIFY stateChanged)
    Q_PROPERTY(double rangeEndBeat READ rangeEndBeat NOTIFY stateChanged)
    Q_PROPERTY(double timeRangeStartBeat READ timeRangeStartBeat WRITE setTimeRangeStartBeat NOTIFY stateChanged)
    Q_PROPERTY(double timeRangeEndBeat READ timeRangeEndBeat WRITE setTimeRangeEndBeat NOTIFY stateChanged)
    // "Apply clip effects": the background job, what it says and how far it is (0..1).
    Q_PROPERTY(bool applyingEffects READ applyingEffects NOTIFY applyChanged)
    Q_PROPERTY(QString applyStatus READ applyStatus NOTIFY applyChanged)
    Q_PROPERTY(double applyProgress READ applyProgress NOTIFY applyChanged)

public:
    explicit TimelineWrap(QObject* parent = nullptr) : QObject(parent) {}
    ~TimelineWrap() override;
    TrackListModelWrap* trackModel() const { return m_tracks; }
    void setTrackModel(TrackListModelWrap* tracks);
    int snapMode() const { return m_timeline.snapMode(); }
    void setSnapMode(int mode) { m_timeline.setSnapMode(mode); emit stateChanged(); }
    bool snapOn() const { return m_timeline.snapOn(); }
    Q_INVOKABLE void toggleSnap() { m_timeline.toggleSnap(); emit stateChanged(); }
    bool snapToGrid() const { return m_timeline.snapToGrid(); }
    void setSnapToGrid(bool on) { if (on != snapToGrid()) { m_timeline.setSnapToGrid(on); emit stateChanged(); } }
    int numerator() const { return m_timeline.numerator(); }
    int denominator() const { return m_timeline.denominator(); }
    double bpm() const { return m_timeline.bpm(); }
    void setNumerator(int n) { m_timeline.setMeter(n, denominator()); emit stateChanged(); }
    void setDenominator(int n) { m_timeline.setMeter(numerator(), n); emit stateChanged(); }
    void setBpm(double n) { m_timeline.setBpm(n); emit stateChanged(); }
    bool takeBusy() const { return m_timeline.busy(); }
    bool projectLoading() const { return m_timeline.loading(); }
    bool recording() const { return m_timeline.recording(); }
    void setTakeBusy(bool value) { m_timeline.setBusy(value); emit stateChanged(); }
    void setProjectLoading(bool value) { m_timeline.setProjectLoading(value); emit stateChanged(); }
    void setRecording(bool value) { m_timeline.setRecording(value); emit stateChanged(); }
    double snapStepBeats() const { return m_timeline.snapStep(); }
    double gridStepBeats() const { return m_timeline.gridStep(); }
    double beatUnit() const { return m_timeline.beatUnit(); }
    double secondsPerBeat() const { return m_timeline.secondsPerBeat(); }
    double beatsPerBar() const { return m_timeline.beatsPerBar(); }
    double contentEndBars() const { return m_timeline.contentEndBars(); }
    bool tempoChanging() const { return m_timeline.changingTempo() != nullptr; }
    // {beat, bar (0-based), isBar, label} for each line between two beats.
    Q_INVOKABLE QVariantList gridLines(double fromBeat, double toBeat, double pixelsPerBeat) const;
    // A MIDI clip block's notes to draw: {rows, notes: [{start, length, row}]} (Timeline::notePreview).
    Q_INVOKABLE QVariantMap notePreview(const QVariantList& notes, double trimShift, double visibleLength) const;
    double scrollEndBeat() const { return m_timeline.scrollEndBeat(); }
    QVariantList selectedClipIds() const;
    int selectedClipId() const { return m_timeline.selectedClipId(); }
    int selectedTrackId() const { return m_timeline.selectedTrackId(); }
    bool keyboardAllowed() const { return m_timeline.keyboardAllowed(); }
    bool canEditSelection() const { return m_timeline.canEditSelection(); }
    bool canMergeSelection() const { return m_timeline.canMergeSelection(); }
    bool canSplitSelection() const { return m_timeline.canSplitSelection(); }
    bool canCopy() const { return m_timeline.canCopySelection(); }
    bool canCut() const { return m_timeline.canCutSelection(); }
    bool canPaste() const { return m_timeline.canPaste(); }
    bool canDelete() const { return m_timeline.canDeleteSelection(); }
    bool rangeMode() const { return m_timeline.rangeMode(); }
    bool ripple() const { return m_timeline.ripple(); }
    void setRipple(bool on) { if (on != ripple()) { m_timeline.setRipple(on); emit stateChanged(); } }
    bool canDuplicate() const { return m_timeline.canDuplicateSelection(); }
    QString editOperation() const { return QString::fromStdString(m_timeline.editOperation()); }
    double editDelta() const { return m_timeline.editDelta(); }
    int editLaneDelta() const { return m_timeline.editLaneDelta(); }
    QVariantMap previews() const;
    bool selecting() const { return m_timeline.selecting(); }
    bool hasSelection() const { return m_timeline.hasSelection(); }
    bool clipSelectionDrag() const { return m_timeline.selectingClips(); }
    double rangeStartBeat() const { return m_timeline.rangeStart(); }
    double rangeEndBeat() const { return m_timeline.rangeEnd(); }
    double timeRangeStartBeat() const { return m_timeline.savedRangeStart(); }
    double timeRangeEndBeat() const { return m_timeline.savedRangeEnd(); }
    void setTimeRangeStartBeat(double value) { m_timeline.setRangeStart(value); emit stateChanged(); }
    void setTimeRangeEndBeat(double value) { m_timeline.setRangeEnd(value); emit stateChanged(); }

    // A clip's fade dragged to `proposed` beats, kept off the other fade (backend Timeline).
    Q_INVOKABLE double fadeLength(double proposed, double otherFade, double clipLength) const;
    // Follow the playhead: the scroll position that keeps it in view (backend Timeline).
    Q_INVOKABLE double followScroll(double scrollX, double viewWidth, double contentWidth, double playheadX, bool playing) const
    { return Timeline::followScroll(scrollX, viewWidth, contentWidth, playheadX, playing); }
    // A clip's top edge dragged `pixelsUp` from where it stood at startDb; continueEdit joins the
    // drag's one undo step.
    Q_INVOKABLE bool dragClipGain(int trackId, int clipId, double startDb, double pixelsUp, bool continueEdit);
    Q_INVOKABLE void resetClipGain(int trackId, int clipId);
    Q_INVOKABLE QString clipGainText(double gainDb) const { return QString::fromStdString(Timeline::clipGainText(gainDb)); }
    Q_INVOKABLE void deselectClips() {
        m_timeline.deselect();
        if (m_tracks) m_tracks->setSelectedClipId(-1);
        emit stateChanged();
    }
    Q_INVOKABLE void selectAllClips() {
        m_timeline.selectAll();
        if (m_tracks) m_tracks->setSelectedClipId(m_timeline.selectedClipId());
        emit stateChanged();
    }
    Q_INVOKABLE void selectTrack(int id) { if (m_tracks) m_tracks->selectTrack(id); else m_timeline.selectTrack(id); emit stateChanged(); }
    Q_INVOKABLE void selectClip(int id, int clip, bool toggle, bool preserve) {
        m_timeline.selectClip(id, clip, toggle, preserve);
        if (m_tracks) {
            m_tracks->setSelectedClipId(m_timeline.selectedClipId());
            if (m_timeline.selectedClipId() >= 0) m_tracks->selectTrack(id);
        }
        emit stateChanged();
    }
    Q_INVOKABLE bool copySelectedClips();
    Q_INVOKABLE QVariantList cutSelectedClips();
    Q_INVOKABLE bool deleteSelection();
    Q_INVOKABLE QVariantList pasteClips(double targetBeat = -1, int targetTrackId = -1);
    Q_INVOKABLE QVariantList duplicateSelectedClips(double beatOffset = 0.0);
    Q_INVOKABLE void beginEdit(const QString& op) { m_timeline.beginEdit(op.toStdString()); emit stateChanged(); }
    Q_INVOKABLE void updateGroupEdit(double delta) { m_timeline.updateEdit(delta); emit stateChanged(); }
    Q_INVOKABLE void updateDrag(double original, double delta, bool verticalOnly = false) { m_timeline.updateDrag(original, delta, verticalOnly); emit stateChanged(); }
    Q_INVOKABLE void updateGroupLane(int delta) { m_timeline.updateLane(delta); emit stateChanged(); }
    Q_INVOKABLE void cancelEdit() { m_timeline.cancelEdit(); emit stateChanged(); }
    Q_INVOKABLE void commitGroupEdit();
    Q_INVOKABLE void nudgeClips(int direction);
    Q_INVOKABLE void seek(double beat) { emit seekRequested(m_timeline.playheadBeat(beat)); }
    Q_INVOKABLE void createClipAt(double beat, int lane);
    Q_INVOKABLE bool canSplit(int track, int clip, double beat) const { return m_timeline.canSplit(track, clip, beat); }
    Q_INVOKABLE double clipEndBeat(int track, int clip) const { return m_timeline.clipEndBeat(track, clip); }
    Q_INVOKABLE double snapBeat(double beat) const { return m_timeline.snap(beat); }
    Q_INVOKABLE bool isBarLine(double beat, double beatsPerBar) const { return Timeline::isBarLine(beat, beatsPerBar); }
    Q_INVOKABLE QString barLabel(double bar) const { return QString::fromStdString(m_timeline.barLabel(bar)); }
    // Which bar labels / grid lines to draw (shared MusicalGrid rules; see musicalgrid.h).
    Q_INVOKABLE int lineStride(double unitPixels, double minimumPixels) const { return MusicalGrid::lineStride(unitPixels, minimumPixels); }
    Q_INVOKABLE double firstVisibleLine(double scrollPixels, double unitPixels, int stride) const { return MusicalGrid::firstVisibleLine(scrollPixels, unitPixels, stride); }
    Q_INVOKABLE int visibleLineCount(double viewPixels, double unitPixels, int stride) const { return MusicalGrid::visibleLineCount(viewPixels, unitPixels, stride); }
    Q_INVOKABLE void beginSelection(double beat, double lane, bool clips) { m_timeline.beginSelection(beat, lane, clips); emit stateChanged(); }
    Q_INVOKABLE void updateSelection(double beat, double lane, bool dragged) { m_timeline.updateSelection(beat, lane, dragged); emit stateChanged(); }
    Q_INVOKABLE void finishSelection(double top, double bottom, double padding);
    // In pixels: each track's own height turns them into lane fractions (restMap U9).
    Q_INVOKABLE void finishSelectionPixels(double top, double bottom, double padding);
    Q_INVOKABLE void acceptRepeatRange(bool accepted) { m_timeline.acceptRepeatRange(accepted); emit stateChanged(); }
    bool applyingEffects() const { return m_applying; }
    QString applyStatus() const { return m_applyStatus; }
    double applyProgress() const { return m_applyProgress; }
    // On the selected clips, off the UI thread; applyFinished() follows.
    Q_INVOKABLE void applyClipEffects();
    Q_INVOKABLE void cancelApplyEffects() { m_applyCancel->store(true); }
    Q_INVOKABLE void cancelSelection() { m_timeline.cancelSelection(); emit stateChanged(); }

signals:
    void stateChanged();
    void trackModelChanged();
    void seekRequested(double beat);
    void repeatRangeRequested(double start, double end);
    void applyChanged();
    void applyFinished();

private:
    QPointer<TrackListModelWrap> m_tracks;
    Timeline m_timeline;
    bool m_applying = false;
    double m_applyProgress = 0.0;
    QString m_applyStatus;
    std::shared_ptr<std::atomic<bool>> m_applyCancel = std::make_shared<std::atomic<bool>>(false);
    QFuture<void> m_applyJob;
    void setApplyState(bool applying, double progress, const QString& status);
    void apply(const std::optional<Timeline::EditRequest>& request);
};
