#include "timelineWrap.h"

#include <QStandardPaths>
#include <QtConcurrent/QtConcurrentRun>

namespace {
QVariantList ids(const std::vector<int>& values)
{
    QVariantList result;
    for (int id : values) result.append(id);
    return result;
}
}
void TimelineWrap::setTrackModel(TrackListModelWrap* tracks)
{
    if (m_tracks == tracks) return;
    if (m_tracks) disconnect(m_tracks, nullptr, this, nullptr);
    m_tracks = tracks;
    m_timeline.setTracks(tracks ? &tracks->domain() : nullptr);
    if (tracks) {
        const auto refresh = [this] {
            m_timeline.sync();
            if (m_tracks) m_tracks->setSelectedClipId(m_timeline.selectedClipId());
            emit stateChanged();
        };
        connect(tracks, &TrackListModelWrap::clipsChanged, this, refresh);
        connect(tracks, &TrackListModelWrap::countChanged, this, refresh);
        connect(tracks, &TrackListModelWrap::historyChanged, this, refresh);
        connect(tracks, &TrackListModelWrap::clipboardChanged, this, refresh);
        connect(tracks, &TrackListModelWrap::selectedTrackChanged, this, [this](int) { emit stateChanged(); });
        connect(tracks, &QAbstractItemModel::modelReset, this, [this] {
            m_timeline.setTracks(m_tracks ? &m_tracks->domain() : nullptr); emit stateChanged();
        });
        connect(tracks, &QObject::destroyed, this, [this] {
            m_tracks = nullptr; m_timeline.setTracks(nullptr); emit trackModelChanged(); emit stateChanged();
        });
    }
    emit trackModelChanged(); emit stateChanged();
}
QVariantList TimelineWrap::selectedClipIds() const { return ids(m_timeline.selectedIds()); }
QVariantMap TimelineWrap::previews() const
{
    QVariantMap result;
    for (const auto& view : m_timeline.previews()) result.insert(QString::number(view.clipId), QVariantMap{
        {"startBeat", view.start}, {"lengthBeats", view.length}, {"laneIndex", view.lane}, {"selected", view.selected}});
    return result;
}
void TimelineWrap::apply(const std::optional<Timeline::EditRequest>& request)
{
    if (request && m_tracks)
        m_tracks->editClips(ids(request->ids), QString::fromStdString(request->operation), request->delta, request->lanes);
    emit stateChanged();
}
void TimelineWrap::commitGroupEdit() { apply(m_timeline.commitEdit()); }

bool TimelineWrap::copySelectedClips()
{
    if (!canCopy() || !m_tracks) return false;
    const bool ok = m_tracks->applyEdit(m_tracks->domain().copySelection(m_timeline.clipboardSelection())).accepted;
    emit stateChanged();
    return ok;
}

QVariantList TimelineWrap::cutSelectedClips()
{
    if (!canCut() || !m_tracks) return {};
    const auto selection = m_timeline.clipboardSelection();
    const auto edit = m_tracks->applyEdit(m_tracks->domain().cutSelection(selection));
    m_timeline.afterRemoval(selection, !edit.clipIds.empty());
    emit stateChanged();
    return ids(edit.clipIds);
}

QVariantList TimelineWrap::pasteClips(double targetBeat, int targetTrackId)
{
    if (!canPaste() || !m_tracks) return {};
    const int track = m_timeline.pasteTrack(targetTrackId);
    const auto edit = m_tracks->applyEdit(m_tracks->domain().pasteAt(track, Timeline::pasteBeat(targetBeat), ripple()));
    m_timeline.selectPasted(edit.clipIds, track);
    m_tracks->setSelectedClipId(m_timeline.selectedClipId());
    emit stateChanged();
    return ids(edit.clipIds);
}

