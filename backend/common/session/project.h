#pragma once

#include <optional>
#include <utility>
#include <string_view>
#include "common/transport/tempomap.h"
#include "common/session/markers.h"
#include "common/midi/midinote.h"
#include "common/trackEffectsPanel/effectchain.h"
#include "common/trackEffectsPanel/plugins/chaosEq/chaoseqsettings.h"
#include "instruments/drums/acoustic/drumkitsettings.h"
#include "instruments/drums/electronic/electrosettings.h"
#include "instruments/piano/pianosettings.h"
#include "instruments/harmonium/harmoniumsettings.h"
#include "instruments/synth/synthsettings.h"
#include "instruments/guitar/bass/basssettings.h"
#include "instruments/guitar/acoustic/common/acousticsettings.h"
#include "instruments/strings/stringssettings.h"
#include "instruments/chords/chordsettings.h"
#include "timeline/volumeenvelope.h"
#include "timeline/parameterenvelope.h"
#include "common/trackEffectsPanel/plugins/mixFx/mixfxspec.h"
#include "common/trackEffectsPanel/effectstate.h"
#include "common/session/cliptakes.h"
#include "common/mixerpanel.h"
#include "trackList/tracklayout.h"

#include <cstdint>
#include <array>
#include <memory>
#include <string>
#include <vector>

// The document. UI thread only. The audio thread never sees these types.
struct AudioClip {
    int id = 0;
    std::string poolId;
    std::int64_t start = 0;
    std::int64_t length = 0;
    std::int64_t sourceOffset = 0;
    std::int64_t fadeIn = 0;
    std::int64_t fadeOut = 0;
    float gainDb = 0.0f;
    bool effectsPrinted = true;
    // Clip tools (restMap G14), non-destructive. A reversed clip reads a reversed copy of its
    // audio (TrackList::clipAudio), so sourceOffset counts in that copy and trims / splits work
    // the same way; polarity inverted plays the clip upside down (gain times -1).
    bool reversed = false;
    bool polarityInverted = false;
    // Clip effects (restMap R2): run on this clip's audio before the track's effects. Audio
    // clips only. Copied with the clip (paste, duplicate, split: each piece its own copy).
    EffectState fx;
    // Pattern notes. startBeat is measured from the clip's content origin
    // (start - sourceOffset), so trims/splits keep notes fixed in time like audio.
    std::vector<MidiNote> notes;
    // Linked pattern clips: clips with the same link (not 0) share their notes, so editing one
    // edits them all. Each keeps its own place, length and trim.
    int link = 0;
    // The other takes (restMap G11; session/cliptakes.h). The fields above are the active one.
    ClipTakes takes;
};

// Clip fades as they play (restMap G8). FadeSpan is one clip on a track; playedFades turns a
// track's spans' own fades into the played ones: where two clips partly overlap, the earlier
// fades out and the later fades in across the overlap (at least; a longer own fade stays), so
// the crossfade follows the clips and is never stored. A clip inside another gets none. Each
// clip's two fades together never exceed its length.
struct FadeSpan { std::int64_t start = 0, length = 0, fadeIn = 0, fadeOut = 0; };
void playedFades(std::vector<FadeSpan>& clips);

// A Folder track holds no clips: the tracks in it play through it (a bus), then through its
// effects, fader and pan.
enum class TrackKind { Audio, Instrument, Folder };
inline const char* trackKindName(TrackKind kind) noexcept
{
    return kind == TrackKind::Instrument ? "instrument" : kind == TrackKind::Folder ? "folder" : "audio";
}
inline constexpr std::string_view FolderTrackType = "Folder";

