#include "trackListModelWrap.h"
#include "common/persistence/sessionstate.h"
#include "trackList/clipwaveform.h"
#include "common/engine/snapshotbuilder.h"
#include "common/mixerpanel.h"
#include <optional>
#include "common/trackEffectsPanel/plugins/tenbandeq/eqpresets.h"
#include "common/trackEffectsPanel/plugins/tenbandeq/eqpresetstore.h"
#include "common/recording/takerecorder.h"
#include <QFileInfo>
#include "common/trackEffectsPanel/plugins/tenbandeq/tenbandeq.h"
#include <QFile>
#include <QSaveFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>

#include <QVariant>
#include <filesystem>
#include <QPointF>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <limits>


namespace {
QVariantList effectList(const EffectState& track);
QVariantList noteList(const std::vector<MidiNote>& notes)
{
    QVariantList list;
    list.reserve(qsizetype(notes.size()));
    for (const auto& n : notes)
        list.append(QVariantMap{{"id", n.id}, {"note", n.note}, {"startBeat", n.startBeat},
                                {"lengthBeats", n.lengthBeats}, {"velocity", n.velocity}});
    return list;
}

QVariantMap clipMap(const TrackList::ClipInfo& clip)
{
    return {{"clipId", clip.clipId}, {"trackId", clip.trackId}, {"laneIndex", clip.laneIndex},
        {"startBeat", clip.startBeat}, {"lengthBeats", clip.lengthBeats},
        {"label", QString::fromStdString(clip.label)}, {"trackColour", QString::fromStdString(clip.colour)},
        {"effectsPrinted", clip.effectsPrinted}, {"gainDb", clip.gainDb},
        {"isRecorded", clip.isRecorded}, {"notes", noteList(clip.notes)},
        {"reversed", clip.reversed}, {"polarityInverted", clip.polarityInverted},
        {"hasEffects", clip.fx.hasEffects()},
        {"fadeInBeats", clip.fadeInBeats}, {"fadeOutBeats", clip.fadeOutBeats},
        {"takeCount", clip.takeCount}, {"activeTake", clip.activeTake},   // restMap G11
        {"hiddenInFolder", clip.hidden}, {"linked", clip.linked}};
}
QVariantList choices(const std::vector<TrackList::TrackChoice>& entries)
{
    QVariantList result;
    for (const auto& entry : entries) result.append(QVariantMap{{"id", QString::fromStdString(entry.id)},
        {"name", QString::fromStdString(entry.name)}, {"hasChildren", entry.hasChildren}, {"current", entry.current}});
    return result;
}
std::optional<std::vector<int>> clipIds(const QVariantList& values)
{
    std::vector<int> result;
    for (const auto& value : values) {
        bool ok = false; const int id = value.toInt(&ok);
        if (!ok) return std::nullopt;
        result.push_back(id);
    }
    return result;
}
}

TrackListModelWrap::TrackListModelWrap(QObject* parent)
    : QAbstractListModel(parent)
    , m_notifiedTrackId(m_state.selectedTrackId())
    , m_notifiedClipId(m_state.selectedClipId())
{
    connect(this, &QAbstractItemModel::dataChanged, this, &TrackListModelWrap::projectChanged);
    connect(this, &TrackListModelWrap::projectChanged, this, &TrackListModelWrap::automationMoved);
    connect(this, &QAbstractItemModel::modelReset, this, &TrackListModelWrap::automationMoved);
    connect(this, &QAbstractItemModel::modelReset, this, &TrackListModelWrap::tempoChangesChanged);   // a project opened
    connect(this, &QAbstractItemModel::modelReset, this, &TrackListModelWrap::markersChanged);
    connect(this, &TrackListModelWrap::historyChanged, this, &TrackListModelWrap::markersChanged);   // edits, undo, redo
    connect(this, &TrackListModelWrap::countChanged, this, &TrackListModelWrap::projectChanged);
    connect(this, &TrackListModelWrap::clipsChanged, this, &TrackListModelWrap::projectChanged);
    connect(this, &TrackListModelWrap::clipsChanged, this, &TrackListModelWrap::historyChanged);
    connect(this, &TrackListModelWrap::historyChanged, this, &TrackListModelWrap::syncUndoHistory);
    connect(this, &TrackListModelWrap::projectChanged, this, &TrackListModelWrap::syncUndoHistory);
    connect(this, &QAbstractItemModel::modelReset, this, &TrackListModelWrap::syncUndoHistory);
    // The selected track's key shift follows a new selection, its harmonium settings and loads.
    connect(this, &TrackListModelWrap::selectedTrackChanged, this, &TrackListModelWrap::syncKeyShift);
    connect(this, &TrackListModelWrap::harmoniumChanged, this, &TrackListModelWrap::syncKeyShift);
    connect(this, &TrackListModelWrap::pianoChanged, this, &TrackListModelWrap::syncKeyShift);
    connect(this, &TrackListModelWrap::projectChanged, this, &TrackListModelWrap::syncKeyShift);
    // The row layout follows the rows and each track's envelope lane (restMap G6).
    connect(this, &QAbstractItemModel::dataChanged, this, &TrackListModelWrap::syncLayout);
    connect(this, &QAbstractItemModel::rowsInserted, this, &TrackListModelWrap::syncLayout);
    connect(this, &QAbstractItemModel::rowsRemoved, this, &TrackListModelWrap::syncLayout);
    connect(this, &QAbstractItemModel::rowsMoved, this, &TrackListModelWrap::syncLayout);
    // The selected row follows the selection and every change of rows.
    connect(this, &TrackListModelWrap::selectedTrackChanged, this, &TrackListModelWrap::syncSelectedRow);
    connect(this, &QAbstractItemModel::rowsInserted, this, &TrackListModelWrap::syncSelectedRow);
    connect(this, &QAbstractItemModel::rowsRemoved, this, &TrackListModelWrap::syncSelectedRow);
    connect(this, &QAbstractItemModel::rowsMoved, this, &TrackListModelWrap::syncSelectedRow);
    connect(this, &QAbstractItemModel::modelReset, this, &TrackListModelWrap::syncSelectedRow);
    connect(this, &QAbstractItemModel::modelReset, this, &TrackListModelWrap::syncLayout);
    // A new or opened project has its own master effects (G9).
    connect(this, &QAbstractItemModel::modelReset, this, &TrackListModelWrap::masterChanged);
}

void TrackListModelWrap::syncLayout()
{
    std::vector<TrackLayout::Row> rows;
    rows.reserve(m_project.tracks().size());
    const auto nest = m_project.nesting();
    for (std::size_t i = 0; i < m_project.tracks().size(); ++i) {
        const auto& track = m_project.tracks()[i];
        rows.push_back({track->volumeEnvelope.shown() && !track->volumeEnvelope.overClips(),
                        track->rowHeight, track->envelopeHeight, nest[i].hidden,     // restMap U9
                        m_state.takeLaneCount(track->id), m_state.parameterLaneHeights(track->id)});
    }
    if (rows == m_layout.rows()) return;
    m_layout.setRowSpecs(std::move(rows));
    emit layoutChanged();
}

void TrackListModelWrap::setTrackRowHeight(double height)
{
    if (height == m_layout.trackHeight()) return;
    m_layout.setTrackHeight(height);
    emit layoutChanged();
}

void TrackListModelWrap::setEnvelopeLaneHeight(double height)
{
    if (height == m_layout.envelopeHeight()) return;
    m_layout.setEnvelopeHeight(height);
    emit layoutChanged();
}

QVariantList TrackListModelWrap::trackHeights() const
{
    QVariantList result;
    for (int row = 0; row < m_layout.count(); ++row) result.append(m_layout.trackHeightOf(row));
    return result;
}

QVariantList TrackListModelWrap::envelopeHeights() const
{
    QVariantList result;
    for (int row = 0; row < m_layout.count(); ++row) result.append(m_layout.envelopeHeightOf(row));
    return result;
}

QVariantList TrackListModelWrap::takeLaneCounts() const
{
    QVariantList result;
    for (int row = 0; row < m_layout.count(); ++row) result.append(m_layout.takeLaneCount(row));
    return result;
}

QVariantList TrackListModelWrap::takeLanesHeights() const
{
    QVariantList result;
    for (int row = 0; row < m_layout.count(); ++row) result.append(m_layout.takeLanesHeight(row));
    return result;
}

QVariantMap TrackListModelWrap::takeLanes() const
{
    QVariantMap result;
    const auto& tempo = m_project.tempo();
    for (const auto& track : m_project.tracks()) {
        QVariantList blocks;
        for (const auto& block : m_state.takeBlocks(track->id)) {
            const double startBeat = tempo.beatAt(double(block.start));
            blocks.append(QVariantMap{{"clipId", block.clipId}, {"take", block.take}, {"startBeat", startBeat},
                                      {"lengthBeats", tempo.beatAt(double(block.start + block.length)) - startBeat},
                                      {"active", block.active}, {"label", QString::fromStdString(takelanes::label(block.take))}});
        }
        result.insert(QString::number(track->id), blocks);
    }
    return result;
}

bool TrackListModelWrap::takeLanesShown(int trackId) const
{
    const auto* track = m_project.findTrack(trackId);
    return track && track->takeLanesShown;
}

bool TrackListModelWrap::toggleTakeLanes(int trackId)
{
    const auto change = m_state.toggleTakeLanes(trackId);
    if (change.changed) notifyEnvelope(trackId, {TakeLanesShownRole});   // dataChanged: the layout follows
    return change.accepted;
}

