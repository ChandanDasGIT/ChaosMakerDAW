#include "project.h"
#include <utility>
#include "common/dsp/panlaw.h"
#include "common/mixerpanel.h"
#include "trackList/tracklayout.h"
#include "instruments/common/instrumentcatalog.h"

#include <algorithm>
#include <cmath>
#include <limits>

const automation::VolumeEnvelope* Track::envelopeLine(const automation::ParameterId& id) const
{
    if (id.isVolume()) return &volumeEnvelope;
    for (const auto& envelope : parameterEnvelopes) if (envelope.id == id) return &envelope.line;
    return nullptr;
}

bool Track::hasParameter(const automation::ParameterId& id) const
{
    if (!automation::findParameter(id)) return false;
    return id.effect.empty() || std::any_of(effects.begin(), effects.end(), [&](const auto& slot) { return slot.type == id.effect; });
}

double Track::controlLevel(const automation::ParameterId& id) const
{
    const auto parameter = automation::findParameter(id);
    if (!parameter) return automation::envelopescale::unityLevel();
    if (id.effect.empty()) return automation::levelForValue(*parameter, pan);
    const auto stored = std::find_if(mixEffects.begin(), mixEffects.end(), [&](const auto& entry) { return entry.first == id.effect; });
    const auto settings = stored != mixEffects.end() ? stored->second : mixfx::defaults(id.effect);
    return automation::levelForValue(*parameter, mixfx::value(*mixfx::find(id.effect), settings, id.control));
}

const acousticguitar::Settings* Track::playedGuitar() const
{
    if (type == "Acoustic Guitar" || type == "Nylon Guitar") return &acousticGuitar;
    if (type != "Chords") return nullptr;
    if (chords.instrument == chords::InstrumentSteel) return &chordsGuitars[0];
    if (chords.instrument == chords::InstrumentNylon) return &chordsGuitars[1];
    return nullptr;
}

std::string Track::guitarPageType() const
{
    if (!playedGuitar()) return {};
    if (type != "Chords") return type;
    return chords.instrument == chords::InstrumentNylon ? "Nylon Guitar" : "Acoustic Guitar";
}

std::string Track::chordsPage(int instrument)
{
    return std::string(instrument == chords::InstrumentSteel ? effectchain::SteelGuitar
         : instrument == chords::InstrumentNylon ? effectchain::NylonGuitar
         : effectchain::Piano);
}

std::vector<std::string> Track::fixedPages() const
{
    auto pages = effectchain::initialEffects(type);
    if (type == "Chords")
        for (auto& page : pages)
            if (page == effectchain::Piano) page = chordsPage(chords.instrument);
    return pages;
}

bool Track::hasLiveInput() const
{
    if (kind == TrackKind::Audio) return true;
    const auto* definition = instrumentcatalog::find(type);
    return definition && definition->hasLiveInput;
}

int Track::keyShift() const
{
    if (kind == TrackKind::Instrument && type == "Harmonium") return harmonium.transpose;
    if (kind == TrackKind::Instrument && type == "Piano") return piano.transpose;
    return 0;
}

Project::Project()
{
    m_master.id = MasterTrackId;
    m_master.kind = TrackKind::Audio;
    m_master.name = "Master";
    m_master.type = "Master";
    m_master.colour = "#58b7b1";
}

Track& Project::addTrack(TrackKind kind, const std::string& name, const std::string& type)
{
    auto track = std::make_unique<Track>();
    track->id = m_nextId++;
    track->kind = kind;
    track->name = name;
    track->type = type.empty() ? (kind == TrackKind::Instrument ? "Instrument" : "Audio") : type;
    track->recordDry = track->type == "Audio";
    for (auto& type : effectchain::initialEffects(track->type))
        track->effects.push_back({m_nextEffectId++, std::move(type)});
    m_tracks.push_back(std::move(track));
    return *m_tracks.back();
}

void Project::removeTrack(int id)
{
    const auto it = std::find_if(m_tracks.begin(), m_tracks.end(), [id](const auto& track) {
        return track->id == id;
    });
    if (it == m_tracks.end()) return;
    ClipEdit edit;
    edit.removedTrack = **it;                                    // full copy: clips, name, EQ...
    edit.removedIndex = static_cast<std::size_t>(it - m_tracks.begin());
    edit.label = "Delete track";
    if ((*it)->isFolder()) {                                     // its tracks stay, one level up
        const auto nest = nesting();
        const int up = nest[edit.removedIndex].parentId;
        for (std::size_t i = edit.removedIndex + 1; i < nest[edit.removedIndex].blockEnd; ++i)
            if (nest[i].parentId == id) {
                edit.refolded.push_back({m_tracks[i]->id, id, up});
                m_tracks[i]->folderId = up;
            }
    }
    m_tracks.erase(m_tracks.begin() + static_cast<std::ptrdiff_t>(edit.removedIndex));
    pushHistory(std::move(edit));
}

std::vector<Project::Nest> Project::nesting() const
{
    std::vector<Nest> out(m_tracks.size());
    struct Open { int id; std::size_t index; bool hidden; };
    std::vector<Open> open;                                    // the folders open at this row
    for (std::size_t i = 0; i < m_tracks.size(); ++i) {
        const auto& track = *m_tracks[i];
        const auto named = std::find_if(open.begin(), open.end(), [&](const Open& f) { return f.id == track.folderId; });
        open.erase(named == open.end() ? open.begin() : named + 1, open.end());
        auto& nest = out[i];
        nest.depth = int(open.size());
        nest.blockEnd = i + 1;
        if (!open.empty()) {
            nest.parentId = open.back().id;
            nest.hidden = open.back().hidden;
            out[open.back().index].hasChildren = true;
        }
        for (const auto& f : open) out[f.index].blockEnd = i + 1;
        if (track.isFolder()) open.push_back({track.id, i, nest.hidden || track.collapsed});
    }
    return out;
}

bool Project::moveTracks(std::size_t from, std::size_t count, std::size_t to, int folderId)
{
    if (count == 0 || from + count > m_tracks.size() || to > m_tracks.size() - count) return false;
    if (folderId != 0) {
        const auto* folder = findTrack(folderId);
        if (!folder || !folder->isFolder()) return false;
    }
    std::vector<std::unique_ptr<Track>> block;
    for (std::size_t i = 0; i < count; ++i) block.push_back(std::move(m_tracks[from + i]));
    m_tracks.erase(m_tracks.begin() + static_cast<std::ptrdiff_t>(from), m_tracks.begin() + static_cast<std::ptrdiff_t>(from + count));
    block.front()->folderId = folderId;
    m_tracks.insert(m_tracks.begin() + static_cast<std::ptrdiff_t>(to), std::make_move_iterator(block.begin()),
                    std::make_move_iterator(block.end()));
    return true;
}

bool Project::setFolderCollapsed(int id, bool collapsed)
{
    auto* track = findTrack(id);
    if (!track || !track->isFolder()) return false;
    track->collapsed = collapsed;
    return true;
}

std::size_t Project::indexOfTrack(int id) const
{
    for (std::size_t i = 0; i < m_tracks.size(); ++i) if (m_tracks[i]->id == id) return i;
    return m_tracks.size();
}