// A track's effect data (chain, EQ, Chaos EQ, mixing plugins) is its EffectState part.
struct Track : EffectState {
    int id = 0;
    TrackKind kind = TrackKind::Audio;
    std::string name;
    std::string type;
    std::string colour;   // "#rrggbb", or empty: no colour (the view draws the track plain)
    // The folder track this one is in (0: none). A folder's tracks follow it in the list;
    // Project::nesting() works out where each track really sits.
    int folderId = 0;
    bool collapsed = false;   // a folder's tracks hidden in the track list and timeline (view state)
    bool isFolder() const { return kind == TrackKind::Folder; }
    bool takesInput() const { return !isFolder(); }   // IN, MON and REC: a folder has nothing to take
    bool solo = false;
    bool muted = false;
    bool recordArmed = false;
    bool monitorEnabled = false;
    bool recordDry = false;
    std::string inputPort;
    float volume = 1.0f;
    float pan = 0.0f; // -1 left .. 0 centre .. +1 right (panlaw::balance)
    float stripWidth = static_cast<float>(mixer::defaultStripWidth); // px, clamped by mixer::clampStripWidth
    // Timeline heights in px: the track's own row and its volume envelope lane
    // (clamped by trackheight::clampTrack / clampEnvelope).
    float rowHeight = static_cast<float>(trackheight::defaultTrack);
    float envelopeHeight = static_cast<float>(trackheight::defaultEnvelope);
    bool takeLanesShown = false;   // its clips' takes in lanes under it; a view setting
    // Harmonium tracks: stops, bellows, drones... (the harmonium instrument).
    harmonium::Settings harmonium;
    // Drums tracks: room, part levels, tuning, character (the acoustic drum kit).
    drumkit::Settings drumkit;
    // Electronic Drums tracks: style, each drum's tune / decay / level, volume.
    electrodrums::Settings electrodrums;
    // Piano tracks: volume, release, resonance, velocity, brightness, scale changer.
    piano::Settings piano;
    // Chords tracks: the eight strips' chords, autoplay and key (its piano uses `piano` above).
    chords::Settings chords;
    // Synth tracks: oscillators, filter, envelopes, LFO, play mode (the synth instrument).
    synth::Settings synth;
    // Bass Guitar tracks: style, strings, pickups and tone (the bass guitar instrument).
    bass::Settings bass;
    // Acoustic Guitar (steel) and Nylon Guitar tracks: tone, release, dynamics (the sampled guitar).
    acousticguitar::Settings acousticGuitar;
    // Chords tracks: the steel-string and the nylon-string guitar's (chords.instrument picks one).
    std::array<acousticguitar::Settings, 2> chordsGuitars;
    // Strings tracks: sections, articulation, tone and level (the sampled string section).
    strings::Settings strings;
    std::vector<AudioClip> audioClips;
    // Volume envelope (restMap G6): multiplies the fader; no points = no effect.
    automation::VolumeEnvelope volumeEnvelope;
    // Pan and effect slider envelopes, one per parameter, in the order they were first shown.
    std::vector<automation::ParameterEnvelope> parameterEnvelopes;
    // A line by its id (the volume envelope for an empty one); null when the track has none.
    const automation::VolumeEnvelope* envelopeLine(const automation::ParameterId& id) const;
    automation::VolumeEnvelope* envelopeLine(const automation::ParameterId& id) { return const_cast<automation::VolumeEnvelope*>(std::as_const(*this).envelopeLine(id)); }
    // Whether the track has the parameter now: pan always, an effect's while it is on the chain.
    bool hasParameter(const automation::ParameterId& id) const;
    // Where the parameter's own control stands, as a line level (0 dB for the volume line).
    double controlLevel(const automation::ParameterId& id) const;