bool TrackListModelWrap::pickTake(int trackId, int clipId, int take, double fromBeat, double toBeat, bool dragged)
{
    const auto change = m_state.pickTake(trackId, clipId, take, fromBeat, toBeat, dragged);
    if (change.changed) notifyClipEdit(trackId);
    return change.changed;
}

QVariantList TrackListModelWrap::takeWaveform(int trackId, int clipId, int take, int bins, double from, double to) const
{
    QVariantList result;
    const auto clip = m_state.takeClip(trackId, clipId, take);
    const auto audio = clip ? m_state.clipAudio(*clip) : nullptr;
    if (clip && audio) for (const auto& peak : ::clipWaveform(*clip, *audio, m_project.tempo().sampleRate(), bins, from, to))
        result.append(QVariant(QVariantList{peak[0], peak[1]}));
    return result;
}

QVariantList TrackListModelWrap::rowTops() const
{
    QVariantList result;
    for (double top : m_layout.rowTops()) result.append(top);
    return result;
}

namespace {
automation::ParameterId parameterId(const QString& key) { return automation::parameterFromKey(key.toStdString()); }

QVariantList pointList(const std::vector<TrackList::EnvelopePointInfo>& points)
{
    QVariantList result;
    for (const auto& point : points) {
        const auto shape = automation::curveShapeId(point.shape);
        result.append(QVariantMap{{QStringLiteral("beat"), point.beat}, {QStringLiteral("level"), point.level},
                                  {QStringLiteral("shape"), QString::fromUtf8(shape.data(), qsizetype(shape.size()))}});
    }
    return result;
}
}

void TrackListModelWrap::notifyEnvelope(int trackId, const QList<int>& roles)
{
    const int row = rowForTrackId(trackId);
    if (row >= 0) emit dataChanged(index(row), index(row), roles);
}

QVariantMap TrackListModelWrap::envelopeChoices(int trackId) const
{
    const auto list = [](const std::vector<TrackList::ParameterChoice>& choices) {
        QVariantList result;
        for (const auto& c : choices)
            result.append(QVariantMap{{"key", QString::fromStdString(automation::parameterKey(c.id))}, {"name", QString::fromStdString(c.name)}, {"shown", c.shown}});
        return result;
    };
    QVariantList track, effects;
    for (const auto& group : m_state.parameterChoices(trackId)) {
        if (group.title.empty()) track = list(group.choices);
        else effects.append(QVariantMap{{"title", QString::fromStdString(group.title)}, {"choices", list(group.choices)}});
    }
    return {{"track", track}, {"effects", effects}};
}

QVariantList TrackListModelWrap::parameterLaneTops() const
{
    QVariantList result;
    for (int row = 0; row < m_layout.count(); ++row) {
        QVariantList tops;
        for (double top : m_layout.parameterLaneTops(row)) tops.append(top);
        result.append(QVariant(tops));
    }
    return result;
}

QVariantMap TrackListModelWrap::envelopePans() const
{
    QVariantMap result;
    for (const auto& [id, pan] : m_state.envelopePans(m_playhead)) result.insert(QString::number(id), pan);
    return result;
}

void TrackListModelWrap::setPlayhead(qint64 samples)
{
    if (samples == m_playhead) return;
    m_playhead = samples;
    if (m_state.hasActiveParameterEnvelopes()) emit automationMoved();
}

int TrackListModelWrap::addEnvelopePoint(int trackId, double beat, double level, const QString& parameter)
{
    const int point = m_state.addEnvelopePointAtBeat(trackId, beat, level, parameterId(parameter));
    if (point >= 0) { notifyEnvelope(trackId, {EnvelopePointsRole, ParameterEnvelopesRole}); emit historyChanged(); }
    return point;
}

bool TrackListModelWrap::moveEnvelopePoint(int trackId, int point, double beat, double level, bool continueEdit, const QString& parameter)
{
    const auto change = m_state.moveEnvelopePointAtBeat(trackId, point, beat, level, continueEdit, parameterId(parameter));
    if (change.changed) { notifyEnvelope(trackId, {EnvelopePointsRole, ParameterEnvelopesRole}); emit historyChanged(); }
    return change.accepted;
}

bool TrackListModelWrap::removeEnvelopePoint(int trackId, int point, const QString& parameter)
{
    const auto change = m_state.removeEnvelopePoint(trackId, point, parameterId(parameter));
    if (change.changed) { notifyEnvelope(trackId, {EnvelopePointsRole, ParameterEnvelopesRole}); emit historyChanged(); }
    return change.accepted;
}

bool TrackListModelWrap::setEnvelopePointShape(int trackId, int point, const QString& shape, const QString& parameter)
{
    const auto known = automation::curveShapeFromId(shape.toStdString());
    if (!known) return false;
    const auto change = m_state.setEnvelopePointShape(trackId, point, *known, parameterId(parameter));
    if (change.changed) { notifyEnvelope(trackId, {EnvelopePointsRole, ParameterEnvelopesRole}); emit historyChanged(); }
    return change.accepted;
}

QVariantList TrackListModelWrap::envelopeShapes() const
{
    QVariantList result;
    for (int i = 0; i < automation::curveShapeCount; ++i) {
        const auto shape = static_cast<automation::CurveShape>(i);
        const auto id = automation::curveShapeId(shape), name = automation::curveShapeName(shape);
        result.append(QVariantMap{{QStringLiteral("id"), QString::fromUtf8(id.data(), qsizetype(id.size()))},
                                  {QStringLiteral("name"), QString::fromUtf8(name.data(), qsizetype(name.size()))}});
    }
    return result;
}

double TrackListModelWrap::envelopeLevelAt(int trackId, double beat, const QString& parameter) const
{
    return m_state.envelopeLevelAtBeat(trackId, beat, parameterId(parameter));
}

QVariantList TrackListModelWrap::envelopeCurve(int trackId, double fromBeat, double toBeat, int steps, const QString& parameter) const
{
    QVariantList result;
    for (const auto& sample : m_state.envelopeCurve(trackId, fromBeat, toBeat, steps, parameterId(parameter)))
        result.append(QPointF(sample.beat, sample.level));
    return result;
}

bool TrackListModelWrap::setEnvelopeBypassed(int trackId, bool bypassed, const QString& parameter)
{
    const auto change = m_state.setEnvelopeBypassed(trackId, bypassed, parameterId(parameter));
    if (change.changed) { notifyEnvelope(trackId, {EnvelopeBypassedRole, ParameterEnvelopesRole}); emit historyChanged(); }
    return change.accepted;
}

bool TrackListModelWrap::setEnvelopeShown(int trackId, bool shown, const QString& parameter)
{
    const auto change = m_state.setEnvelopeShown(trackId, shown, parameterId(parameter));
    // Showing may also add the start point (restMap G6).
    if (change.changed) notifyEnvelope(trackId, {EnvelopeShownRole, EnvelopePointsRole, ParameterEnvelopesRole});
    return change.accepted;
}

bool TrackListModelWrap::toggleEnvelopeShown(int trackId)
{
    const auto* track = m_project.findTrack(trackId);
    return track && setEnvelopeShown(trackId, !track->volumeEnvelope.shown());
}

bool TrackListModelWrap::setEnvelopeOverClips(int trackId, bool overClips, const QString& parameter)
{
    const auto change = m_state.setEnvelopeOverClips(trackId, overClips, parameterId(parameter));
    if (change.changed) notifyEnvelope(trackId, {EnvelopeOverClipsRole, ParameterEnvelopesRole});
    return change.accepted;
}

double TrackListModelWrap::envelopeDb(double level) const
{
    return automation::envelopescale::dbForLevel(level);
}

QString TrackListModelWrap::envelopeDbText(double level, const QString& parameter) const
{
    return QString::fromStdString(automation::levelText(parameterId(parameter), level));
}

double TrackListModelWrap::envelopeUnityLevel() const
{
    return automation::envelopescale::unityLevel();
}

int TrackListModelWrap::selectedKeyShift() const
{
    const auto* track = m_project.findTrack(m_state.selectedTrackId());
    return track ? track->keyShift() : 0;
}

void TrackListModelWrap::syncKeyShift()
{
    const int current = selectedKeyShift();
    if (m_notifiedKeyShift == current) return;
    m_notifiedKeyShift = current;
    emit selectedKeyShiftChanged(current);
}

int TrackListModelWrap::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_project.tracks().size());
}