void Project::pushHistory(ClipEdit edit)
{
    m_history.erase(m_history.begin() + m_historyPosition, m_history.end());
    m_history.push_back(std::move(edit));
    if (m_history.size() > 100) m_history.erase(m_history.begin());
    m_historyPosition = m_history.size();
    ++m_stepCount;
}

std::vector<std::string> Project::historyLabels() const
{
    std::vector<std::string> labels;
    labels.reserve(m_history.size());
    for (const auto& edit : m_history) labels.emplace_back(edit.label);
    return labels;
}

bool Project::setLastStepLabel(const char* label) noexcept
{
    if (!label || m_history.empty() || m_historyPosition != m_history.size()) return false;
    m_history.back().label = label;
    return true;
}

std::optional<Project::TrackChange> Project::undoRestoresTrack() const
{
    if (!canUndo()) return std::nullopt;
    const auto& edit = m_history[m_historyPosition - 1];
    if (!edit.removedTrack) return std::nullopt;
    return TrackChange{edit.removedTrack->id, std::min(edit.removedIndex, m_tracks.size())};
}

std::optional<Project::TrackChange> Project::redoRemovesTrack() const
{
    if (!canRedo()) return std::nullopt;
    const auto& edit = m_history[m_historyPosition];
    if (!edit.removedTrack) return std::nullopt;
    const std::size_t index = indexOfTrack(edit.removedTrack->id);
    if (index >= m_tracks.size()) return std::nullopt;
    return TrackChange{edit.removedTrack->id, index};
}

void Project::moveTrack(int from, int to)
{
    if (from < 0 || to < 0 || from >= static_cast<int>(m_tracks.size())
        || to >= static_cast<int>(m_tracks.size()) || from == to)
        return;

    auto track = std::move(m_tracks[static_cast<std::size_t>(from)]);
    m_tracks.erase(m_tracks.begin() + from);
    m_tracks.insert(m_tracks.begin() + to, std::move(track));
}

EffectState* Project::effects(int id)
{
    return const_cast<EffectState*>(std::as_const(*this).effects(id));
}

const EffectState* Project::effects(int id) const
{
    if (isClipEffectsId(id)) {
        const auto* clip = clipOfEffects(id);
        return clip ? &clip->fx : nullptr;
    }
    return findTrack(id);
}

std::string Project::effectOwnerType(int id) const
{
    if (isClipEffectsId(id)) return "Clip";
    const auto* track = findTrack(id);
    return track ? track->type : std::string();
}

const AudioClip* Project::clipOfEffects(int id, int* trackId) const
{
    if (!isClipEffectsId(id)) return nullptr;
    const int clipId = id - ClipEffectsBase;
    for (const auto& track : m_tracks)
        for (const auto& clip : track->audioClips)
            if (clip.id == clipId) {
                if (trackId) *trackId = track->id;
                return &clip;
            }
    return nullptr;
}

Track* Project::findTrack(int id)
{
    if (id == MasterTrackId) return &m_master;
    const auto it = std::find_if(m_tracks.begin(), m_tracks.end(), [id](const auto& track) {
        return track->id == id;
    });
    return it == m_tracks.end() ? nullptr : it->get();
}

const Track* Project::findTrack(int id) const
{
    if (id == MasterTrackId) return &m_master;
    const auto it = std::find_if(m_tracks.begin(), m_tracks.end(), [id](const auto& track) {
        return track->id == id;
    });
    return it == m_tracks.end() ? nullptr : it->get();
}

bool Project::setTrackName(int id, const std::string& name)
{
    auto* track = findTrack(id);
    if (!track || name.empty() || track->name == name) return false;
    track->name = name;
    return true;
}

bool Project::clearTrackColour(int id)
{
    auto* track = findTrack(id);
    if (!track) return false;
    track->colour.clear();
    return true;
}

bool Project::setTrackColour(int id, const std::string& colour)
{
    auto* track = findTrack(id);
    if (!track || colour.size() != 7 || colour.front() != '#'
        || !std::all_of(colour.begin() + 1, colour.end(), [](char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        })) return false;
    track->colour = colour;
    for (char& c : track->colour) if (c >= 'A' && c <= 'F') c += 'a' - 'A';
    return true;
}

bool Project::setTrackSolo(int id, bool enabled)
{
    auto* track = findTrack(id);
    if (!track)
        return false;
    track->solo = enabled;
    return true;
}

bool Project::setTrackMuted(int id, bool enabled)
{
    auto* track = findTrack(id);
    if (!track)
        return false;
    track->muted = enabled;
    return true;
}

bool Project::setMasterVolume(float volume) noexcept
{
    if (!std::isfinite(volume)) return false;
    const float clamped = std::clamp(volume, 0.0f, 2.0f);
    if (m_masterVolume == clamped) return false;
    m_masterVolume = clamped;
    return true;
}

bool Project::setMasterMuted(bool muted) noexcept
{
    if (m_masterMuted == muted) return false;
    m_masterMuted = muted;
    return true;
}

bool Project::setTrackRecordArmed(int id, bool enabled)
{
    auto* track = findTrack(id);
    if (!track || (enabled && track->isFolder()))         // a folder has nothing to record
        return false;
    track->recordArmed = enabled;
    return true;
}

bool Project::setTrackInputPort(int id, const std::string& port)
{
    auto* track = findTrack(id);
    if (!track)
        return false;
    track->inputPort = port;
    return true;
}

bool Project::setTrackVolume(int id, float volume)
{
    auto* track = findTrack(id);
    if (!track || !std::isfinite(volume))
        return false;
    track->volume = std::clamp(volume, 0.0f, 2.0f);
    return true;
}

bool Project::setTrackPan(int id, float pan)
{
    auto* track = findTrack(id);
    if (!track || !std::isfinite(pan))
        return false;
    track->pan = static_cast<float>(panlaw::clampPan(pan));
    return true;
}

bool Project::setTrackStripWidth(int id, float width)
{
    auto* track = findTrack(id);
    if (!track || !std::isfinite(width))
        return false;
    track->stripWidth = static_cast<float>(mixer::clampStripWidth(width));
    return true;
}

bool Project::setTrackRowHeight(int id, float height)
{
    auto* track = findTrack(id);
    if (!track || !std::isfinite(height))
        return false;
    track->rowHeight = static_cast<float>(trackheight::clampTrack(height));
    return true;
}

bool Project::setTrackEnvelopeHeight(int id, float height, const automation::ParameterId& parameter)
{
    auto* track = findTrack(id);
    if (!track || !std::isfinite(height))
        return false;
    const auto clamped = static_cast<float>(trackheight::clampEnvelope(height));
    if (parameter.isVolume()) { track->envelopeHeight = clamped; return true; }
    for (auto& envelope : track->parameterEnvelopes)
        if (envelope.id == parameter) { envelope.height = clamped; return true; }
    return false;
}

bool Project::setTrackChaosEq(int id, const chaoseq::Settings& settings)
{
    auto* track = effects(id);   // a track, the master or a clip
    if (!track) return false;
    track->chaosEq = chaoseq::sanitize(settings, m_tempo.sampleRate());
    return true;
}