QVariantList TimelineWrap::duplicateSelectedClips(double beatOffset)
{
    if (!canDuplicate() || !m_tracks) return {};
    const auto edit = m_tracks->applyEdit(m_tracks->domain().duplicateSelection(m_timeline.selectedIds(), beatOffset, ripple()));
    m_timeline.selectAdded(edit.clipIds, m_timeline.pasteTrack(-1));
    m_tracks->setSelectedClipId(m_timeline.selectedClipId());
    emit stateChanged();
    return ids(edit.clipIds);
}
bool TimelineWrap::deleteSelection()
{
    if (!canDelete() || !m_tracks) return false;
    const auto selection = m_timeline.clipboardSelection();
    const bool ok = m_tracks->applyEdit(m_tracks->domain().deleteSelection(selection)).accepted;
    m_timeline.afterRemoval(selection, ok);
    emit stateChanged();
    return ok;
}
void TimelineWrap::nudgeClips(int direction) { apply(m_timeline.nudge(direction)); }
void TimelineWrap::createClipAt(double beat, int lane)
{
    if (const auto request = m_timeline.createClip(beat, lane); request && m_tracks)
        m_tracks->addClipAtBeat(request->trackId, request->start, request->length);
}
void TimelineWrap::finishSelection(double top, double bottom, double padding)
{
    const auto range = m_timeline.finishSelection(top, bottom, padding);
    if (range) emit repeatRangeRequested(range->start, range->end);
    if (m_tracks) m_tracks->setSelectedClipId(m_timeline.selectedClipId());
    emit stateChanged();
}
void TimelineWrap::finishSelectionPixels(double top, double bottom, double padding)
{
    const auto range = m_timeline.finishSelectionPixels(top, bottom, padding);
    if (range) emit repeatRangeRequested(range->start, range->end);
    if (m_tracks) m_tracks->setSelectedClipId(m_timeline.selectedClipId());
    emit stateChanged();
}

bool TimelineWrap::dragClipGain(int trackId, int clipId, double startDb, double pixelsUp, bool continueEdit)
{
    return m_tracks && m_tracks->setClipGain(trackId, clipId, Timeline::clipGainAfterDrag(startDb, pixelsUp), continueEdit);
}

void TimelineWrap::resetClipGain(int trackId, int clipId)
{
    if (m_tracks) m_tracks->setClipGain(trackId, clipId, Timeline::defaultClipGainDb);
}

double TimelineWrap::fadeLength(double proposed, double otherFade, double clipLength) const
{
    return Timeline::fadeLength(proposed, otherFade, clipLength);
}

QVariantList TimelineWrap::gridLines(double fromBeat, double toBeat, double pixelsPerBeat) const
{
    QVariantList list;
    for (const auto& line : m_timeline.gridLines(fromBeat, toBeat, pixelsPerBeat))
        list.push_back(QVariantMap{{"beat", line.beat}, {"bar", line.barIndex}, {"isBar", line.bar}, {"label", line.label}});
    return list;
}

QVariantMap TimelineWrap::notePreview(const QVariantList& notes, double trimShift, double visibleLength) const
{
    std::vector<MidiNote> list;
    for (const auto& value : notes) {
        const auto map = value.toMap();
        MidiNote n;
        n.note = map.value(QStringLiteral("note")).toInt();
        n.startBeat = map.value(QStringLiteral("startBeat")).toDouble();
        n.lengthBeats = map.value(QStringLiteral("lengthBeats")).toDouble();
        list.push_back(n);
    }
    const auto preview = Timeline::notePreview(list, trimShift, visibleLength);
    QVariantList shown;
    for (const auto& n : preview.notes)
        shown.append(QVariantMap{{QStringLiteral("start"), n.start}, {QStringLiteral("length"), n.length}, {QStringLiteral("row"), n.row}});
    return {{QStringLiteral("rows"), preview.rows}, {QStringLiteral("notes"), shown}};
}

TimelineWrap::~TimelineWrap()
{
    cancelApplyEffects();
    m_applyJob.waitForFinished();
}

void TimelineWrap::setApplyState(bool applying, double progress, const QString& status)
{
    m_applying = applying;
    m_applyProgress = progress;
    m_applyStatus = status;
    emit applyChanged();
}

void TimelineWrap::applyClipEffects()
{
    if (m_applying || !m_tracks) return;
    auto jobs = m_tracks->domain().clipEffectsJobs(m_timeline.selectedIds());
    if (jobs.empty()) return;
    m_applyCancel = std::make_shared<std::atomic<bool>>(false);
    setApplyState(true, 0.0, QString::fromStdString(clipeffectsrender::applying(jobs.size())));
    const std::string folder = (QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/Recordings")).toStdString();
    // The destructor waits for the job, so `this` outlives it.
    m_applyJob = QtConcurrent::run([this, jobs = std::move(jobs), folder, cancel = m_applyCancel] {
        int shown = 0;
        auto result = clipeffectsrender::run(jobs, folder, [&](double part) {
            if (const int percent = int(part * 100); percent != shown) {
                shown = percent;
                QMetaObject::invokeMethod(this, [this, part] { setApplyState(true, part, m_applyStatus); }, Qt::QueuedConnection);
            }
            return !cancel->load();
        });
        QMetaObject::invokeMethod(this, [this, result = std::move(result)] {
            const auto status = m_tracks ? m_tracks->finishClipEffects(result)
                                         : (clipeffectsrender::discard(result), QString::fromStdString(clipeffectsrender::finished(result, false)));
            setApplyState(false, 1.0, status);
            emit applyFinished();
        }, Qt::QueuedConnection);
    });
}