QVariant TrackListModelWrap::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount())
        return {};

    const auto& track = *m_project.tracks()[static_cast<std::size_t>(index.row())];
    switch (role) {
    case Qt::DisplayRole:
    case Qt::EditRole:
    case NameRole:
        return QString::fromStdString(track.name);
    case TrackIdRole:
        return track.id;
    case ColourRole:
        return QString::fromStdString(track.colour);
    case KindRole:
        return QString::fromStdString(trackKindName(track.kind));
    case LiveInputRole:
        return track.hasLiveInput();
    case CanMonitorRole:
        return track.canMonitor();
    case RecordDryRole:
        return track.recordDry;
    case RecordsWithFxRole:
        return track.recordsWithFx();
    case TypeRole:
        return QString::fromStdString(track.type);
    case SoloRole:
        return track.solo;
    case MutedRole:
        return track.muted;
    case RecordArmedRole:
        return track.recordArmed;
    case MonitorEnabledRole:
        return track.monitorEnabled;
    case InputPortRole:
        return QString::fromStdString(track.inputPort);
    case VolumeRole:
        return track.volume;
    case PanRole:
        return track.pan;
    case StripWidthRole:
        return track.stripWidth;
    case TrackHeightRole:
        return track.rowHeight;
    case EnvelopeHeightRole:
        return track.envelopeHeight;
    case EqBandsRole: {
        QVariantList bands;
        for (float gain : track.eqGainDb)
            bands.push_back(gain);
        return bands;
    }
    case ClipsRole: {
        QVariantList result;
        for (const auto& clip : m_state.clips()) if (clip.trackId == track.id) result.append(clipMap(clip));
        return result;
    }
    case EffectsRole:
        return effectList(track);
    case EnvelopeShownRole:
        return track.volumeEnvelope.shown();
    case EnvelopeOverClipsRole:
        return track.volumeEnvelope.overClips();
    case EnvelopeBypassedRole:
        return track.volumeEnvelope.bypassed();
    case FolderDepthRole: return m_project.nesting()[std::size_t(index.row())].depth;
    case IsFolderRole: return track.isFolder();
    case FolderCollapsedRole: return track.collapsed;
    case HiddenInFolderRole: return m_project.nesting()[std::size_t(index.row())].hidden;
    case FolderHasTracksRole: return m_project.nesting()[std::size_t(index.row())].hasChildren;
    case InFolderRole: return m_project.nesting()[std::size_t(index.row())].parentId != 0;
    case TakesInputRole: return track.takesInput();
    case TakeLanesShownRole: return track.takeLanesShown;
    case EnvelopePointsRole: return pointList(m_state.envelopePointBeats(track.id));
    case ParameterEnvelopesRole: {
        QVariantList result;
        for (const auto& lane : m_state.parameterLanes(track.id))
            result.append(QVariantMap{{"key", QString::fromStdString(automation::parameterKey(lane.id))}, {"title", QString::fromStdString(lane.title)},
                                      {"lane", lane.lane}, {"height", lane.height}, {"overClips", lane.overClips}, {"bypassed", lane.bypassed},
                                      {"points", pointList(m_state.envelopePointBeats(track.id, lane.id))}});
        return result;
    }
    default:
        return {};
    }
}

namespace {
// A track's (or the master's, or a clip's) insert effects for QML: [{id, type, title,
// subtitle, removable}] in chain order.
QVariantList effectList(const EffectState& track)
{
    QVariantList result;
    for (const auto& slot : track.effects) {
        const auto* effect = effectchain::find(slot.type);
        result.append(QVariantMap{
            {QStringLiteral("id"), slot.id},
            {QStringLiteral("type"), QString::fromStdString(slot.type)},
            {QStringLiteral("title"), effect ? QString::fromUtf8(effect->title.data(), qsizetype(effect->title.size())) : QString()},
            {QStringLiteral("subtitle"), effect ? QString::fromUtf8(effect->subtitle.data(), qsizetype(effect->subtitle.size())) : QString()},
            {QStringLiteral("removable"), effectchain::canRemove(slot.type)}});
    }
    return result;
}
}

QVariantList TrackListModelWrap::masterEffects() const { return effectList(m_project.master()); }

QVariantList TrackListModelWrap::masterEqBands() const
{
    QVariantList bands;
    for (float gain : m_project.master().eqGainDb) bands.push_back(gain);
    return bands;
}

QHash<int, QByteArray> TrackListModelWrap::roleNames() const
{
    return {
        {TrackIdRole, "trackId"},
        {ColourRole, "trackColour"},
        {NameRole, "name"},
        {KindRole, "kind"},
        {TypeRole, "trackType"},
        {SoloRole, "isSolo"},
        {MutedRole, "isMuted"},
        {RecordArmedRole, "isRecordArmed"},
        {MonitorEnabledRole, "monitorEnabled"},
        {InputPortRole, "inputPort"},
        {VolumeRole, "volume"},
        {PanRole, "pan"},
        {StripWidthRole, "stripWidth"},
        {TrackHeightRole, "trackHeight"},
        {EnvelopeHeightRole, "envelopeHeight"},
        {ClipsRole, "clips"},
        {EqBandsRole, "eqBands"},
        {EffectsRole, "effects"},
        {LiveInputRole, "hasLiveInput"},
        {CanMonitorRole, "canMonitor"},
        {RecordsWithFxRole, "recordsWithFx"},
        {RecordDryRole, "recordDry"},
        {EnvelopeShownRole, "envelopeShown"},
        {EnvelopeOverClipsRole, "envelopeOverClips"},
        {EnvelopeBypassedRole, "envelopeBypassed"},
        {EnvelopePointsRole, "envelopePoints"},
        {ParameterEnvelopesRole, "parameterEnvelopes"},
        {FolderDepthRole, "folderDepth"},
        {IsFolderRole, "isFolder"},
        {FolderCollapsedRole, "folderCollapsed"},
        {HiddenInFolderRole, "hiddenInFolder"},
        {FolderHasTracksRole, "folderHasTracks"},
        {InFolderRole, "inFolder"},
        {TakesInputRole, "takesInput"},
        {TakeLanesShownRole, "takeLanesShown"}
    };
}

QVariantList TrackListModelWrap::clips() const
{
    QVariantList result;
    for (const auto& clip : m_state.clips()) result.append(clipMap(clip));
    return result;
}

QVariantList TrackListModelWrap::clipWaveform(int trackId, int clipId, int bins, double from, double to) const
{
    QVariantList result;
    const auto* clip = m_state.findClip(trackId, clipId);
    const auto audio = clip ? m_state.clipAudio(*clip) : nullptr;   // reversed clips: their reversed copy
    if (clip && audio) for (const auto& peak : ::clipWaveform(*clip, *audio, m_project.tempo().sampleRate(), bins, from, to))
        result.append(QVariant(QVariantList{peak[0], peak[1]}));
    return result;
}

bool TrackListModelWrap::setData(const QModelIndex& idx, const QVariant& value, int role)
{
    if (!idx.isValid() || idx.row() < 0 || idx.row() >= rowCount()) return false;
    const int id = m_state.trackIdAt(idx.row());
    switch (role) {
    case ColourRole: return setTrackColour(id, value.toString());
    case Qt::DisplayRole: case Qt::EditRole: case NameRole: return renameTrack(id, value.toString());
    case SoloRole: return setSolo(id, value.toBool());
    case MutedRole: return setMuted(id, value.toBool());
    case MonitorEnabledRole: return setMonitorEnabled(id, value.toBool());
    case RecordArmedRole: return setRecordArmed(id, value.toBool());
    case InputPortRole: return setTrackInputPort(id, value.toString());
    case VolumeRole: return setVolume(id, value.toDouble());
    case PanRole: return setPan(id, value.toDouble());
    case StripWidthRole: return setStripWidth(id, value.toDouble());
    default: return false;
    }
}

Qt::ItemFlags TrackListModelWrap::flags(const QModelIndex& index) const
{
    if (!index.isValid())
        return Qt::NoItemFlags;
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable;
}

void TrackListModelWrap::syncSelectedRow()
{
    const int current = m_state.selectedRow();
    if (m_notifiedSelectedRow == current) return;
    m_notifiedSelectedRow = current;
    emit selectedRowChanged();
}

void TrackListModelWrap::syncSelectionState()
{
    const int currentClip = m_state.selectedClipId();
    if (m_notifiedClipId != currentClip) {
        m_notifiedClipId = currentClip;
        emit selectedClipChanged(m_notifiedClipId);
    }
    const int currentTrack = m_state.selectedTrackId();
    if (m_notifiedTrackId != currentTrack) {
        m_notifiedTrackId = currentTrack;
        emit selectedTrackChanged(m_notifiedTrackId);
    }
}

int TrackListModelWrap::appendTrack(const std::function<int()>& insert)
{
    const int row = rowCount();
    beginInsertRows({}, row, row);
    const int id = insert();
    endInsertRows(); emit countChanged();
    syncSelectionState();
    return id;
}

bool TrackListModelWrap::selectTrack(int id)
{
    if (id >= 0 && !m_project.findTrack(id)) return false;
    m_state.selectTrack(id);
    syncSelectionState();
    return true;
}

void TrackListModelWrap::setSelectedClipId(int id)
{
    m_state.selectClipById(id);
    syncSelectionState();
}

void TrackListModelWrap::selectClip(int trackId, int clipId)
{
    if (!m_state.selectClip(trackId, clipId)) return;
    syncSelectionState();
}

bool TrackListModelWrap::setClipGain(int trackId, int clipId, double gainDb, bool continueEdit)
{
    const auto change = m_state.setClipGain(trackId, clipId, gainDb, continueEdit);
    if (change.changed) {
        notifyClipGainEdit(trackId);
    }
    return change.accepted;
}

bool TrackListModelWrap::setClipFade(int trackId, int clipId, bool fadeOut, double beats, bool continueEdit)
{
    const auto change = m_state.setClipFade(trackId, clipId, fadeOut, beats, continueEdit);
    if (change.changed) notifyClipEdit(trackId);
    return change.accepted;
}

QVariantList TrackListModelWrap::clipNotes(int trackId, int clipId) const
{
    return noteList(m_state.clipNotes(trackId, clipId));
}

bool TrackListModelWrap::setClipNotes(int trackId, int clipId, std::vector<MidiNote> notes)
{
    const auto change = m_state.setClipNotes(trackId, clipId, std::move(notes));
    if (change.changed) notifyClipEdit(trackId);
    return change.accepted;
}

double TrackListModelWrap::clipGain(int trackId, int clipId) const
{
    const auto* clip = m_state.findClip(trackId, clipId);
    return clip ? clip->gainDb : 0.0;
}

int TrackListModelWrap::addAudioTrack()
{
    return appendTrack([this] { return m_state.addAudioTrack(); });
}