bool Project::setTrackMixEffect(int id, std::string_view type, const mixfx::Settings& settings)
{
    auto* track = effects(id);   // a track, the master or a clip
    if (!track || !mixfx::find(type)) return false;
    auto clean = mixfx::sanitize(type, settings);
    for (auto& [stored, current] : track->mixEffects)
        if (stored == type) { current = std::move(clean); return true; }
    track->mixEffects.emplace_back(std::string(type), std::move(clean));
    return true;
}

bool Project::setTrackHarmonium(int id, const harmonium::Settings& settings)
{
    auto* track = findTrack(id);
    if (!track) return false;
    track->harmonium = harmonium::sanitize(settings);
    return true;
}

bool Project::setTrackDrumKit(int id, const drumkit::Settings& settings)
{
    auto* track = findTrack(id);
    if (!track) return false;
    track->drumkit = drumkit::sanitize(settings);
    return true;
}

bool Project::setTrackElectroDrums(int id, const electrodrums::Settings& settings)
{
    auto* track = findTrack(id);
    if (!track) return false;
    track->electrodrums = electrodrums::sanitize(settings);
    return true;
}

bool Project::setTrackPiano(int id, const piano::Settings& settings)
{
    auto* track = findTrack(id);
    if (!track) return false;
    track->piano = piano::sanitize(settings);
    return true;
}

bool Project::setTrackSynth(int id, const synth::Settings& settings)
{
    auto* track = findTrack(id);
    if (!track) return false;
    track->synth = synth::sanitize(settings);
    return true;
}

bool Project::setTrackBass(int id, const bass::Settings& settings)
{
    auto* track = findTrack(id);
    if (!track) return false;
    track->bass = bass::sanitize(settings);
    return true;
}

bool Project::setTrackAcousticGuitar(int id, const acousticguitar::Settings& settings)
{
    auto* track = findTrack(id);
    if (!track) return false;
    if (track->type == "Chords") {
        auto* guitar = track->playedGuitar();
        if (!guitar) return false;
        *guitar = acousticguitar::sanitize(settings);
        return true;
    }
    track->acousticGuitar = acousticguitar::sanitize(settings);
    return true;
}

bool Project::setTrackChordsGuitar(int id, int instrument, const acousticguitar::Settings& settings)
{
    auto* track = findTrack(id);
    if (!track || track->kind != TrackKind::Instrument || (instrument != chords::InstrumentSteel && instrument != chords::InstrumentNylon))
        return false;
    track->chordsGuitars[instrument == chords::InstrumentNylon ? 1 : 0] = acousticguitar::sanitize(settings);
    return true;
}

bool Project::setTrackStrings(int id, const strings::Settings& settings)
{
    auto* track = findTrack(id);
    if (!track) return false;
    track->strings = strings::sanitize(settings);
    return true;
}

bool Project::setTrackInstrument(int id, const std::string& type, const std::string& name)
{
    auto* track = findTrack(id);
    if (!track || track->kind != TrackKind::Instrument || !instrumentcatalog::find(type)) return false;
    if (track->type == type) return true;
    ClipEdit edit;
    edit.label = "Change instrument";
    edit.instrumentEdit = ClipEdit::InstrumentEdit{id, {track->type, track->name, track->effects}, {}};
    const auto oldPages = track->fixedPages();
    track->type = type;
    const auto newPages = track->fixedPages();
    const auto oldEffects = track->effects;
    std::vector<TrackEffectSlot> chain;
    bool placed = false;
    const auto placeNew = [&] {   // a page both types have keeps its slot (a GuitarSuite's pedals)
        for (const auto& page : newPages) {
            const auto kept = std::find_if(oldEffects.begin(), oldEffects.end(), [&](const auto& slot) { return slot.type == page; });
            chain.push_back(kept != oldEffects.end() ? *kept : TrackEffectSlot{m_nextEffectId++, page});
        }
        placed = true;
    };
    for (auto& slot : track->effects) {
        if (std::find(oldPages.begin(), oldPages.end(), slot.type) != oldPages.end()) {
            if (!placed) placeNew();
            continue;
        }
        chain.push_back(std::move(slot));
    }
    if (!placed) {   // the old type had no pages on the chain: the new ones go first
        std::vector<TrackEffectSlot> added = std::move(chain);
        chain.clear();
        placeNew();
        for (auto& slot : added) chain.push_back(std::move(slot));
    }
    track->effects = std::move(chain);
    if (!name.empty()) track->name = name;
    edit.instrumentEdit->after = {track->type, track->name, track->effects};
    pushHistory(std::move(edit));
    return true;
}

std::optional<int> Project::undoChangesInstrument() const
{
    if (!canUndo() || !m_history[m_historyPosition - 1].instrumentEdit) return {};
    return m_history[m_historyPosition - 1].instrumentEdit->trackId;
}

std::optional<int> Project::redoChangesInstrument() const
{
    if (!canRedo() || !m_history[m_historyPosition].instrumentEdit) return {};
    return m_history[m_historyPosition].instrumentEdit->trackId;
}

std::optional<int> Project::undoChangesEffects() const
{
    if (!canUndo() || !m_history[m_historyPosition - 1].effectRemoval) return {};
    return m_history[m_historyPosition - 1].effectRemoval->trackId;
}

std::optional<int> Project::redoChangesEffects() const
{
    if (!canRedo() || !m_history[m_historyPosition].effectRemoval) return {};
    return m_history[m_historyPosition].effectRemoval->trackId;
}

bool Project::storeTrackAcousticGuitar(int id, const acousticguitar::Settings& settings)
{
    auto* track = findTrack(id);
    if (!track) return false;
    track->acousticGuitar = acousticguitar::sanitize(settings);
    return true;
}

bool Project::setTrackChords(int id, const chords::Settings& settings)
{
    auto* track = findTrack(id);
    if (!track) return false;
    const auto before = Track::chordsPage(track->chords.instrument);
    track->chords = chords::sanitize(settings);
    const auto after = Track::chordsPage(track->chords.instrument);
    if (before != after && track->type == "Chords")        // the instrument's page follows it
        for (auto& slot : track->effects)
            if (slot.type == before) { slot = {m_nextEffectId++, after}; break; }
    return true;
}

bool Project::setTrackEqBand(int id, int band, float gainDb)
{
    auto* track = effects(id);   // a track, the master or a clip
    if (!track || band < 0 || band >= static_cast<int>(track->eqGainDb.size()) || !std::isfinite(gainDb))
        return false;
    track->eqGainDb[static_cast<std::size_t>(band)] = std::clamp(gainDb, -12.0f, 12.0f);
    return true;
}

int Project::addTrackEffect(int trackId, const std::string& type)
{
    auto* track = effects(trackId);   // a track, the master or a clip
    if (!track || !effectchain::canAdd(track->effects, type)) return -1;
    track->effects.push_back({m_nextEffectId++, type});
    return track->effects.back().id;
}