    bool hasLiveInput() const;
    // The guitar settings the track plays and its guitar page edits: an Acoustic or Nylon Guitar
    // track's, a Chords track's chosen guitar's; null for anything else.
    const acousticguitar::Settings* playedGuitar() const;
    acousticguitar::Settings* playedGuitar() { return const_cast<acousticguitar::Settings*>(std::as_const(*this).playedGuitar()); }
    // Its fixed pages (instrument pages the user cannot remove), in order: the track type's
    // (effectchain::initialEffects), with a Chords track's instrument page following its instrument.
    std::vector<std::string> fixedPages() const;
    static std::string chordsPage(int instrument);        // a Chords instrument's page type
    // The instrument settings of this track's type; null when it is another type. A Chords
    // track has piano settings too (its piano).
    const drumkit::Settings* drumKitSettings() const { return type == "Drums" ? &drumkit : nullptr; }
    const piano::Settings* pianoSettings() const { return type == "Piano" || type == "Chords" ? &piano : nullptr; }
    const chords::Settings* chordsSettings() const { return type == "Chords" ? &chords : nullptr; }
    const electrodrums::Settings* electroDrumsSettings() const { return type == "Electronic Drums" ? &electrodrums : nullptr; }
    const synth::Settings* synthSettings() const { return type == "Synth" ? &synth : nullptr; }
    const bass::Settings* bassSettings() const { return type == "Bass Guitar" ? &bass : nullptr; }
    const strings::Settings* stringsSettings() const { return type == "Strings" ? &strings : nullptr; }
    const harmonium::Settings* harmoniumSettings() const { return type == "Harmonium" ? &harmonium : nullptr; }
    // The guitar page that edits playedGuitar(): the track's type, or a Chords track's guitar
    // ("Acoustic Guitar" / "Nylon Guitar"); "" without one.
    std::string guitarPageType() const;
    // MON is offered for a live audio input (guitar, vocal) and for every instrument track,
    // whose live input is MIDI (a keyboard plays it).
    bool canMonitor() const { return hasLiveInput() || kind == TrackKind::Instrument; }
    bool recordsWithFx() const { return hasLiveInput() && !recordDry; }
    // Semitones the track's instrument moves every note it is sent (a scale changer): a played
    // C4 sounds C4 + keyShift(). The harmonium's and the piano's scale changers; 0 elsewhere.
    int keyShift() const;
};