int TrackListModelWrap::addVocalTrack()
{
    return appendTrack([this] { return m_state.addVocalTrack(); });
}

int TrackListModelWrap::addInstrumentTrack()
{
    return appendTrack([this] { return m_state.addInstrumentTrack(); });
}

int TrackListModelWrap::addInstrumentTrackOfType(const QString& type)
{
    const auto id = type.toStdString();
    if (!TrackList::isInstrumentType(id)) return -1;
    return appendTrack([this, &id] { return m_state.addInstrumentTrackOfType(id); });
}

int TrackListModelWrap::rowForTrackId(int id) const { return m_state.indexOfTrack(id); }

bool TrackListModelWrap::renameTrack(int id, const QString& name)
{
    const auto change = m_state.renameTrack(id, name.toStdString());
    if (change.changed) { const auto idx = index(rowForTrackId(id)); emit dataChanged(idx, idx, {NameRole, Qt::DisplayRole, Qt::EditRole}); }
    return change.accepted;
}

bool TrackListModelWrap::clearTrackColour(int id)
{
    const auto change = m_state.clearTrackColour(id);
    if (change.changed) { const auto idx = index(rowForTrackId(id)); emit dataChanged(idx, idx, {ColourRole}); emit clipsChanged(); }
    return change.accepted;
}

bool TrackListModelWrap::setTrackColour(int id, const QString& colour)
{
    const auto change = m_state.setTrackColour(id, colour.toStdString());
    if (change.changed) { const auto idx = index(rowForTrackId(id)); emit dataChanged(idx, idx, {ColourRole}); emit clipsChanged(); }
    return change.accepted;
}

bool TrackListModelWrap::moveTrack(int id, int destination)
{
    return applyMove(m_state.trackMove(id, destination));
}

bool TrackListModelWrap::beginTrackDrag(int id, double pressY)
{
    const bool started = m_state.beginTrackDrag(id, pressY, m_layout);
    emit trackDragChanged();
    return started;
}

bool TrackListModelWrap::dragTrackTo(double y)
{
    const bool moved = m_state.dragTrackTo(y, m_layout);
    emit trackDragChanged();
    return moved;
}

bool TrackListModelWrap::endTrackDrag()
{
    const auto move = m_state.endTrackDrag();             // the offsets are 0 from here on
    const bool moved = applyMove(move);
    emit trackDragChanged();
    return moved;
}

void TrackListModelWrap::cancelTrackDrag()
{
    m_state.endTrackDrag();
    emit trackDragChanged();
}

QVariantList TrackListModelWrap::dragOffsets() const
{
    QVariantList result;
    for (double offset : m_state.dragOffsets(m_layout)) result.append(offset);
    return result;
}

bool TrackListModelWrap::moveIntoFolder(int id, int folderId) { return applyMove(m_state.folderMove(id, folderId)); }
bool TrackListModelWrap::moveOutOfFolder(int id) { return applyMove(m_state.outOfFolderMove(id)); }

bool TrackListModelWrap::applyMove(const std::optional<TrackList::TrackMove>& move)
{
    if (!move) return false;
    // Qt's rows: [first, last] go before `destination`, counted in the list as it is now.
    const int first = int(move->from), last = int(move->from + move->count) - 1;
    const int destination = int(move->to > move->from ? move->to + move->count : move->to);
    const bool rowsMove = move->to != move->from;          // Qt refuses a move to the same place
    if (rowsMove && !beginMoveRows({}, first, last, {}, destination)) return false;
    const auto change = m_state.applyMove(*move);
    if (rowsMove) endMoveRows();
    if (change.changed) notifyNesting();
    if (rowsMove || change.changed) emit clipsChanged();
    return change.accepted;
}

QVariantList TrackListModelWrap::folderTargets(int id) const
{
    QVariantList result;
    for (const auto& target : m_state.folderTargets(id))
        result.append(QVariantMap{{QStringLiteral("id"), target.id}, {QStringLiteral("name"), QString::fromStdString(target.name)}});
    return result;
}

bool TrackListModelWrap::canChangeInstrument(int id) const { return m_state.canChangeInstrument(id); }

QVariantList TrackListModelWrap::changeInstrumentChoices(int id, const QString& group) const
{
    return choices(m_state.changeInstrumentChoices(id, group.toStdString()));
}

bool TrackListModelWrap::changeInstrument(int id, const QString& type)
{
    const auto change = m_state.changeInstrument(id, type.toStdString());
    if (change.changed) notifyInstrumentChanged(id);
    return change.accepted;
}

void TrackListModelWrap::notifyInstrumentChanged(int id)
{
    const auto idx = index(rowForTrackId(id));
    emit dataChanged(idx, idx);                            // type, name, pages, input flags
    syncKeyShift();
    emit acousticGuitarChanged(id);
    emit clipsChanged();                                   // the piano roll names the new instrument's keys
    emit projectChanged();                                 // the engine makes the new instrument
    emit historyChanged();
}

QString TrackListModelWrap::instrumentPage(int id) const { return QString::fromStdString(m_state.instrumentPage(id)); }

bool TrackListModelWrap::setFolderCollapsed(int id, bool collapsed)
{
    const auto change = m_state.setFolderCollapsed(id, collapsed);
    if (change.changed) { notifyNesting(); emit clipsChanged(); emit projectChanged(); }
    return change.accepted;
}

void TrackListModelWrap::notifyNesting()
{
    if (count() > 0)
        emit dataChanged(index(0), index(count() - 1), {FolderDepthRole, IsFolderRole, FolderCollapsedRole, HiddenInFolderRole,
                                                        FolderHasTracksRole, InFolderRole});
}

bool TrackListModelWrap::removeTrack(int id)
{
    if (!m_state.canRemoveTrack(id)) return false;
    const int row = rowForTrackId(id);
    beginRemoveRows({}, row, row); m_state.removeTrack(id); endRemoveRows();
    notifyTrackCountChanged();
    notifyNesting();
    return true;
}

void TrackListModelWrap::notifyTrackCountChanged()
{
    syncSelectionState();
    emit countChanged(); emit contentEndBeatsChanged(); emit clipsChanged();
    emit cleanMonitorChanged(cleanMonitorArmed()); emit cleanMonitorInputChanged();
    emit cleanMonitorGainChanged(cleanMonitorGain()); emit cleanMonitorEqChanged();
}

int TrackListModelWrap::trackIdAt(int row) const { return m_state.trackIdAt(row); }

bool TrackListModelWrap::notifyTrackChanged(int id, int role, TrackList::Change change)
{
    if (change.changed && id == Project::MasterTrackId) {   // the master has no row (G9)
        emit masterChanged();
        emit projectChanged();
        return change.accepted;
    }
    if (change.changed && Project::isClipEffectsId(id)) {    // a clip's effects (R2): its data
        notifyClipEdit(-1);
        return change.accepted;
    }
    if (change.changed) {
        const auto idx = index(rowForTrackId(id)); emit dataChanged(idx, idx, {role});
        if (role == SoloRole || role == MutedRole) emit cleanMonitorGainChanged(cleanMonitorGain());
    }
    return change.accepted;
}

bool TrackListModelWrap::setSolo(int id, bool value)
{
    return notifyTrackChanged(id, SoloRole, m_state.setSolo(id, value));
}

bool TrackListModelWrap::setMuted(int id, bool value)
{
    return notifyTrackChanged(id, MutedRole, m_state.setMuted(id, value));
}

bool TrackListModelWrap::setRecordDry(int id, bool value)
{
    const auto change = m_state.setRecordDry(id, value);
    if (change.changed) { const auto idx = index(rowForTrackId(id)); emit dataChanged(idx, idx, {RecordDryRole, RecordsWithFxRole}); }
    return change.accepted;
}

bool TrackListModelWrap::setRecordArmed(int id, bool value)
{
    return notifyTrackChanged(id, RecordArmedRole, m_state.setRecordArmed(id, value));
}

bool TrackListModelWrap::setMonitorEnabled(int id, bool value)
{
    const auto change = m_state.setMonitorEnabled(id, value);
    notifyTrackChanged(id, MonitorEnabledRole, change);
    if (change.changed) {
        emit cleanMonitorChanged(cleanMonitorArmed()); emit cleanMonitorInputChanged();
        emit cleanMonitorGainChanged(cleanMonitorGain()); emit cleanMonitorEqChanged();
    }
    return change.accepted;
}

bool TrackListModelWrap::cleanMonitorArmed() const { return m_state.cleanMonitor().enabled; }

QString TrackListModelWrap::cleanMonitorInput() const { return QString::fromStdString(m_state.cleanMonitor().input); }

double TrackListModelWrap::cleanMonitorGain() const { return m_state.cleanMonitor().gain; }

QVariantList TrackListModelWrap::cleanMonitorEqBands() const
{
    QVariantList bands;
    for (float gain : m_state.cleanMonitor().eq) bands.append(gain);
    return bands;
}

const chaoseq::Settings* TrackListModelWrap::chaosEq(int trackId) const
{
    const auto* track = m_project.effects(trackId);   // a track, the master or a clip
    return track ? &track->chaosEq : nullptr;
}

std::optional<mixfx::Settings> TrackListModelWrap::mixEffect(int trackId, std::string_view type) const
{
    return m_state.mixEffect(trackId, type);
}

QString TrackListModelWrap::learnNoise(int effectsId, double startBeat, double endBeat)
{
    const auto before = m_state.mixEffect(effectsId, mixfx::Denoise);
    const auto error = m_state.learnNoise(effectsId, startBeat, endBeat);
    if (error.empty() && before != m_state.mixEffect(effectsId, mixfx::Denoise))
        emit mixEffectChanged(effectsId, QString::fromUtf8(mixfx::Denoise.data(), qsizetype(mixfx::Denoise.size())));
    return QString::fromStdString(error);
}