bool Project::removeTrackEffect(int trackId, int effectId)
{
    auto* track = effects(trackId);   // a track, the master or a clip
    if (!track) return false;
    const auto it = std::find_if(track->effects.begin(), track->effects.end(),
                                 [effectId](const auto& slot) { return slot.id == effectId; });
    if (it == track->effects.end() || !effectchain::canRemove(it->type)) return false;
    std::vector<std::pair<std::size_t, TrackEffectSlot>> removed{{std::size_t(it - track->effects.begin()), *it}};
    track->effects.erase(it);
    rememberRemovedEffects(trackId, std::move(removed));
    return true;
}

bool Project::replaceAddedEffects(int trackId, const std::vector<std::string>& types)
{
    auto* track = findTrack(trackId);
    if (!track) return false;
    std::vector<std::pair<std::size_t, TrackEffectSlot>> removed;
    std::vector<TrackEffectSlot> chain;
    for (std::size_t i = 0; i < track->effects.size(); ++i) {
        if (effectchain::canRemove(track->effects[i].type)) removed.emplace_back(i, track->effects[i]);
        else chain.push_back(track->effects[i]);
    }
    track->effects = std::move(chain);
    bool changed = !removed.empty();
    for (const auto& type : types) changed |= addTrackEffect(trackId, type) > 0;
    std::erase_if(removed, [&](const auto& entry) {
        return std::any_of(track->effects.begin(), track->effects.end(), [&](const auto& slot) { return slot.type == entry.second.type; });
    });
    rememberRemovedEffects(trackId, std::move(removed));
    return changed;
}

void Project::rememberRemovedEffects(int trackId, std::vector<std::pair<std::size_t, TrackEffectSlot>> removed)
{
    auto* track = findTrack(trackId);
    if (!track) return;   // a clip's effects have no envelopes
    ClipEdit::EffectRemoval removal{trackId, {}, {}};
    for (auto& [index, slot] : removed) {
        const auto had = removal.envelopes.size();
        for (const auto& envelope : track->parameterEnvelopes)
            if (envelope.id.effect == slot.type) removal.envelopes.push_back(envelope);
        if (removal.envelopes.size() == had) continue;
        std::erase_if(track->parameterEnvelopes, [&](const auto& envelope) { return envelope.id.effect == slot.type; });
        removal.removed.emplace_back(index, std::move(slot));
    }
    if (removal.removed.empty()) return;
    ClipEdit edit;
    edit.effectRemoval = std::move(removal);
    edit.label = "Remove effect";
    pushHistory(std::move(edit));
}

bool Project::moveTrackEffect(int trackId, int effectId, int toIndex)
{
    auto* track = effects(trackId);   // a track, the master or a clip
    if (!track || toIndex < 0 || toIndex >= static_cast<int>(track->effects.size())) return false;
    const auto it = std::find_if(track->effects.begin(), track->effects.end(),
                                 [effectId](const auto& slot) { return slot.id == effectId; });
    if (it == track->effects.end()) return false;
    const auto from = it - track->effects.begin();
    if (from == toIndex) return false;
    auto slot = std::move(*it);
    track->effects.erase(it);
    track->effects.insert(track->effects.begin() + toIndex, std::move(slot));
    return true;
}

bool Project::setTrackEffects(int trackId, const std::vector<std::string>& types)
{
    auto* track = effects(trackId);   // a track, the master or a clip
    if (!track) return false;
    const auto* owner = isClipEffectsId(trackId) ? nullptr : findTrack(trackId);
    const auto initial = owner ? owner->fixedPages() : effectchain::initialEffects(effectOwnerType(trackId));
    const auto isInitial = [&initial](const std::string& type) {
        return std::find(initial.begin(), initial.end(), type) != initial.end();
    };
    for (auto it = types.begin(); it != types.end(); ++it) {
        const auto* effect = effectchain::find(*it);
        const bool duplicate = std::find(types.begin(), it, *it) != it;
        if (!effect || duplicate || (!effect->addable && !isInitial(*it))) return false;
    }
    std::vector<TrackEffectSlot> chain;
    for (const auto& type : initial)   // fixed effects the file left out go back in front
        if (!effectchain::canRemove(type) && std::find(types.begin(), types.end(), type) == types.end())
            chain.push_back({m_nextEffectId++, type});
    for (const auto& type : types) chain.push_back({m_nextEffectId++, type});
    track->effects = std::move(chain);
    return true;
}

int Project::addAudioClip(int trackId, AudioClip clip)
{
    auto* track = findTrack(trackId);
    if (!track || track->isFolder() || clip.start < 0 || clip.length <= 0 || clip.sourceOffset < 0
        || clip.start > std::numeric_limits<std::int64_t>::max() - clip.length)
        return -1;
    clip.id = m_nextClipId++;
    auto before = track->audioClips;
    track->audioClips.push_back(std::move(clip));
    rememberClipEdit(trackId, std::move(before), "Add clip");
    return track->audioClips.back().id;
}

std::vector<int> Project::addAudioClips(const std::vector<std::pair<int, AudioClip>>& clips)
{
    if (clips.empty()) return {};
    for (const auto& [trackId, clip] : clips) {
        const auto* track = findTrack(trackId);
        if (!track || track->isFolder() || clip.start < 0 || clip.length <= 0 || clip.sourceOffset < 0
            || clip.start > std::numeric_limits<std::int64_t>::max() - clip.length)
            return {};
    }
    ClipEdit edit;
    std::vector<int> newIds;
    newIds.reserve(clips.size());
    for (const auto& [trackId, clipCandidate] : clips) {
        if (std::none_of(edit.tracks.begin(), edit.tracks.end(), [trackId](const auto& t) { return t.trackId == trackId; })) {
            const auto& existingClips = findTrack(trackId)->audioClips;
            edit.tracks.push_back({trackId, existingClips, existingClips});
        }
        auto trackEdit = std::find_if(edit.tracks.begin(), edit.tracks.end(), [trackId](const auto& t) { return t.trackId == trackId; });
        AudioClip clip = clipCandidate;
        clip.id = m_nextClipId++;
        newIds.push_back(clip.id);
        trackEdit->after.push_back(std::move(clip));
    }
    edit.label = clips.size() == 1 ? "Add clip" : "Add clips";
    pushHistory(std::move(edit));
    for (const auto& state : m_history.back().tracks) findTrack(state.trackId)->audioClips = state.after;
    return newIds;
}

bool Project::removeAudioClip(int trackId, int clipId)
{
    auto* track = findTrack(trackId);
    if (!track)
        return false;
    const auto it = std::find_if(track->audioClips.begin(), track->audioClips.end(), [clipId](const AudioClip& clip) {
        return clip.id == clipId;
    });
    if (it == track->audioClips.end())
        return false;
    auto before = track->audioClips;
    track->audioClips.erase(it);
    rememberClipEdit(trackId, std::move(before), "Delete clip");
    return true;
}

bool Project::resizeAudioClip(int trackId, int clipId, std::int64_t lengthSamples)
{
    auto* track = findTrack(trackId);
    if (!track || lengthSamples <= 0)
        return false;
    const auto it = std::find_if(track->audioClips.begin(), track->audioClips.end(), [clipId](const AudioClip& clip) {
        return clip.id == clipId;
    });
    if (it == track->audioClips.end()
        || it->start > std::numeric_limits<std::int64_t>::max() - lengthSamples)
        return false;
    if (it->length == lengthSamples) return true;
    auto before = track->audioClips;
    it->length = lengthSamples;
    rememberClipEdit(trackId, std::move(before), "Resize clip");
    return true;
}