class Project {
public:
    // The master track (restMap G9): its insert effects run on the whole mix, before the master
    // fader. It has this fixed id; findTrack() finds it, so the effect calls (add, remove, move,
    // EQ, Chaos EQ, mixing plugins) work on it, but it is never in tracks(): the track list,
    // timeline, mixer lanes, solo / mute and recording never see it.
    static constexpr int MasterTrackId = 2147483000;
    // Clip effects (restMap R2): an audio clip's effects have this id (base + clip id), so the
    // same effect calls, plugin pages and FX window work on them.
    static constexpr int ClipEffectsBase = 1000000000;
    static constexpr int clipEffectsId(int clipId) noexcept { return ClipEffectsBase + clipId; }
    static constexpr bool isClipEffectsId(int id) noexcept { return id > ClipEffectsBase && id < MasterTrackId; }
    // The effect data behind an id: a track's, the master's or a clip's; null for none.
    EffectState* effects(int id);
    const EffectState* effects(int id) const;
    // The owner's type, for the chain rules: a track's type, "Master", or "Clip".
    std::string effectOwnerType(int id) const;
    // The clip whose effects an id names, and its track; null for none.
    const AudioClip* clipOfEffects(int id, int* trackId = nullptr) const;
    Project();
    Track& master() noexcept { return m_master; }
    const Track& master() const noexcept { return m_master; }
    Track& addTrack(TrackKind kind, const std::string& name, const std::string& type = {});
    // Removing a track is an undoable step: undo puts it back (same id, position and content).
    void removeTrack(int id);
    void moveTrack(int from, int to);
    // Folder tracks. Each track's place, from the list order: a track sits in the folder it
    // names when that folder is open just above it (it or its folder tracks run on to here);
    // otherwise at the top level. blockEnd: one past the folder's last track (index + 1 for a
    // track that is not a folder). hidden: inside a collapsed folder.
    struct Nest {
        int parentId = 0; int depth = 0; bool hidden = false; bool hasChildren = false; std::size_t blockEnd = 0;
        bool operator==(const Nest&) const = default;
    };
    std::vector<Nest> nesting() const;
    // Moves the `count` rows at `from` so that they start at `to` (an index in the list without
    // them) and puts the first of them in folder `folderId` (0: the top level). Not undoable,
    // like moveTrack.
    bool moveTracks(std::size_t from, std::size_t count, std::size_t to, int folderId);
    bool setFolderCollapsed(int id, bool collapsed);
    Track* findTrack(int id);
    const Track* findTrack(int id) const;
    bool setTrackName(int id, const std::string& name);
    bool setTrackColour(int id, const std::string& colour);
    bool clearTrackColour(int id);   // back to no colour
    bool setTrackSolo(int id, bool enabled);
    bool setTrackMuted(int id, bool enabled);
    bool setTrackRecordArmed(int id, bool enabled);
    bool setTrackInputPort(int id, const std::string& port);
    bool setTrackVolume(int id, float volume);
    bool setTrackPan(int id, float pan);
    bool setTrackStripWidth(int id, float width);
    // Timeline heights (restMap U9), clamped by trackheight::clampTrack / clampEnvelope.
    bool setTrackRowHeight(int id, float height);
    bool setTrackEnvelopeHeight(int id, float height, const automation::ParameterId& parameter = {});
    bool setTrackEqBand(int id, int band, float gainDb);
    // Not undoable, like the 10-band EQ. The settings are sanitised for the project rate.
    bool setTrackChaosEq(int id, const chaoseq::Settings& settings);
    // False for a bad track or a type that is not a mixing plugin; values are sanitized.
    bool setTrackMixEffect(int id, std::string_view type, const mixfx::Settings& settings);
    // Not undoable either, like the instrument knobs of other DAWs. The settings are sanitised.
    bool setTrackHarmonium(int id, const harmonium::Settings& settings);
    bool setTrackDrumKit(int id, const drumkit::Settings& settings);   // the same way
    bool setTrackElectroDrums(int id, const electrodrums::Settings& settings);   // and again
    bool setTrackPiano(int id, const piano::Settings& settings);
    bool setTrackChords(int id, const chords::Settings& settings);
    bool setTrackSynth(int id, const synth::Settings& settings);
    bool setTrackBass(int id, const bass::Settings& settings);
    // An Acoustic or Nylon Guitar track's, a Chords track's chosen guitar's (false on the piano).
    bool setTrackAcousticGuitar(int id, const acousticguitar::Settings& settings);
    // A Chords track's guitar `instrument` (chords::InstrumentSteel / Nylon), chosen or not; any
    // instrument track keeps them (it may have been a Chords track, or become one).
    bool setTrackChordsGuitar(int id, int instrument, const acousticguitar::Settings& settings);
    bool setTrackStrings(int id, const strings::Settings& settings);
    // An instrument track plays another instrument: its type becomes `type` and the old type's
    // fixed pages give way to the new type's (where the first old one was); added effects,
    // clips and every other setting stay. Each instrument keeps its own settings, so changing
    // back brings them back. `name`, when not empty, becomes the track's name. One undo step.
    // False for a track that is not an instrument track or a type that is not an instrument.
    bool setTrackInstrument(int id, const std::string& type, const std::string& name = {});
    // Whether the next undo / redo changes a track's instrument: that track's id.
    std::optional<int> undoChangesInstrument() const;
    std::optional<int> redoChangesInstrument() const;
    // The same for a step that removed effects with their envelopes.
    std::optional<int> undoChangesEffects() const;
    std::optional<int> redoChangesEffects() const;
    // Loading a file: an Acoustic or Nylon Guitar's own settings, whatever the track plays now.
    bool storeTrackAcousticGuitar(int id, const acousticguitar::Settings& settings);
    // Insert effects. Not undoable by design (the user removes an effect by hand); undoing a
    // track removal still brings the track back with its effects.
    int addTrackEffect(int trackId, const std::string& type); // new effect id, or -1
    // Its envelopes go with it, as an undo step that brings both back. Without envelopes there is
    // no step.
    bool removeTrackEffect(int trackId, int effectId);
    // Every effect the user can remove is replaced by these types. Envelopes of an effect that is
    // on the new chain too stay; the others go like in removeTrackEffect.
    bool replaceAddedEffects(int trackId, const std::vector<std::string>& types);
    bool moveTrackEffect(int trackId, int effectId, int toIndex);
    // Replace the whole list (loading a file): types in order, each known, at most once, and
    // GuitarSuite only where the track type has it. A missing fixed effect (GuitarSuite on a
    // guitar) is put back at the front. False, and no change, if the list breaks a rule.
    bool setTrackEffects(int trackId, const std::vector<std::string>& types);
    int addAudioClip(int trackId, AudioClip clip);
    std::vector<int> addAudioClips(const std::vector<std::pair<int, AudioClip>>& clips);
    bool removeAudioClip(int trackId, int clipId);
    bool resizeAudioClip(int trackId, int clipId, std::int64_t lengthSamples);
    bool setClipBounds(int trackId, int clipId, std::int64_t start, std::int64_t length, std::int64_t offset);
    int splitAudioClip(int trackId, int clipId, std::int64_t position, std::int64_t sourceOffset);
    // Joins the last two undo steps into one when both are clip edits of the same one track
    // (two splits made by one command). False, and nothing changes, otherwise.
    bool joinLastClipEdits();
    bool canMergeAudioClips(int trackId, int first, int second, double sourceRate) const;
    bool mergeAudioClips(int trackId, int first, int second, double sourceRate);
    bool moveAudioClip(int trackId, int clipId, std::int64_t start);
    // continueEdit: fold this change into the previous undo step when that step was a gain
    // edit of the same clip (one fader drag = one undo step). Otherwise a new step is added.
    bool setClipGain(int trackId, int clipId, float gainDb, bool continueEdit = false);
    // A clip's own fades (restMap G8), in samples, each kept within the clip. continueEdit: part
    // of an ongoing handle drag on the same clip, so the whole drag is one undo step.
    bool setClipFades(int trackId, int clipId, std::int64_t fadeIn, std::int64_t fadeOut, bool continueEdit = false);
    // Replace a clip's pattern notes (origin-relative beats) as one undoable edit.
    // A linked clip's notes go to every clip linked to it, in the same undo step.
    bool setClipNotes(int trackId, int clipId, std::vector<MidiNote> notes);
    // Adds a linked copy of a clip at `start` (the clip and the copy share a link from then on);
    // the copy's id, or -1. One undo step.
    int duplicateLinked(int trackId, int clipId, std::int64_t start);
    // The clip keeps its notes but no longer follows the clips it was linked to. One undo step.
    bool unlinkClip(int trackId, int clipId);
    // Whether another clip shares the clip's link.
    bool isLinked(int clipId) const;
    // Volume envelope (restMap G6). Adding, moving and removing points and bypass are undoable;
    // showing the lane and drawing it over the clips are view state and are not. Showing an
    // envelope with no points adds a start point (sample 0, 0 dB) with no undo step; loading a
    // project does not.
    // addEnvelopePoint returns the new point's index, or -1 (see VolumeEnvelope::addPoint).
    // continueEdit: fold the move into the previous undo step when that step moved the same point
    // of the same track (one drag = one undo step).
    // parameter: which of the track's lines (its volume without one). Showing a parameter's line
    // for the first time creates it, starting where its control stands.
    int addEnvelopePoint(int trackId, std::int64_t position, double level, const automation::ParameterId& parameter = {});
    bool moveEnvelopePoint(int trackId, int index, std::int64_t position, double level, bool continueEdit = false,
                           const automation::ParameterId& parameter = {});
    bool removeEnvelopePoint(int trackId, int index, const automation::ParameterId& parameter = {});
    // The curve from a point to the next (restMap G6b); undoable. False for a bad track / index.
    bool setEnvelopePointShape(int trackId, int index, automation::CurveShape shape, const automation::ParameterId& parameter = {});
    bool setEnvelopeBypassed(int trackId, bool bypassed, const automation::ParameterId& parameter = {});
    bool setEnvelopeShown(int trackId, bool shown, const automation::ParameterId& parameter = {});
    bool setEnvelopeOverClips(int trackId, bool overClips, const automation::ParameterId& parameter = {});
    bool setTakeLanesShown(int trackId, bool shown);   // not an undo step
    struct ClipChange { int trackId; AudioClip clip; bool remove = false; int destinationTrackId = -1; };
    // withEffects: the clips' effects are part of the change, so undo and redo bring them back too.
    bool editClipGroup(const std::vector<ClipChange>& changes, bool withEffects = false);
    // Time selection edits (restMap G15): several tracks' clips and volume-envelope points
    // (the points and bypass; the view state stays) replaced as one undo step. A new clip
    // takes its id from takeClipId(). False, and no change, for an unknown or repeated track,
    // a repeated clip id or a clip with bad bounds.
    struct ParameterLine { automation::ParameterId id; automation::VolumeEnvelope line; };
    // parameters: the parameter lines the step replaces; one left out stays as it is.
    struct TrackContent {
        int trackId;
        std::vector<AudioClip> clips;
        automation::VolumeEnvelope envelope;
        std::vector<ParameterLine> parameters = {};
    };
    bool replaceTrackContent(std::vector<TrackContent> contents);
    int takeClipId() noexcept { return m_nextClipId++; }
    bool canUndo() const { return m_historyPosition > 0; }
    bool canRedo() const { return m_historyPosition < m_history.size(); }
    int undo();
    int redo();
    // When the next undo/redo adds or removes a whole track: which track and at what row.
    struct TrackChange { int trackId; std::size_t index; };
    std::optional<TrackChange> undoRestoresTrack() const;
    std::optional<TrackChange> redoRemovesTrack() const;
    void clearHistory() { m_history.clear(); m_historyPosition = 0; }
    // Markers and regions. editMarkers makes `after` the list as one undo step (false when it is
    // the same); setMarkers replaces it with no step (loading a file).
    const markers::List& markers() const noexcept { return m_markers; }
    bool editMarkers(markers::List after, const char* label);
    void setMarkers(markers::List list) { m_markers = std::move(list); }
    // The undo history's step names, oldest first (restMap G16). historyMark() of them are
    // done; the ones after it are undone. At most 100 steps are kept.
    std::vector<std::string> historyLabels() const;
    // How many steps were ever added: a counter that only grows (the history is capped, so its
    // size cannot tell). A caller compares it before and after to see whether a step was added.
    std::uint64_t stepCount() const noexcept { return m_stepCount; }
    std::size_t historySize() const noexcept { return m_history.size(); }
    // Renames the newest step while it is the current one, for an action made of several calls
    // (e.g. "Paste"). The label is kept as a pointer: pass a string literal. False otherwise.
    bool setLastStepLabel(const char* label) noexcept;
    // Several steps since `mark` (a history size taken before) become one step that added the
    // tracks `ids` (an import, restMap E2): undo removes them with their clips, redo puts them
    // back. False, and nothing changes, for no ids or a mark past the history.
    // The current place in the history (a new step drops the undone ones after it).
    std::size_t historyMark() const noexcept { return m_historyPosition; }
    bool foldIntoAddedTracks(std::size_t mark, const std::vector<int>& ids);
    // Whether the next undo / redo adds or removes several tracks at once (an import): views
    // then reload the whole list.
    bool undoChangesTracks() const;
    bool redoChangesTracks() const;