bool TrackListModelWrap::forgetNoise(int effectsId)
{
    auto settings = m_state.mixEffect(effectsId, mixfx::Denoise);
    if (!settings) return false;
    settings->profile.clear();
    return setMixEffect(effectsId, QString::fromUtf8(mixfx::Denoise.data(), qsizetype(mixfx::Denoise.size())), *settings);
}

bool TrackListModelWrap::setMixEffect(int trackId, const QString& type, const mixfx::Settings& settings)
{
    const auto change = m_state.setMixEffect(trackId, type.toStdString(), settings);
    if (change.changed) emit mixEffectChanged(trackId, type);
    return change.accepted;
}

bool TrackListModelWrap::setMixEffectKey(int trackId, const QString& type, int keyTrack)
{
    const auto change = m_state.setMixEffectKey(trackId, type.toStdString(), keyTrack);
    if (change.changed) { emit mixEffectChanged(trackId, type); emit projectChanged(); }
    return change.accepted;
}

bool TrackListModelWrap::isMixEffect(const QString& type) const
{
    return mixfx::find(type.toStdString()) != nullptr;
}

bool TrackListModelWrap::setChaosEq(int trackId, const chaoseq::Settings& settings)
{
    const auto change = m_state.setChaosEq(trackId, settings);
    if (change.changed) emit chaosEqChanged(trackId);
    if (change.needsRebuild) emit projectChanged();
    return change.accepted;
}

const drumkit::Settings* TrackListModelWrap::drumKit(int trackId) const
{
    const auto* track = m_project.findTrack(trackId);
    return track ? track->drumKitSettings() : nullptr;
}

bool TrackListModelWrap::setDrumKit(int trackId, const drumkit::Settings& settings)
{
    if (!drumKit(trackId)) return false;
    const auto before = *drumKit(trackId);
    const auto change = m_state.setDrumKit(trackId, settings);
    if (change.accepted && !(before == *drumKit(trackId))) emit drumKitChanged(trackId);
    return change.accepted;
}

const piano::Settings* TrackListModelWrap::piano(int trackId) const
{
    const auto* track = m_project.findTrack(trackId);
    return track ? track->pianoSettings() : nullptr;
}

const chords::Settings* TrackListModelWrap::chords(int trackId) const
{
    const auto* track = m_project.findTrack(trackId);
    return track ? track->chordsSettings() : nullptr;
}

bool TrackListModelWrap::setChords(int trackId, const chords::Settings& settings)
{
    if (!chords(trackId)) return false;
    const auto before = *chords(trackId);
    const auto change = m_state.setChords(trackId, settings);
    if (change.accepted && !(before == *chords(trackId))) {
        emit chordsChanged(trackId);
        if (before.instrument != chords(trackId)->instrument) {
            // Its instrument page is another one now, and the guitar page edits another guitar.
            notifyTrackChanged(trackId, EffectsRole, {true, true});
            emit acousticGuitarChanged(trackId);
        }
    }
    return change.accepted;
}

bool TrackListModelWrap::setPiano(int trackId, const piano::Settings& settings)
{
    if (!piano(trackId)) return false;
    const auto before = *piano(trackId);
    const auto change = m_state.setPiano(trackId, settings);
    if (change.accepted && !(before == *piano(trackId))) emit pianoChanged(trackId);
    return change.accepted;
}

const electrodrums::Settings* TrackListModelWrap::electroDrums(int trackId) const
{
    const auto* track = m_project.findTrack(trackId);
    return track ? track->electroDrumsSettings() : nullptr;
}

bool TrackListModelWrap::setElectroDrums(int trackId, const electrodrums::Settings& settings)
{
    if (!electroDrums(trackId)) return false;
    const auto before = *electroDrums(trackId);
    const auto change = m_state.setElectroDrums(trackId, settings);
    if (change.accepted && !(before == *electroDrums(trackId))) emit electroDrumsChanged(trackId);
    return change.accepted;
}

const synth::Settings* TrackListModelWrap::synth(int trackId) const
{
    const auto* track = m_project.findTrack(trackId);
    return track ? track->synthSettings() : nullptr;
}

bool TrackListModelWrap::setSynth(int trackId, const synth::Settings& settings)
{
    if (!synth(trackId)) return false;
    const auto before = *synth(trackId);
    const auto change = m_state.setSynth(trackId, settings);
    if (change.accepted && !(before == *synth(trackId))) emit synthChanged(trackId);
    return change.accepted;
}

const bass::Settings* TrackListModelWrap::bass(int trackId) const
{
    const auto* track = m_project.findTrack(trackId);
    return track ? track->bassSettings() : nullptr;
}

bool TrackListModelWrap::setBass(int trackId, const bass::Settings& settings)
{
    if (!bass(trackId)) return false;
    const auto before = *bass(trackId);
    const auto change = m_state.setBass(trackId, settings);
    if (change.accepted && !(before == *bass(trackId))) emit bassChanged(trackId);
    return change.accepted;
}

const acousticguitar::Settings* TrackListModelWrap::acousticGuitar(int trackId) const
{
    const auto* track = m_project.findTrack(trackId);
    return track ? track->playedGuitar() : nullptr;
}

QString TrackListModelWrap::guitarPageType(int trackId) const
{
    const auto* track = m_project.findTrack(trackId);
    return track ? QString::fromStdString(track->guitarPageType()) : QString();
}

bool TrackListModelWrap::setAcousticGuitar(int trackId, const acousticguitar::Settings& settings)
{
    if (!acousticGuitar(trackId)) return false;
    const auto before = *acousticGuitar(trackId);
    const auto change = m_state.setAcousticGuitar(trackId, settings);
    if (change.accepted && !(before == *acousticGuitar(trackId))) emit acousticGuitarChanged(trackId);
    return change.accepted;
}

const strings::Settings* TrackListModelWrap::strings(int trackId) const
{
    const auto* track = m_project.findTrack(trackId);
    return track ? track->stringsSettings() : nullptr;
}

bool TrackListModelWrap::setStrings(int trackId, const strings::Settings& settings)
{
    if (!strings(trackId)) return false;
    const auto before = *strings(trackId);
    const auto change = m_state.setStrings(trackId, settings);
    if (change.accepted && !(before == *strings(trackId))) emit stringsChanged(trackId);
    return change.accepted;
}

const harmonium::Settings* TrackListModelWrap::harmonium(int trackId) const
{
    const auto* track = m_project.findTrack(trackId);
    return track ? track->harmoniumSettings() : nullptr;
}

bool TrackListModelWrap::setHarmonium(int trackId, const harmonium::Settings& settings)
{
    if (!harmonium(trackId)) return false;
    const auto before = *harmonium(trackId);
    const auto change = m_state.setHarmonium(trackId, settings);
    if (change.accepted && !(before == *harmonium(trackId))) emit harmoniumChanged(trackId);
    return change.accepted;
}

bool TrackListModelWrap::setEqBand(int id, int band, double gain)
{
    const auto change = m_state.setEqBand(id, band, gain);
    notifyTrackChanged(id, EqBandsRole, change);
    if (change.changed && m_state.isMonitored(id)) emit cleanMonitorEqChanged();
    return change.accepted;
}

void TrackListModelWrap::setNewTrackRecordDry(bool dry)
{
    m_state.setNewTrackRecordDry(dry);
    if (m_newTrackRecordDry == dry) return;
    m_newTrackRecordDry = dry;
    emit newTrackRecordDryChanged();
}

int TrackListModelWrap::addTrackEffect(int trackId, const QString& type)
{
    const int id = m_state.addTrackEffect(trackId, type.toStdString());
    notifyTrackChanged(trackId, EffectsRole, {id > 0, id > 0});
    return id;
}

void TrackListModelWrap::importEffectChain(int trackId, const persistence::chainjson::ImportPlan& plan)
{
    const auto done = m_state.importEffectChain(trackId, plan);
    const TrackList::Change changed{true, true};
    if (done.chords) emit chordsChanged(trackId);
    if (done.chordsInstrument || done.effects) notifyTrackChanged(trackId, EffectsRole, changed);
    if (done.effects) notifyEffectsRestored(trackId);   // envelopes of effects that left
    if (done.chordsInstrument) emit acousticGuitarChanged(trackId);
    if (done.eq) {
        notifyTrackChanged(trackId, EqBandsRole, changed);
        if (m_state.isMonitored(trackId)) emit cleanMonitorEqChanged();
    }
    if (done.chaosEq) emit chaosEqChanged(trackId);
    if (done.needsRebuild) emit projectChanged();
    if (done.harmonium) emit harmoniumChanged(trackId);
    if (done.drumkit) emit drumKitChanged(trackId);
    if (done.electrodrums) emit electroDrumsChanged(trackId);
    if (done.piano) emit pianoChanged(trackId);
    if (done.synth) emit synthChanged(trackId);
    if (done.bass) emit bassChanged(trackId);
    if (done.acousticGuitar) emit acousticGuitarChanged(trackId);
    if (done.strings) emit stringsChanged(trackId);
    for (const auto& type : done.mixEffects) emit mixEffectChanged(trackId, QString::fromStdString(type));
}

bool TrackListModelWrap::removeTrackEffect(int trackId, int effectId)
{
    const bool ok = notifyTrackChanged(trackId, EffectsRole, m_state.removeTrackEffect(trackId, effectId));
    notifyEnvelope(trackId, {ParameterEnvelopesRole});   // its envelopes went with it
    emit historyChanged();
    return ok;
}