bool Project::setClipBounds(int trackId, int clipId, std::int64_t start, std::int64_t length, std::int64_t offset) {
    auto* track = findTrack(trackId);
    if (!track || start < 0 || length <= 0 || offset < 0 || start > INT64_MAX - length) return false;
    auto clip = std::find_if(track->audioClips.begin(), track->audioClips.end(), [clipId](const auto& c){return c.id==clipId;});
    if (clip == track->audioClips.end()) return false;
    if (clip->start == start && clip->length == length && clip->sourceOffset == offset) return true;
    auto before = track->audioClips;
    clip->start=start; clip->length=length; clip->sourceOffset=offset;
    rememberClipEdit(trackId,std::move(before), "Trim clip"); return true;
}
int Project::splitAudioClip(int trackId, int clipId, std::int64_t position, std::int64_t sourceOffset) {
    auto* track = findTrack(trackId); if (!track || sourceOffset < 0) return -1;
    auto clip = std::find_if(track->audioClips.begin(), track->audioClips.end(), [clipId](const auto& c){return c.id==clipId;});
    if (clip == track->audioClips.end() || position <= clip->start || position >= clip->start+clip->length) return -1;
    auto before = track->audioClips; AudioClip right=*clip;
    right.id=m_nextClipId++; right.start=position; right.length=clip->start+clip->length-position; right.sourceOffset=sourceOffset;
    clip->length=position-clip->start;
    clip->fadeOut=0; right.fadeIn=0;   // the left piece keeps the fade-in, the right the fade-out (G8)
    clip->fadeIn=std::min(clip->fadeIn,clip->length); right.fadeOut=std::min(right.fadeOut,right.length);
    if (!clip->notes.empty()) {
        // Notes are origin-relative, so the split point in note space is the right half's
        // offset. Notes starting before it stay left, the rest move right (no duplicates).
        const std::int64_t origin=clip->start-clip->sourceOffset;
        const double splitBeat=m_tempo.beatsBetween(double(origin),double(origin+sourceOffset));
        right.notes.clear();
        std::vector<MidiNote> left;
        for (const auto& n:clip->notes) (n.startBeat<splitBeat ? left : right.notes).push_back(n);
        clip->notes=std::move(left);
    }
    track->audioClips.push_back(right);
    rememberClipEdit(trackId,std::move(before), "Split clip"); return right.id;
}

bool Project::joinLastClipEdits()
{
    if (m_historyPosition < 2 || m_historyPosition != m_history.size()) return false;
    auto& first = m_history[m_history.size() - 2];
    auto& last = m_history.back();
    const auto plain = [](const ClipEdit& e) {
        return e.tracks.size() == 1 && !e.envelope && e.envelopes.empty() && !e.removedTrack && e.gainClipId < 0 && e.fadeClipId < 0;
    };
    if (!plain(first) || !plain(last) || first.tracks.front().trackId != last.tracks.front().trackId) return false;
    first.tracks.front().after = std::move(last.tracks.front().after);
    m_history.pop_back();
    m_historyPosition = m_history.size();
    return true;
}

bool Project::canMergeAudioClips(int trackId, int first, int second, double sourceRate) const {
    const auto* track=findTrack(trackId);
    if (!track || first==second || !std::isfinite(sourceRate) || sourceRate<=0) return false;
    const AudioClip *a=nullptr,*b=nullptr;
    for (const auto& clip:track->audioClips) {
        if (clip.id==first) a=&clip;
        if (clip.id==second) b=&clip;
    }
    if (!a || !b) return false;
    if (a->start>b->start) std::swap(a,b);
    return a->start+a->length==b->start && a->poolId==b->poolId
        && a->sourceOffset+std::llround(a->length*sourceRate/m_tempo.sampleRate())==b->sourceOffset
        && a->effectsPrinted==b->effectsPrinted && a->gainDb==b->gainDb
        && a->reversed==b->reversed && a->polarityInverted==b->polarityInverted
        && a->takes==b->takes && a->fadeOut==0 && b->fadeIn==0;
}

bool Project::mergeAudioClips(int trackId, int first, int second, double sourceRate) {
    if (!canMergeAudioClips(trackId,first,second,sourceRate)) return false;
    auto* track=findTrack(trackId);
    auto a=std::find_if(track->audioClips.begin(),track->audioClips.end(),[&](const auto& c){return c.id==first;});
    auto b=std::find_if(track->audioClips.begin(),track->audioClips.end(),[&](const auto& c){return c.id==second;});
    if (a->start>b->start) std::swap(a,b);
    auto before=track->audioClips;
    a->length+=b->length; a->fadeOut=b->fadeOut;
    track->audioClips.erase(b);
    rememberClipEdit(trackId,std::move(before), "Merge clips"); return true;
}

bool Project::moveAudioClip(int trackId, int clipId, std::int64_t start) {
    auto* track = findTrack(trackId);
    if (!track || start < 0) return false;
    auto clip = std::find_if(track->audioClips.begin(), track->audioClips.end(),
        [clipId](const auto& c) { return c.id == clipId; });
    if (clip == track->audioClips.end() || start > INT64_MAX - clip->length) return false;
    if (clip->start == start) return true;
    auto before = track->audioClips; clip->start = start;
    rememberClipEdit(trackId, std::move(before), "Move clip"); return true;
}

bool Project::setClipGain(int trackId, int clipId, float gainDb, bool continueEdit) {
    auto* track = findTrack(trackId);
    if (!track || !std::isfinite(gainDb)) return false;
    const float clampedGain = std::clamp(gainDb, -120.0f, 24.0f);
    auto it = std::find_if(track->audioClips.begin(), track->audioClips.end(),
                           [clipId](const auto& c) { return c.id == clipId; });
    if (it == track->audioClips.end()) return false;
    if (it->gainDb == clampedGain) return true;
    const bool extendLast = continueEdit && m_historyPosition > 0 && m_historyPosition == m_history.size()
        && m_history.back().gainClipId == clipId && m_history.back().tracks.size() == 1
        && m_history.back().tracks.front().trackId == trackId;
    auto before = track->audioClips;
    it->gainDb = clampedGain;
    if (extendLast) {
        m_history.back().tracks.front().after = track->audioClips; // keep the original "before"
    } else {
        rememberClipEdit(trackId, std::move(before), "Clip gain");
        m_history.back().gainClipId = clipId;
    }
    return true;
}