    const std::vector<std::unique_ptr<Track>>& tracks() const { return m_tracks; }
    double contentEndBeats() const noexcept;
    TempoMap& tempo() { return m_tempo; }
    const TempoMap& tempo() const { return m_tempo; }

    float masterVolume() const noexcept { return m_masterVolume; }
    bool setMasterVolume(float volume) noexcept;
    bool masterMuted() const noexcept { return m_masterMuted; }
    bool setMasterMuted(bool muted) noexcept;

private:
    struct TrackClipEdit { int trackId; std::vector<AudioClip> before, after; };
    // gainClipId: set when the step is a clip gain change, so a fader drag can extend it.
    // removedTrack: set when the step removed a whole track (kept here so undo can restore it).
    // movedPoint: set when the step moved one envelope point, so a drag can extend it.
    struct EnvelopeEdit { int trackId; automation::VolumeEnvelope before, after; int movedPoint = -1; automation::ParameterId parameter = {}; };
    struct ClipEdit {
        std::vector<TrackClipEdit> tracks;
        std::optional<EnvelopeEdit> envelope;
        std::vector<EnvelopeEdit> envelopes;   // several tracks' points with their clips (G15)
        std::vector<int> effectClipIds;   // clips whose effects this step changed
        int gainClipId = -1;
        int fadeClipId = -1;      // a fade handle drag (G8), extended like gainClipId
        std::optional<Track> removedTrack;
        std::size_t removedIndex = 0;
        // A folder removed: its tracks moved up to its own folder (track id, folder before, after).
        std::vector<std::array<int, 3>> refolded;
        // Tracks this step added (an import): their ids, and while undone their copies at
        // their rows so redo can put them back.
        std::vector<int> addedTrackIds;
        std::vector<std::pair<std::size_t, Track>> addedTracks;
        const char* label = "Edit";   // the step's name in the undo history (G16)
        std::optional<std::pair<markers::List, markers::List>> markerEdit;   // before, after
        struct InstrumentSide { std::string type, name; std::vector<TrackEffectSlot> effects; };
        struct InstrumentEdit { int trackId = 0; InstrumentSide before, after; };
        std::optional<InstrumentEdit> instrumentEdit;   // Change instrument
        // Effects that left the chain (their places in it) with their envelopes.
        struct EffectRemoval {
            int trackId = 0;
            std::vector<std::pair<std::size_t, TrackEffectSlot>> removed;
            std::vector<automation::ParameterEnvelope> envelopes;
        };
        std::optional<EffectRemoval> effectRemoval;
    };
    void pushHistory(ClipEdit edit);
    std::size_t indexOfTrack(int id) const;
    void rememberClipEdit(int trackId, std::vector<AudioClip> before, const char* label);
    void restoreClips(int trackId, std::vector<AudioClip> clips, const std::vector<int>& effectClipIds);
    void rememberEnvelopeEdit(int trackId, automation::VolumeEnvelope before, const char* label, int movedPoint = -1,
                              const automation::ParameterId& parameter = {});
    automation::VolumeEnvelope* envelopeLine(int trackId, const automation::ParameterId& parameter);
    void rememberRemovedEffects(int trackId, std::vector<std::pair<std::size_t, TrackEffectSlot>> removed);
    void restoreEnvelopeEdit(const EnvelopeEdit& edit, bool after);
    std::vector<ClipEdit> m_history;
    std::size_t m_historyPosition = 0;
    std::uint64_t m_stepCount = 0;
    std::vector<std::unique_ptr<Track>> m_tracks;
    Track m_master;
    markers::List m_markers;
    TempoMap m_tempo;
    float m_masterVolume = 1.0f;
    bool m_masterMuted = false;
    int m_nextId = 1;
    int m_nextEffectId = 1;
    int m_nextClipId = 1;
};