void TrackListModelWrap::notifyEffectsRestored(int trackId)
{
    notifyEnvelope(trackId, {EffectsRole, ParameterEnvelopesRole});
    emit historyChanged();
}

std::optional<mixfx::Settings> TrackListModelWrap::heardMixEffect(int trackId, std::string_view type) const
{
    return m_state.heardMixEffect(trackId, type, m_playhead);
}

bool TrackListModelWrap::setMixEffectControl(int trackId, const QString& type, const QString& control, double value)
{
    const auto change = m_state.setMixEffectControl(trackId, type.toStdString(), control.toStdString(), value);
    if (change.changed) emit mixEffectChanged(trackId, type);
    return change.accepted;
}

bool TrackListModelWrap::moveTrackEffect(int trackId, int effectId, int toIndex)
{
    return notifyTrackChanged(trackId, EffectsRole, m_state.moveTrackEffect(trackId, effectId, toIndex));
}

QVariantList TrackListModelWrap::addableEffects(int trackId) const
{
    QVariantList result;
    const auto* track = m_project.effects(trackId);   // a track, the master or a clip
    if (!track || m_state.trackLocked(trackId)) return result;
    const auto text = [](std::string_view s) { return QString::fromUtf8(s.data(), qsizetype(s.size())); };
    for (const auto type : effectchain::addableEffects(track->effects)) {
        const auto* effect = effectchain::find(type);
        result.append(QVariantMap{{QStringLiteral("type"), text(type)}, {QStringLiteral("title"), text(effect->title)},
                                  {QStringLiteral("subtitle"), text(effect->subtitle)}});
    }
    return result;
}

bool TrackListModelWrap::resetTrackEq(int trackId)
{
    return applyEqPreset(trackId, 0);
}

bool TrackListModelWrap::setTrackInputPort(int id, const QString& port)
{
    const auto change = m_state.setTrackInputPort(id, port.toStdString());
    notifyTrackChanged(id, InputPortRole, change);
    if (change.changed && cleanMonitorArmed()) emit cleanMonitorInputChanged();
    return change.accepted;
}

bool TrackListModelWrap::setVolume(int id, double value)
{
    const auto change = m_state.setVolume(id, value);
    notifyTrackChanged(id, VolumeRole, change);
    if (change.changed && cleanMonitorArmed()) emit cleanMonitorGainChanged(cleanMonitorGain());
    return change.accepted;
}

bool TrackListModelWrap::setPan(int id, double value)
{
    return notifyTrackChanged(id, PanRole, m_state.setPan(id, value));
}

bool TrackListModelWrap::setStripWidth(int id, double value)
{
    return notifyTrackChanged(id, StripWidthRole, m_state.setStripWidth(id, value));
}

bool TrackListModelWrap::setTrackHeight(int id, double value)
{
    return notifyTrackChanged(id, TrackHeightRole, m_state.setRowHeight(id, value));
}

bool TrackListModelWrap::setTrackEnvelopeHeight(int id, double value, const QString& parameter)
{
    const auto change = m_state.setEnvelopeHeight(id, value, parameterId(parameter));
    if (change.changed) notifyEnvelope(id, {EnvelopeHeightRole, ParameterEnvelopesRole});
    return change.accepted;
}

bool TrackListModelWrap::setMasterVolume(double value)
{
    const auto change = m_state.setMasterVolume(value);
    if (change.changed) {
        emit masterVolumeChanged();
        emit projectChanged();
    }
    return change.accepted;
}

void TrackListModelWrap::resetMasterVolume()
{
    setMasterVolume(1.0);
}

bool TrackListModelWrap::setMasterMuted(bool value)
{
    const auto change = m_state.setMasterMuted(value);
    if (change.changed) {
        emit masterMutedChanged();
        emit projectChanged();
    }
    return change.accepted;
}

int TrackListModelWrap::addAudioClip(int id, const QString& pool, qint64 start, qint64 length, qint64 offset, bool printed)
{
    const int clip = m_state.addAudioClip(id, pool.toStdString(), start, length, offset, printed);
    if (clip >= 0) notifyClipEdit(id);
    return clip;
}

int TrackListModelWrap::addPatternClipAtBeat(int id, double start, double length, std::vector<MidiNote> notes)
{
    const int clip = m_state.addPatternClipAtBeat(id, start, length, std::move(notes));
    if (clip >= 0) notifyClipEdit(id);
    return clip;
}

int TrackListModelWrap::addClipAtBeat(int id, double start, double length)
{
    const int clip = m_state.addClipAtBeat(id, start, length);
    if (clip >= 0) notifyClipEdit(id);
    return clip;
}

bool TrackListModelWrap::trimClipStartAtBeat(int id, int clip, double start)
{
    if (!m_state.trimClipStartAtBeat(id, clip, start)) return false;
    notifyClipEdit(id); return true;
}
int TrackListModelWrap::duplicateLinked(int trackId, int clipId)
{
    const int result = m_state.duplicateLinked(trackId, clipId);
    if (result >= 0) notifyClipEdit(trackId);
    return result;
}

bool TrackListModelWrap::unlinkClip(int trackId, int clipId)
{
    const auto change = m_state.unlinkClip(trackId, clipId);
    if (change.changed) notifyClipEdit(trackId);
    return change.accepted;
}

int TrackListModelWrap::splitClipAtBeat(int id, int clip, double beat)
{
    const int result = m_state.splitClipAtBeat(id, clip, beat);
    if (result >= 0) notifyClipEdit(id);
    return result;
}

bool TrackListModelWrap::editClips(const QVariantList& values, const QString& operation, double delta, int lanes)
{
    const auto ids = clipIds(values);
    if (!ids) return false;
    const auto change = m_state.editClips(*ids, operation.toStdString(), delta, lanes);
    if (change.changed) notifyClipEdit(-1);
    return change.accepted;
}

namespace {
std::optional<TrackList::ClipTool> clipTool(const QString& name) { return TrackList::clipToolNamed(name.toStdString()); }
}

int TrackListModelWrap::clipEffectsId(int clipId) const { return Project::clipEffectsId(clipId); }

bool TrackListModelWrap::canHaveClipEffects(int clipId) const { return m_state.canHaveClipEffects(clipId); }

QVariantMap TrackListModelWrap::clipEffectsInfo(int clipId) const
{
    int trackId = -1;
    const auto* clip = m_project.clipOfEffects(Project::clipEffectsId(clipId), &trackId);
    if (!clip || !m_state.canHaveClipEffects(clipId)) return {};
    QVariantList bands;
    for (float gain : clip->fx.eqGainDb) bands.push_back(gain);
    return {{QStringLiteral("effectsId"), Project::clipEffectsId(clipId)}, {QStringLiteral("trackId"), trackId},
            {QStringLiteral("name"), QString::fromStdString(TrackList::clipEffectsName(*clip))},
            {QStringLiteral("effects"), effectList(clip->fx)}, {QStringLiteral("eqBands"), bands}};
}

std::vector<int> TrackListModelWrap::importAudio(const std::vector<std::shared_ptr<const AudioData>>& files, double startBeat, int targetTrackId)
{
    if (targetTrackId >= 0) {
        const auto clips = m_state.importAudio(files, startBeat, targetTrackId);
        if (!clips.empty()) notifyClipEdit(targetTrackId);
        return clips;
    }
    // Several new rows at once: views reload the list.
    beginResetModel();
    const auto clips = m_state.importAudio(files, startBeat, -1);
    endResetModel();
    notifyTrackCountChanged();
    notifyClipEdit(-1);
    return clips;
}

int TrackListModelWrap::splitForRangeEffects(int trackId, double startBeat, double endBeat)
{
    const int clip = m_state.splitForRangeEffects(trackId, startBeat, endBeat);
    if (clip >= 0) notifyClipEdit(trackId);
    return clip;
}

bool TrackListModelWrap::canApplyClipEffects(const QVariantList& values) const
{
    const auto ids = clipIds(values);
    return ids && m_state.canApplyClipEffects(*ids);
}

QString TrackListModelWrap::finishClipEffects(const clipeffectsrender::Result& result)
{
    const auto change = m_state.finishClipEffects(result);
    if (change.changed) notifyClipEdit(-1);
    return QString::fromStdString(clipeffectsrender::finished(result, change.changed));
}

bool TrackListModelWrap::canApplyClipTool(const QVariantList& values) const
{
    const auto ids = clipIds(values);
    return ids && m_state.canApplyClipTool(*ids);
}

bool TrackListModelWrap::takeAction(const QVariantList& values, const QString& action, int index)
{
    const auto ids = clipIds(values);
    if (!ids) return false;
    const auto change = m_state.takeAction(*ids, action.toStdString(), index);
    if (change.changed) notifyClipEdit(-1);
    return change.changed;
}

bool TrackListModelWrap::applyClipTool(const QVariantList& values, const QString& tool)
{
    const auto ids = clipIds(values);
    const auto which = clipTool(tool);
    if (!ids || !which) return false;
    const auto change = m_state.applyClipTool(*ids, *which);
    if (change.changed) notifyClipEdit(-1);
    return change.accepted;
}

bool TrackListModelWrap::canMergeClips(int id, int first, int second) const { return m_state.canMergeClips(id, first, second); }

bool TrackListModelWrap::canMergeSelectedClips(const QVariantList& values) const
{
    const auto ids = clipIds(values);
    return ids && m_state.canMergeSelectedClips(*ids);
}