bool Project::setClipFades(int trackId, int clipId, std::int64_t fadeIn, std::int64_t fadeOut, bool continueEdit) {
    auto* track = findTrack(trackId);
    if (!track || fadeIn < 0 || fadeOut < 0) return false;
    auto it = std::find_if(track->audioClips.begin(), track->audioClips.end(),
                           [clipId](const auto& c) { return c.id == clipId; });
    if (it == track->audioClips.end()) return false;
    fadeIn = std::min(fadeIn, it->length);
    fadeOut = std::min(fadeOut, it->length - fadeIn);
    if (it->fadeIn == fadeIn && it->fadeOut == fadeOut) return true;
    const bool extendLast = continueEdit && m_historyPosition > 0 && m_historyPosition == m_history.size()
        && m_history.back().fadeClipId == clipId && m_history.back().tracks.size() == 1
        && m_history.back().tracks.front().trackId == trackId;
    auto before = track->audioClips;
    it->fadeIn = fadeIn;
    it->fadeOut = fadeOut;
    if (extendLast) {
        m_history.back().tracks.front().after = track->audioClips; // keep the original "before"
    } else {
        rememberClipEdit(trackId, std::move(before), "Clip fades");
        m_history.back().fadeClipId = clipId;
    }
    return true;
}

void playedFades(std::vector<FadeSpan>& clips) {
    auto played = clips;
    for (std::size_t i = 0; i < clips.size(); ++i)
        for (std::size_t j = 0; j < clips.size(); ++j) {
            if (i == j) continue;
            const auto& a = clips[i];   // the earlier one
            const auto& b = clips[j];
            const std::int64_t aEnd = a.start + a.length, bEnd = b.start + b.length;
            if (b.start < a.start || (b.start == a.start && j < i)) continue;
            if (b.start >= aEnd || bEnd <= aEnd) continue;   // apart, or b inside a
            const std::int64_t overlap = aEnd - b.start;
            played[i].fadeOut = std::max(played[i].fadeOut, overlap);
            played[j].fadeIn = std::max(played[j].fadeIn, overlap);
        }
    for (auto& f : played) {
        f.length = std::max<std::int64_t>(f.length, 0);
        f.fadeIn = std::max<std::int64_t>(f.fadeIn, 0);
        f.fadeOut = std::max<std::int64_t>(f.fadeOut, 0);
        if (f.fadeIn + f.fadeOut > f.length) {   // share the clip, keeping their proportion
            const double scale = double(f.length) / double(f.fadeIn + f.fadeOut);
            f.fadeIn = std::int64_t(double(f.fadeIn) * scale);
            f.fadeOut = f.length - f.fadeIn;
        }
    }
    clips = std::move(played);
}

bool Project::setClipNotes(int trackId, int clipId, std::vector<MidiNote> notes) {
    auto* track = findTrack(trackId);
    if (!track) return false;
    auto it = std::find_if(track->audioClips.begin(), track->audioClips.end(),
                           [clipId](const auto& c) { return c.id == clipId; });
    if (it == track->audioClips.end()) return false;
    for (auto& n : notes) n.selected = false; // selection is editor state, not document state
    if (it->notes == notes) return true;
    const int link = it->link;
    if (link == 0) {
        auto before = track->audioClips;
        it->notes = std::move(notes);
        rememberClipEdit(trackId, std::move(before), "Edit notes");
        return true;
    }
    ClipEdit edit;
    edit.label = "Edit notes";
    for (auto& t : m_tracks) {
        if (std::none_of(t->audioClips.begin(), t->audioClips.end(), [&](const AudioClip& c) { return c.link == link; })) continue;
        auto before = t->audioClips;
        for (auto& c : t->audioClips) if (c.link == link) c.notes = notes;
        edit.tracks.push_back({t->id, std::move(before), t->audioClips});
    }
    pushHistory(std::move(edit));
    return true;
}

bool Project::isLinked(int clipId) const
{
    int link = 0;
    for (const auto& t : m_tracks)
        for (const auto& c : t->audioClips) if (c.id == clipId) link = c.link;
    if (link == 0) return false;
    int count = 0;
    for (const auto& t : m_tracks)
        for (const auto& c : t->audioClips) count += c.link == link;
    return count > 1;
}

int Project::duplicateLinked(int trackId, int clipId, std::int64_t start)
{
    auto* track = findTrack(trackId);
    if (!track || start < 0) return -1;
    auto it = std::find_if(track->audioClips.begin(), track->audioClips.end(), [&](const AudioClip& c) { return c.id == clipId; });
    if (it == track->audioClips.end() || start > INT64_MAX / 4 - it->length) return -1;
    auto before = track->audioClips;
    if (it->link == 0) {                                   // a new link: one no clip has
        int next = 1;
        for (const auto& t : m_tracks) for (const auto& c : t->audioClips) next = std::max(next, c.link + 1);
        it->link = next;
    }
    AudioClip copy = *it;
    copy.id = takeClipId();
    copy.start = start;
    copy.takes = {};
    track->audioClips.push_back(std::move(copy));
    rememberClipEdit(trackId, std::move(before), "Duplicate linked");
    return track->audioClips.back().id;
}

bool Project::unlinkClip(int trackId, int clipId)
{
    auto* track = findTrack(trackId);
    if (!track) return false;
    auto it = std::find_if(track->audioClips.begin(), track->audioClips.end(), [&](const AudioClip& c) { return c.id == clipId; });
    if (it == track->audioClips.end() || it->link == 0) return false;
    auto before = track->audioClips;
    it->link = 0;
    rememberClipEdit(trackId, std::move(before), "Unlink clip");
    return true;
}

bool Project::editClipGroup(const std::vector<ClipChange>& changes, bool withEffects) {
    if (changes.empty()) return false;
    ClipEdit edit;
    std::vector<int> ids;
    for (const auto& change:changes) {
        const auto* track=findTrack(change.trackId);
        const auto& clip=change.clip;
        if (!track || std::find(ids.begin(),ids.end(),clip.id)!=ids.end()
            || std::none_of(track->audioClips.begin(),track->audioClips.end(),[&](const auto& c){return c.id==clip.id;})
            || clip.start<0 || clip.length<=0 || clip.sourceOffset<0 || clip.start>INT64_MAX-clip.length) return false;
        ids.push_back(clip.id);
        const int destinationId=change.remove || change.destinationTrackId<0 ? change.trackId : change.destinationTrackId;
        if (!findTrack(destinationId) || findTrack(destinationId)->isFolder()) return false;
        for (int id:{change.trackId,destinationId}) {
            if (std::none_of(edit.tracks.begin(),edit.tracks.end(),[&](const auto& t){return t.trackId==id;})) {
                const auto& clips=findTrack(id)->audioClips;
                edit.tracks.push_back({id,clips,clips});
            }
        }
        auto source=std::find_if(edit.tracks.begin(),edit.tracks.end(),[&](const auto& t){return t.trackId==change.trackId;});
        auto at=std::find_if(source->after.begin(),source->after.end(),[&](const auto& c){return c.id==clip.id;});
        if (change.remove || destinationId!=change.trackId) source->after.erase(at);
        else *at=clip;
        if (!change.remove && destinationId!=change.trackId) {
            auto destination=std::find_if(edit.tracks.begin(),edit.tracks.end(),[&](const auto& t){return t.trackId==destinationId;});
            destination->after.push_back(clip);
        }
    }
    edit.label = "Edit clips";
    if (withEffects) edit.effectClipIds = ids;
    pushHistory(std::move(edit));
    for (const auto& state:m_history.back().tracks) findTrack(state.trackId)->audioClips=state.after;
    return true;
}

bool Project::replaceTrackContent(std::vector<TrackContent> contents) {
    if (contents.empty()) return false;
    std::vector<int> trackIds, clipIds;
    for (const auto& content : contents) {
        if (!findTrack(content.trackId) || std::find(trackIds.begin(), trackIds.end(), content.trackId) != trackIds.end()) return false;
        if (findTrack(content.trackId)->isFolder() && !content.clips.empty()) return false;   // a folder holds no clips
        trackIds.push_back(content.trackId);
        for (const auto& parameter : content.parameters)
            if (!findTrack(content.trackId)->hasParameter(parameter.id)) return false;
        for (const auto& clip : content.clips) {
            if (clip.id <= 0 || std::find(clipIds.begin(), clipIds.end(), clip.id) != clipIds.end()
                || clip.start < 0 || clip.length <= 0 || clip.sourceOffset < 0 || clip.start > INT64_MAX - clip.length) return false;
            clipIds.push_back(clip.id);
        }
    }
    // A clip id may not also live on a track this step leaves alone.
    for (const auto& track : m_tracks) {
        if (std::find(trackIds.begin(), trackIds.end(), track->id) != trackIds.end()) continue;
        for (const auto& clip : track->audioClips)
            if (std::find(clipIds.begin(), clipIds.end(), clip.id) != clipIds.end()) return false;
    }
    ClipEdit edit;
    for (auto& content : contents) {
        auto* track = findTrack(content.trackId);
        edit.tracks.push_back({content.trackId, track->audioClips, content.clips});
        automation::VolumeEnvelope after = track->volumeEnvelope;
        after.restoreContent(content.envelope);
        edit.envelopes.push_back({content.trackId, track->volumeEnvelope, after});
        for (const auto& parameter : content.parameters) {
            if (!track->envelopeLine(parameter.id)) track->parameterEnvelopes.push_back({parameter.id, {}});
            const auto& line = *track->envelopeLine(parameter.id);
            after = line;
            after.restoreContent(parameter.line);
            edit.envelopes.push_back({content.trackId, line, after, -1, parameter.id});
        }
    }
    edit.label = "Edit range";
    pushHistory(std::move(edit));
    for (const auto& envelope : m_history.back().envelopes) restoreEnvelopeEdit(envelope, true);
    for (const auto& state : m_history.back().tracks) findTrack(state.trackId)->audioClips = state.after;
    return true;
}

void Project::rememberClipEdit(int trackId, std::vector<AudioClip> before, const char* label)
{
    ClipEdit edit;
    edit.tracks.push_back({trackId, std::move(before), findTrack(trackId)->audioClips});
    edit.label = label;
    pushHistory(std::move(edit));
}

int Project::addEnvelopePoint(int trackId, std::int64_t position, double level, const automation::ParameterId& parameter)
{
    auto* line = envelopeLine(trackId, parameter);
    if (!line) return -1;
    auto before = *line;
    const int index = line->addPoint(position, level);
    if (index >= 0) rememberEnvelopeEdit(trackId, std::move(before), "Add envelope point", -1, parameter);
    return index;
}

bool Project::moveEnvelopePoint(int trackId, int index, std::int64_t position, double level, bool continueEdit, const automation::ParameterId& parameter)
{
    auto* line = envelopeLine(trackId, parameter);
    if (!line) return false;
    auto before = *line;
    if (!line->movePoint(index, position, level)) return false;
    if (line->sameContent(before)) return true;
    const bool extendLast = continueEdit && m_historyPosition > 0 && m_historyPosition == m_history.size()
        && m_history.back().envelope && m_history.back().envelope->trackId == trackId
        && m_history.back().envelope->parameter == parameter && m_history.back().envelope->movedPoint == index;
    if (extendLast) m_history.back().envelope->after = *line;   // keep the original "before"
    else rememberEnvelopeEdit(trackId, std::move(before), "Move envelope point", index, parameter);
    return true;
}

bool Project::removeEnvelopePoint(int trackId, int index, const automation::ParameterId& parameter)
{
    auto* line = envelopeLine(trackId, parameter);
    if (!line) return false;
    auto before = *line;
    if (!line->removePoint(index)) return false;
    rememberEnvelopeEdit(trackId, std::move(before), "Delete envelope point", -1, parameter);
    return true;
}

bool Project::setEnvelopePointShape(int trackId, int index, automation::CurveShape shape, const automation::ParameterId& parameter)
{
    auto* line = envelopeLine(trackId, parameter);
    if (!line) return false;
    auto before = *line;
    if (!line->setPointShape(index, shape)) return false;
    if (!line->sameContent(before)) rememberEnvelopeEdit(trackId, std::move(before), "Envelope curve", -1, parameter);
    return true;
}

bool Project::setEnvelopeBypassed(int trackId, bool bypassed, const automation::ParameterId& parameter)
{
    auto* line = envelopeLine(trackId, parameter);
    if (!line) return false;
    if (line->bypassed() == bypassed) return true;
    auto before = *line;
    line->setBypassed(bypassed);
    rememberEnvelopeEdit(trackId, std::move(before), bypassed ? "Bypass envelope" : "Turn envelope on", -1, parameter);
    return true;
}

bool Project::setEnvelopeShown(int trackId, bool shown, const automation::ParameterId& parameter)
{
    auto* track = findTrack(trackId);
    if (!track) return false;
    if (shown && !track->envelopeLine(parameter)) {
        if (!track->hasParameter(parameter)) return false;
        track->parameterEnvelopes.push_back({parameter, {}});
    }
    auto* line = track->envelopeLine(parameter);
    if (!line) return false;
    // Showing an envelope that has no points gives it a start point where its control stands
    // (volume: 0 dB), as part of the view change: not an undo step of its own.
    if (shown && line->points().empty()) line->addPoint(0, track->controlLevel(parameter));
    line->setShown(shown);
    return true;
}

bool Project::setTakeLanesShown(int trackId, bool shown)
{
    auto* track = findTrack(trackId);
    if (!track) return false;
    track->takeLanesShown = shown;
    return true;
}

bool Project::setEnvelopeOverClips(int trackId, bool overClips, const automation::ParameterId& parameter)
{
    auto* line = envelopeLine(trackId, parameter);
    if (!line) return false;
    line->setOverClips(overClips);
    return true;
}

automation::VolumeEnvelope* Project::envelopeLine(int trackId, const automation::ParameterId& parameter)
{
    auto* track = findTrack(trackId);
    return track ? track->envelopeLine(parameter) : nullptr;
}

void Project::restoreEnvelopeEdit(const EnvelopeEdit& edit, bool after)
{
    if (auto* line = envelopeLine(edit.trackId, edit.parameter)) line->restoreContent(after ? edit.after : edit.before);
}

void Project::rememberEnvelopeEdit(int trackId, automation::VolumeEnvelope before, const char* label, int movedPoint,
                                   const automation::ParameterId& parameter)
{
    ClipEdit edit;
    edit.envelope = EnvelopeEdit{trackId, std::move(before), *envelopeLine(trackId, parameter), movedPoint, parameter};
    edit.label = label;
    pushHistory(std::move(edit));
}