bool TrackListModelWrap::mergeSelectedClips(const QVariantList& values)
{
    const auto ids = clipIds(values);
    if (!ids || !m_state.mergeSelectedClips(*ids)) return false;
    notifyClipEdit(-1); return true;
}

bool TrackListModelWrap::mergeClips(int id, int first, int second)
{
    if (!m_state.mergeClips(id, first, second)) return false;
    notifyClipEdit(id); return true;
}

bool TrackListModelWrap::moveClipAtBeat(int id, int clip, double start)
{
    if (!m_state.moveClipAtBeat(id, clip, start)) return false;
    notifyClipEdit(id); return true;
}

std::optional<std::int64_t> TrackListModelWrap::alignClipToBars(int id, int clip, std::int64_t barLine)
{
    const auto moved = m_state.alignClipToBars(id, clip, barLine);
    if (moved && *moved != 0) notifyClipEdit(id);
    return moved;
}

bool TrackListModelWrap::resizeClipAtBeat(int id, int clip, double length)
{
    if (!m_state.resizeClipAtBeat(id, clip, length)) return false;
    notifyClipEdit(id); return true;
}

bool TrackListModelWrap::removeAudioClip(int id, int clip)
{
    if (!m_state.removeAudioClip(id, clip)) return false;
    notifyClipEdit(id); return true;
}

bool TrackListModelWrap::copyClips(const QVariantList& ids)
{
    TrackList::Selection selection;
    for (const auto& id : ids) selection.clipIds.push_back(id.toInt());
    return applyEdit(m_state.copySelection(selection)).accepted;
}

QVariantList TrackListModelWrap::cutClips(const QVariantList& ids, bool ripple)
{
    TrackList::Selection selection;
    for (const auto& id : ids) selection.clipIds.push_back(id.toInt());
    selection.ripple = ripple;
    QVariantList result;
    for (int id : applyEdit(m_state.cutSelection(selection)).clipIds) result.append(id);
    return result;
}

QVariantList TrackListModelWrap::pasteClips(int targetTrackId, double targetBeat, bool ripple)
{
    QVariantList result;
    for (int id : applyEdit(m_state.pasteAt(targetTrackId, targetBeat, ripple)).clipIds) result.append(id);
    return result;
}

QVariantList TrackListModelWrap::duplicateClips(const QVariantList& ids, double beatOffset, bool ripple)
{
    std::vector<int> intIds;
    for (const auto& id : ids) intIds.push_back(id.toInt());
    QVariantList result;
    for (int id : applyEdit(m_state.duplicateSelection(intIds, beatOffset, ripple)).clipIds) result.append(id);
    return result;
}

bool TrackListModelWrap::deleteClips(const QVariantList& values, bool ripple)
{
    const auto ids = clipIds(values);
    if (!ids) return false;
    return applyEdit(m_state.deleteSelection({false, 0.0, 0.0, *ids, ripple})).accepted;
}
bool TrackListModelWrap::copyRange(double startBeat, double endBeat)
{
    return applyEdit(m_state.copySelection({true, startBeat, endBeat, {}, false})).accepted;
}
bool TrackListModelWrap::cutRange(double startBeat, double endBeat, bool ripple)
{
    return applyEdit(m_state.cutSelection({true, startBeat, endBeat, {}, ripple})).accepted;
}
bool TrackListModelWrap::deleteRange(double startBeat, double endBeat, bool ripple)
{
    return applyEdit(m_state.deleteSelection({true, startBeat, endBeat, {}, ripple})).accepted;
}
TrackList::Edit TrackListModelWrap::applyEdit(const TrackList::Edit& edit)
{
    if (edit.clipboard) emit clipboardChanged();
    switch (edit.reach) {
    case TrackList::Reach::Content: notifyContentEdit(); break;
    case TrackList::Reach::Clips: notifyClipEdit(edit.trackId); break;
    case TrackList::Reach::None: break;
    }
    return edit;
}

void TrackListModelWrap::notifyContentEdit() {
    notifyClipEdit(-1);
    if (count() > 0) emit dataChanged(index(0), index(count() - 1), {ParameterEnvelopesRole, EnvelopePointsRole});
}
void TrackListModelWrap::notifyClipEdit(int trackId) {
    const int row = rowForTrackId(trackId);
    if (count()>0) emit dataChanged(index(row<0 ? 0 : row), index(row<0 ? count()-1 : row), {ClipsRole});
    emit contentEndBeatsChanged();
    emit clipsChanged();
}
void TrackListModelWrap::notifyClipGainEdit(int trackId) {
    const int row = rowForTrackId(trackId);
    // dataChanged is forwarded to projectChanged (engine refresh, dirty flag) in the constructor.
    if (row >= 0) emit dataChanged(index(row), index(row), {ClipsRole});
    emit historyChanged();
}
QStringList TrackListModelWrap::undoHistory() const
{
    QStringList labels;
    for (const auto& label : m_project.historyLabels()) labels.append(QString::fromStdString(label));
    return labels;
}

bool TrackListModelWrap::jumpToHistory(int position)
{
    if (position < 0 || position > static_cast<int>(m_project.historySize())) return false;
    while (undoPosition() > position) if (!undo()) return false;
    while (undoPosition() < position) if (!redo()) return false;
    return true;
}

void TrackListModelWrap::syncUndoHistory()
{
    const auto steps = m_project.stepCount();
    const auto size = m_project.historySize();
    const auto mark = m_project.historyMark();
    if (steps == m_notifiedSteps && size == m_notifiedHistorySize && mark == m_notifiedHistoryMark) return;
    m_notifiedSteps = steps; m_notifiedHistorySize = size; m_notifiedHistoryMark = mark;
    emit undoHistoryChanged();
}

bool TrackListModelWrap::undo()
{
    // Undoing an import takes several rows away at once: views reload the list.
    if (m_project.undoChangesTracks()) {
        beginResetModel(); const bool ok = m_state.undo(); endResetModel();
        notifyTrackCountChanged(); notifyClipEdit(-1);
        return ok;
    }
    // Undoing a track removal puts a row back: announce it so views add just that row.
    if (const auto restore = m_state.undoRestoresTrack()) {
        const int row = static_cast<int>(restore->index);
        beginInsertRows({}, row, row);
        const bool ok = m_state.undo();
        endInsertRows();
        notifyTrackCountChanged();
        notifyNesting();
        return ok;
    }
    if (const auto instrument = m_project.undoChangesInstrument()) {
        const bool ok = m_state.undo();
        notifyInstrumentChanged(*instrument);
        return ok;
    }
    if (const auto track = m_project.undoChangesEffects()) {
        const bool ok = m_state.undo();
        notifyEffectsRestored(*track);
        return ok;
    }
    if (!m_state.undo()) return false;
    notifyClipEdit(-1);
    if (count() > 0) emit dataChanged(index(0), index(count() - 1), {ParameterEnvelopesRole, EnvelopePointsRole, EnvelopeBypassedRole});
    return true;
}
bool TrackListModelWrap::redo()
{
    if (m_project.redoChangesTracks()) {
        beginResetModel(); const bool ok = m_state.redo(); endResetModel();
        notifyTrackCountChanged(); notifyClipEdit(-1);
        return ok;
    }
    if (const auto removal = m_state.redoRemovesTrack()) {
        const int row = static_cast<int>(removal->index);
        beginRemoveRows({}, row, row);
        const bool ok = m_state.redo();
        endRemoveRows();
        notifyTrackCountChanged();
        notifyNesting();
        return ok;
    }
    if (const auto instrument = m_project.redoChangesInstrument()) {
        const bool ok = m_state.redo();
        notifyInstrumentChanged(*instrument);
        return ok;
    }
    if (const auto track = m_project.redoChangesEffects()) {
        const bool ok = m_state.redo();
        notifyEffectsRestored(*track);
        return ok;
    }
    if (!m_state.redo()) return false;
    notifyClipEdit(-1);
    if (count() > 0) emit dataChanged(index(0), index(count() - 1), {ParameterEnvelopesRole, EnvelopePointsRole, EnvelopeBypassedRole});
    return true;
}

void TrackListModelWrap::setTempo(double bpm, int numerator, int denominator)
{
    if (m_state.setTempo(bpm, numerator, denominator)) {
        emit contentEndBeatsChanged(); emit clipsChanged();
        // Envelope points stay in samples, so their beats follow the tempo (restMap G6).
        if (count() > 0) emit dataChanged(index(0), index(count() - 1), {ParameterEnvelopesRole, EnvelopePointsRole});
    }
}

QVariantList TrackListModelWrap::tempoChanges() const
{
    QVariantList list;
    const auto& tempo = m_state.project().tempo();
    for (const auto& c : tempo.changes())
        list.push_back(QVariantMap{{"bar", c.bar + 1}, {"beat", tempo.beatAtBar(c.bar)}, {"bpm", c.bpm},
                                   {"numerator", c.numerator}, {"denominator", c.denominator}});
    return list;
}

int TrackListModelWrap::tempoChangeBarAt(double beat) const
{
    return m_state.project().tempo().changeBarAt(beat) + 1;
}

QVariantMap TrackListModelWrap::tempoChangeOn(int bar) const
{
    const auto& tempo = m_state.project().tempo();
    const auto c = tempo.changeOn(bar - 1);
    return {{"bar", bar}, {"bpm", c.bpm}, {"numerator", c.numerator}, {"denominator", c.denominator},
            {"exists", tempo.hasChangeOn(bar - 1)}};
}

QString TrackListModelWrap::saveTempoChange(int fromBar, int bar, double bpm, int numerator, int denominator)
{
    const auto problem = m_state.saveTempoChange(fromBar > 0 ? fromBar - 1 : -1, {bar - 1, bpm, numerator, denominator});
    if (problem.empty()) tempoEdited();
    return QString::fromStdString(problem);
}

QVariantMap TrackListModelWrap::tempoChangeLimits() const
{
    return {{"firstBar", TempoMap::FirstChangeBar + 1}, {"minBpm", TempoMap::MinBpm}, {"maxBpm", TempoMap::MaxBpm},
            {"maxNumerator", TempoMap::MaxNumerator}, {"maxDenominator", TempoMap::MaxDenominator}};
}

bool TrackListModelWrap::setTempoChange(int bar, double bpm, int numerator, int denominator)
{
    if (!m_state.setTempoChange(bar - 1, bpm, numerator, denominator)) return false;
    tempoEdited();
    return true;
}

bool TrackListModelWrap::removeTempoChange(int bar)
{
    if (!m_state.removeTempoChange(bar - 1)) return false;
    tempoEdited();
    return true;
}

QVariantList TrackListModelWrap::markers() const
{
    QVariantList out;
    for (const auto& m : m_project.markers().markers)
        out.append(QVariantMap{{"id", m.id}, {"beat", m.beat}, {"name", QString::fromStdString(m.name)}});
    return out;
}

QVariantList TrackListModelWrap::regions() const
{
    QVariantList out;
    for (const auto& r : m_project.markers().regions)
        out.append(QVariantMap{{"id", r.id}, {"startBeat", r.startBeat}, {"endBeat", r.endBeat}, {"name", QString::fromStdString(r.name)}});
    return out;
}

int TrackListModelWrap::addMarker(double beat)
{
    const auto id = m_state.addMarker(beat);
    if (id) { emit historyChanged(); emit projectChanged(); }
    return id.value_or(-1);
}

int TrackListModelWrap::addRegion(double startBeat, double endBeat)
{
    const auto id = m_state.addRegion(startBeat, endBeat);
    if (id) { emit historyChanged(); emit projectChanged(); }
    return id.value_or(-1);
}

bool TrackListModelWrap::moveMark(int id, double beat)
{
    const bool ok = m_state.moveMark(id, beat);
    if (ok) { emit historyChanged(); emit projectChanged(); }
    return ok;
}

bool TrackListModelWrap::renameMark(int id, const QString& name)
{
    const bool ok = m_state.renameMark(id, name.toStdString());
    if (ok) { emit historyChanged(); emit projectChanged(); }
    return ok;
}

bool TrackListModelWrap::removeMark(int id)
{
    const bool ok = m_state.removeMark(id);
    if (ok) { emit historyChanged(); emit projectChanged(); }
    return ok;
}

// Clips stay in time, so their beats move; pattern notes follow the beats.
void TrackListModelWrap::tempoEdited()
{
    emit tempoChangesChanged();
    emit contentEndBeatsChanged(); emit clipsChanged();
    if (count() > 0) emit dataChanged(index(0), index(count() - 1), {ParameterEnvelopesRole, EnvelopePointsRole});
    emit projectChanged();
}

void TrackListModelWrap::setEqPresetError(const QString& error) {
    m_eqPresetError = error; emit eqPresetErrorChanged();
}
QStringList TrackListModelWrap::eqPresetNames() const {
    QStringList names;
    for (const auto& name : EqPresetStore::factoryPresetNames()) names.push_back(QString::fromStdString(name));
    return names;
}
bool TrackListModelWrap::applyEqBands(int trackId, const std::array<float,10>& bands) {
    if (const auto error = m_state.applyEqBands(trackId, bands); !error.empty()) {
        setEqPresetError(QString::fromStdString(error)); return false;
    }
    if (trackId == Project::MasterTrackId) { emit masterChanged(); emit projectChanged(); setEqPresetError({}); return true; }
    if (Project::isClipEffectsId(trackId)) { notifyClipEdit(-1); setEqPresetError({}); return true; }
    auto* track = m_project.findTrack(trackId);
    const auto changed = index(rowForTrackId(trackId));
    emit dataChanged(changed,changed,{EqBandsRole});
    if (track->hasLiveInput() && track->monitorEnabled) emit cleanMonitorEqChanged();
    setEqPresetError({}); return true;
}
bool TrackListModelWrap::applyEqPreset(int trackId, int preset) {
    auto gains = EqPresetStore::factoryPresetGains(preset);
    if (!gains) return false;
    return applyEqBands(trackId, *gains);
}
bool TrackListModelWrap::saveEqPreset(int trackId, const QUrl& url) {
    const auto* track = m_project.effects(trackId);   // a track, the master or a clip
    if (!track || !url.isLocalFile()) { setEqPresetError(QString::fromUtf8(EqPresetStore::NotLocalSave.data(), qsizetype(EqPresetStore::NotLocalSave.size()))); return false; }
    std::string error;
    if (!EqPresetStore::saveToFile(url.toLocalFile().toStdString(), track->eqGainDb, &error)) {
        setEqPresetError(QString::fromStdString(error)); return false;
    }
    setEqPresetError({}); return true;
}
bool TrackListModelWrap::loadEqPreset(int trackId, const QUrl& url) {
    if (!url.isLocalFile()) { setEqPresetError(QString::fromUtf8(EqPresetStore::NotLocalLoad.data(), qsizetype(EqPresetStore::NotLocalLoad.size()))); return false; }
    std::array<float,10> candidate;
    std::string error;
    if (!EqPresetStore::loadFromFile(url.toLocalFile().toStdString(), candidate, &error)) {
        setEqPresetError(QString::fromStdString(error)); return false;
    }
    return applyEqBands(trackId,candidate);
}

void TrackListModelWrap::setSampleRate(double rate) { m_state.setSampleRate(rate); }

int TrackListModelWrap::recordingTrackId() const { return m_state.recordingTrackId(); }

bool TrackListModelWrap::attachTake(int id, std::int64_t start, std::shared_ptr<const AudioData> audio, bool printed,
                                  const TrackList::TakeShape& shape)
{
    if (!m_state.attachTake(id, start, std::move(audio), printed, shape)) return false;
    notifyClipEdit(id); return true;
}

bool TrackListModelWrap::attachMidiTake(int id, std::int64_t start, std::int64_t length, std::vector<MidiNote> notes,
                                      const TrackList::TakeShape& shape)
{
    if (!m_state.attachMidiTake(id, start, length, std::move(notes), shape)) return false;
    notifyClipEdit(id); return true;
}

std::unique_ptr<EngineSnapshot> TrackListModelWrap::playbackSnapshot() const
{
    return SnapshotBuilder::buildPlaybackSnapshot(
        m_project,
        [this](const std::string& poolId) { return m_state.audioFor(poolId); },
        /*effectResolver=*/nullptr,
        /*multiMonitor=*/false);
}

QJsonObject TrackListModelWrap::sessionState() const
{
    return QJsonDocument::fromJson(QByteArray::fromStdString(persistence::sessionState(m_project, m_mediaPaths))).object();
}

bool TrackListModelWrap::restoreSessionState(const QJsonObject& state, QString& error)
{
    auto restored = persistence::restoreSessionState(QJsonDocument(state).toJson(QJsonDocument::Compact).toStdString(),
                                                     m_project.tempo().sampleRate());
    if (!restored.ok) { error = QString::fromStdString(restored.error); return false; }
    replaceDocument(std::move(restored.project), std::move(restored.audio), std::move(restored.mediaPaths));
    error = QString::fromStdString(restored.missing);
    return true;
}

void TrackListModelWrap::replaceDocument(Project project, TrackList::AudioMap audio, TrackList::MediaPaths paths)
{
    beginResetModel();
    m_state.replaceDocument(std::move(project), std::move(audio), std::move(paths));
    endResetModel();
    syncSelectionState();
    emit countChanged(); emit clipsChanged(); emit contentEndBeatsChanged();
    emit cleanMonitorChanged(cleanMonitorArmed()); emit cleanMonitorInputChanged();
    emit cleanMonitorGainChanged(cleanMonitorGain()); emit cleanMonitorEqChanged();
    emit masterVolumeChanged(); emit masterMutedChanged();
}

void TrackListModelWrap::adoptDocument(TrackListModelWrap& candidate) {
    beginResetModel();
    m_state.adoptDocument(std::move(candidate.m_state));
    endResetModel();
    syncSelectionState();
    emit countChanged(); emit clipsChanged(); emit contentEndBeatsChanged();
    emit cleanMonitorChanged(cleanMonitorArmed()); emit cleanMonitorInputChanged(); emit cleanMonitorGainChanged(cleanMonitorGain()); emit cleanMonitorEqChanged();
    emit masterVolumeChanged(); emit masterMutedChanged();
}

QVariantList TrackListModelWrap::trackChoices() const { return choices(TrackList::trackChoices()); }
QVariantList TrackListModelWrap::instrumentChoices() const { return choices(TrackList::instrumentChoices()); }
QVariantList TrackListModelWrap::variantChoices(const QString& group) const { return choices(TrackList::variantChoices(group.toStdString())); }
int TrackListModelWrap::addTrackChoice(const QString& choice)
{
    const auto id = choice.toStdString();
    if (!m_state.canAddChoice(id)) return -1;
    return appendTrack([this, &id] { return m_state.addTrackChoice(id); });
}
void TrackListModelWrap::lockRecordingTracks(const QSet<int>& ids)
{
    m_state.lockRecordingTracks(std::unordered_set<int>(ids.begin(), ids.end()));
    emit historyChanged();
}