bool Project::foldIntoAddedTracks(std::size_t mark, const std::vector<int>& ids)
{
    if (ids.empty() || mark > m_history.size() || m_historyPosition != m_history.size()) return false;
    m_history.erase(m_history.begin() + std::ptrdiff_t(mark), m_history.end());
    m_historyPosition = m_history.size();
    ClipEdit edit;
    edit.addedTrackIds = ids;
    edit.label = "Import audio";
    pushHistory(std::move(edit));
    return true;
}

bool Project::undoChangesTracks() const
{
    return canUndo() && !m_history[m_historyPosition - 1].addedTrackIds.empty();
}

bool Project::redoChangesTracks() const
{
    return canRedo() && !m_history[m_historyPosition].addedTrackIds.empty();
}

void Project::restoreClips(int trackId, std::vector<AudioClip> clips, const std::vector<int>& effectClipIds)
{
    // Clip effect settings are not part of clip-edit undo (like a track's effects): a clip that
    // is still there keeps its current effects, unless the step changed them itself.
    auto* track = findTrack(trackId);
    if (!track) return;
    for (auto& clip : clips)
        for (const auto& current : track->audioClips)
            if (current.id == clip.id) {
                if (std::find(effectClipIds.begin(), effectClipIds.end(), clip.id) == effectClipIds.end()) clip.fx = current.fx;
                break;
            }
    track->audioClips = std::move(clips);
}

bool Project::editMarkers(markers::List after, const char* label)
{
    if (after == m_markers) return false;
    ClipEdit edit;
    edit.label = label;
    edit.markerEdit.emplace(m_markers, after);
    m_markers = std::move(after);
    pushHistory(std::move(edit));
    return true;
}

int Project::undo()
{
    if (!canUndo()) return -1;
    auto& edit = m_history[--m_historyPosition];
    if (edit.markerEdit) { m_markers = edit.markerEdit->first; return 0; }
    if (edit.instrumentEdit) {
        if (auto* track = findTrack(edit.instrumentEdit->trackId)) {
            const auto& side = edit.instrumentEdit->before;
            track->type = side.type; track->name = side.name; track->effects = side.effects;
        }
        return edit.instrumentEdit->trackId;
    }
    if (edit.effectRemoval) {
        const auto& removal = *edit.effectRemoval;
        if (auto* track = findTrack(removal.trackId)) {
            for (const auto& [index, slot] : removal.removed) {
                if (std::any_of(track->effects.begin(), track->effects.end(), [&](const auto& s) { return s.type == slot.type; }))
                    continue;   // added again since (adding is not a step)
                track->effects.insert(track->effects.begin() + std::ptrdiff_t(std::min(index, track->effects.size())), slot);
            }
            for (const auto& envelope : removal.envelopes) {
                std::erase_if(track->parameterEnvelopes, [&](const auto& e) { return e.id == envelope.id; });
                track->parameterEnvelopes.push_back(envelope);
            }
        }
        return removal.trackId;
    }
    if (!edit.addedTrackIds.empty()) {   // an import: the tracks go, kept for redo
        edit.addedTracks.clear();
        for (int id : edit.addedTrackIds) {
            const auto index = indexOfTrack(id);
            if (index >= m_tracks.size()) continue;
            edit.addedTracks.emplace_back(index, *m_tracks[index]);
            m_tracks.erase(m_tracks.begin() + static_cast<std::ptrdiff_t>(index));
        }
        return edit.addedTrackIds.front();
    }
    if (edit.removedTrack) {
        const auto index = std::min(edit.removedIndex, m_tracks.size());
        m_tracks.insert(m_tracks.begin() + static_cast<std::ptrdiff_t>(index), std::make_unique<Track>(*edit.removedTrack));
        for (const auto& [id, before, after] : edit.refolded) if (auto* t = findTrack(id)) t->folderId = before;
        return edit.removedTrack->id;
    }
    if (edit.envelope) {
        restoreEnvelopeEdit(*edit.envelope, false);
        return edit.envelope->trackId;
    }
    for (const auto& envelope : edit.envelopes) restoreEnvelopeEdit(envelope, false);
    for (const auto& track:edit.tracks) restoreClips(track.trackId, track.before, edit.effectClipIds);
    if (edit.tracks.empty()) return edit.envelopes.empty() ? -1 : edit.envelopes.front().trackId;
    return edit.tracks.front().trackId;
}

int Project::redo()
{
    if (!canRedo()) return -1;
    auto& edit = m_history[m_historyPosition++];
    if (edit.markerEdit) { m_markers = edit.markerEdit->second; return 0; }
    if (edit.instrumentEdit) {
        if (auto* track = findTrack(edit.instrumentEdit->trackId)) {
            const auto& side = edit.instrumentEdit->after;
            track->type = side.type; track->name = side.name; track->effects = side.effects;
        }
        return edit.instrumentEdit->trackId;
    }
    if (edit.effectRemoval) {
        const auto& removal = *edit.effectRemoval;
        if (auto* track = findTrack(removal.trackId))
            for (const auto& [index, slot] : removal.removed) {
                std::erase_if(track->effects, [&](const auto& s) { return s.type == slot.type; });
                std::erase_if(track->parameterEnvelopes, [&](const auto& e) { return e.id.effect == slot.type; });
            }
        return removal.trackId;
    }
    if (!edit.addedTrackIds.empty()) {   // the import again: back at their rows, in reverse
        for (auto it = edit.addedTracks.rbegin(); it != edit.addedTracks.rend(); ++it) {
            const auto index = std::min(it->first, m_tracks.size());
            m_tracks.insert(m_tracks.begin() + static_cast<std::ptrdiff_t>(index), std::make_unique<Track>(it->second));
        }
        edit.addedTracks.clear();
        return edit.addedTrackIds.front();
    }
    if (edit.removedTrack) {
        const auto index = indexOfTrack(edit.removedTrack->id);
        if (index < m_tracks.size()) m_tracks.erase(m_tracks.begin() + static_cast<std::ptrdiff_t>(index));
        for (const auto& [id, before, after] : edit.refolded) if (auto* t = findTrack(id)) t->folderId = after;
        return edit.removedTrack->id;
    }
    if (edit.envelope) {
        restoreEnvelopeEdit(*edit.envelope, true);
        return edit.envelope->trackId;
    }
    for (const auto& envelope : edit.envelopes) restoreEnvelopeEdit(envelope, true);
    for (const auto& track:edit.tracks) restoreClips(track.trackId, track.after, edit.effectClipIds);
    if (edit.tracks.empty()) return edit.envelopes.empty() ? -1 : edit.envelopes.front().trackId;
    return edit.tracks.front().trackId;
}

double Project::contentEndBeats() const noexcept
{
    double endBeat = 0.0;
    for (const auto& track : m_tracks) {
        for (const auto& clip : track->audioClips) {
            if (clip.start < 0 || clip.length <= 0
                || clip.start > std::numeric_limits<std::int64_t>::max() - clip.length)
                continue;
            endBeat = std::max(endBeat, m_tempo.beatAt(clip.start + clip.length));
        }
    }
    return endBeat;
}
