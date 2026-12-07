#include "instruments/chords/chordspage.h"

#include "common/session/tracklist.h"
#include "instruments/chords/chordrender.h"
#include "instruments/chords/chordsinstrument.h"
#include "instruments/chords/chordvoicer.h"
#include "instruments/chords/guitarpattern.h"
#include "instruments/chords/guitarvoicer.h"
#include "instruments/chords/rhythmpattern.h"

#include <algorithm>
#include <cctype>
#include <span>

namespace chords::page {

namespace {

std::string str(std::string_view v) { return std::string(v); }

int modes(const Settings& s) noexcept { return isGuitar(s) ? GuitarModes : AutoplayModes; }
std::string styleName(const Settings& s, int mode) { return str(isGuitar(s) ? guitarAutoplayName(mode) : autoplayName(mode)); }
std::string styleText(const Settings& s, int mode)
{
    return str(isGuitar(s) ? guitarAutoplayDescription(mode) : autoplayDescription(mode));
}
std::string variationTitle(const Settings& s, int mode, int v)
{
    return str(isGuitar(s) ? guitarVariationName(mode, v) : variationName(mode, v));
}
std::string variationText(const Settings& s, int mode, int v)
{
    return str(isGuitar(s) ? guitarVariationDescription(mode, v) : variationDescription(mode, v));
}

int entryIndex(int mode, int v) noexcept { return mode == AutoplayOff ? 0 : 1 + (mode - 1) * Variations + v; }

Settings withStyle(Settings s, int mode, int v) noexcept
{
    (isGuitar(s) ? s.guitarAutoplay : s.autoplay) = mode;
    (isGuitar(s) ? s.guitarVariation : s.variation) = v;
    return s;
}

std::optional<Settings> changed(const Settings& before, const Settings& after)
{
    return after == before ? std::nullopt : std::optional<Settings>(after);
}

bool validStrip(int strip) noexcept { return strip >= 0 && strip < ChordPlayer::Strips; }
std::size_t slot(int strip, bool bass) noexcept { return std::size_t(strip + (bass ? ChordPlayer::Strips : 0)); }

std::string pitchName(int note) { return noteName(note % 12, false) + std::to_string(note / 12 - 1); }

// The strips filled with progression `index` in `key`; nothing if there is none.
std::optional<Settings> filled(Settings s, int index, const Key& key)
{
    const auto list = progressions();
    if (index < 0 || index >= int(list.size())) return std::nullopt;
    const auto chordsIn = progressionChords(list[std::size_t(index)], key);
    if (chordsIn.size() != s.chords.size()) return std::nullopt;
    s.key = key;
    for (std::size_t i = 0; i < s.chords.size(); ++i) s.chords[i] = chordsIn[i].name;
    return s;
}

} // namespace

bool isGuitar(const Settings& s) noexcept { return s.instrument != InstrumentPiano; }
int autoplay(const Settings& s) noexcept { return isGuitar(s) ? s.guitarAutoplay : s.autoplay; }
int variation(const Settings& s) noexcept { return isGuitar(s) ? s.guitarVariation : s.variation; }

std::vector<std::string> instrumentNames() { return {"Piano", "Steel guitar", "Nylon guitar"}; }

std::vector<std::string> tonicNames()
{
    std::vector<std::string> out;
    for (int pc = 0; pc < 12; ++pc) out.push_back(tonicLabel(pc));
    return out;
}

std::vector<Entry> autoplayEntries(const Settings& s)
{
    const auto off = styleName(s, AutoplayOff);
    std::vector<Entry> out{{0, AutoplayOff, 0, off, off, off, styleText(s, AutoplayOff)}};
    for (int mode = 1; mode < modes(s); ++mode)
        for (int v = 0; v < Variations; ++v) {
            const auto style = styleName(s, mode), name = variationTitle(s, mode, v);
            out.push_back({entryIndex(mode, v), mode, v, style, name, style + " · " + name, variationText(s, mode, v)});
        }
    return out;
}

std::vector<Style> autoplayStyles(const Settings& s)
{
    std::vector<Style> out;
    for (int mode = 1; mode < modes(s); ++mode) {
        Style style{mode, styleName(s, mode), {}};
        for (int v = 0; v < Variations; ++v)
            style.variations.push_back({entryIndex(mode, v), mode, v, style.title, variationTitle(s, mode, v), {}, variationText(s, mode, v)});
        out.push_back(std::move(style));
    }
    return out;
}

int autoplayChoice(const Settings& s) noexcept { return entryIndex(autoplay(s), variation(s)); }

std::optional<Settings> withAutoplay(const Settings& s, int mode)
{
    if (mode < 0 || mode >= modes(s) || mode == autoplay(s)) return std::nullopt;
    return withStyle(s, mode, 0);
}

std::optional<Settings> withAutoplayChoice(const Settings& s, int index)
{
    if (index < 0 || index >= entryIndex(modes(s), 0) || index == autoplayChoice(s)) return std::nullopt;
    if (index == 0) return withStyle(s, AutoplayOff, 0);
    return withStyle(s, 1 + (index - 1) / Variations, (index - 1) % Variations);
}

std::optional<Settings> withInstrument(const Settings& s, int instrument)
{
    if (instrument < 0 || instrument >= Instruments) return std::nullopt;
    auto next = s;
    next.instrument = instrument;
    return changed(s, next);
}

std::optional<Settings> withDynamics(const Settings& s, int dynamics)
{
    if (dynamics < 0 || dynamics >= DynamicsModes) return std::nullopt;
    auto next = s;
    next.dynamics = dynamics;
    return changed(s, next);
}

std::optional<Settings> withBassWithChords(const Settings& s, bool on)
{
    auto next = s;
    next.bassWithChords = on;
    return changed(s, next);
}

std::optional<Settings> withFixedClickVelocity(const Settings& s, bool fixed)
{
    auto next = s;
    next.fixedClickVelocity = fixed;
    return changed(s, next);
}

std::vector<std::vector<std::string>> zoneLabels(const Settings& s)
{
    std::vector<std::vector<std::string>> out;
    for (const auto& text : s.chords) {
        std::vector<std::string> zones;
        const auto chord = parse(text);
        const auto tones = chord ? chordTones(*chord) : std::vector<int>{};
        for (int zone = 0; zone < 3 && !tones.empty(); ++zone) {
            if (isGuitar(s)) {
                zones.emplace_back();
                continue;
            }
            const auto range = zoneRange(zone, tones.front());
            zones.push_back(pitchName(range.low) + "–" + pitchName(range.high));
        }
        out.push_back(std::move(zones));
    }
    return out;
}

ShapeDiagram diagramOf(const guitar::Shape& shape)
{
    ShapeDiagram d;
    if (!shape.valid()) return d;
    d.tab = guitar::tab(shape);
    int lowest = 99, highest = 0;
    for (int f : shape.frets)
        if (f > 0) { lowest = std::min(lowest, f); highest = std::max(highest, f); }
    // Open position when every fretted note fits under the nut's rows, else from the lowest fret.
    d.firstFret = highest <= DiagramRows ? 1 : lowest;
    d.nut = d.firstFret == 1;
    if (!d.nut) d.fretLabel = std::to_string(d.firstFret) + "fr";
    for (int i = 0; i < guitar::Strings; ++i) {
        const int f = shape.frets[std::size_t(i)];
        d.marks[std::size_t(i)] = f <= 0 ? f : f - d.firstFret + 1;
    }
    // A barre: the lowest fret held on two strings or more with nothing lower, open or unplayed
    // between them, where the fingers cannot do without one: more than four notes fretted, or
    // higher frets between its ends (F 133211, Bm x24432; not Em 022000 or A x02220).
    if (lowest < 99) {
        int from = -1, to = -1, fretted = 0;
        for (int i = 0; i < guitar::Strings; ++i) {
            const int f = shape.frets[std::size_t(i)];
            if (f > 0) ++fretted;
            if (f == lowest) { if (from < 0) from = i; to = i; }
        }
        bool flat = to > from, higherBetween = false;
        for (int i = from; flat && i <= to; ++i) {
            flat = shape.frets[std::size_t(i)] >= lowest;
            higherBetween = higherBetween || shape.frets[std::size_t(i)] > lowest;
        }
        if (flat && (fretted > 4 || higherBetween)) {
            d.barreRow = lowest - d.firstFret + 1;
            d.barreFrom = from;
            d.barreTo = to;
        }
    }
    return d;
}

std::vector<std::vector<ShapeDiagram>> zoneDiagrams(const Settings& s, int activeStrip, bool activeBass, int activeZone,
                                                    const guitar::Shape& playing)
{
    std::vector<std::vector<ShapeDiagram>> out;
    int strip = 0;
    for (const auto& text : s.chords) {
        std::vector<ShapeDiagram> zones;
        const auto chord = isGuitar(s) ? parse(text) : std::nullopt;
        const auto tones = chord ? chordTones(*chord) : std::vector<int>{};
        for (int zone = 0; zone < 3 && !tones.empty(); ++zone) {
            const bool sounding = strip == activeStrip && !activeBass && zone == activeZone && playing.valid();
            const std::span<const int> four(tones.data(), std::min<std::size_t>(tones.size(), 4));
            zones.push_back(diagramOf(sounding ? playing : guitar::shapeFor(four, chord->bassClass(), zone, {})));
        }
        out.push_back(std::move(zones));
        ++strip;
    }
    return out;
}

std::vector<ProgressionItem> progressionList(const Settings& s)
{
    std::vector<ProgressionItem> out;
    int index = 0;
    for (const auto& p : progressions()) out.push_back({index++, str(p.name(s.key.minor)), str(p.description)});
    return out;
}

int currentProgression(const Settings& s) { return matchProgression(s.chords, s.key); }

ChordMenu chordMenu(const Settings& s, int strip)
{
    ChordMenu menu;
    if (!validStrip(strip)) return menu;
    const std::string& current = s.chords[std::size_t(strip)];
    const auto chord = current.empty() ? std::nullopt : parse(current);
    const bool flats = usesFlats(s.key);
    const auto labels = degreeLabels(s.key);
    menu.keyTitle = keyName(s.key) + " chords";
    for (int degree = 1; degree <= 7; ++degree)
        for (const bool seventh : {false, true}) {
            const auto c = degreeChord(s.key, degree, seventh);
            if (!c) continue;
            ChordMenuItem item{labels[std::size_t(degree - 1)] + "   " + c->name, c->name,
                               "Degree " + labels[std::size_t(degree - 1)] + " of " + keyName(s.key), c->name == current};
            (seventh ? menu.sevenths : menu.keyChords).push_back(std::move(item));
        }
    for (int pc = 0; pc < 12; ++pc) {
        ChordMenuRoot root{tonicLabel(pc), chord && chord->root == pc, {}};
        for (const auto& type : chordTypes()) {
            const auto c = parse(noteName(pc, flats) + std::string(type.suffix));
            if (!c) continue;
            root.chords.push_back({c->name, c->name, std::string(type.name), chord && c->root == chord->root
                                                                                   && c->intervals == chord->intervals && chord->bass < 0});
        }
        menu.roots.push_back(std::move(root));
    }
    for (const auto& item : menu.sevenths) menu.seventhsChecked = menu.seventhsChecked || item.checked;
    for (const auto& root : menu.roots)
        for (const auto& item : root.chords) menu.rootsChecked = menu.rootsChecked || item.checked;
    if (chord) {
        menu.canClear = true;
        const std::string plain = current.substr(0, current.find('/'));
        menu.basses.push_back({"Root (no slash)", plain, "Play " + plain + " over its own root", chord->bass < 0});
        for (int pc = 0; pc < 12; ++pc) {
            if (pc == chord->root) continue;
            const auto c = parse(plain + "/" + noteName(pc, flats));
            if (!c) continue;
            menu.basses.push_back({"Bass " + noteName(pc, flats), c->name, "Play " + c->name, chord->bass == pc});
        }
    } else {
        menu.basses.push_back({"Pick a chord first", "", "", false, false});
    }
    return menu;
}

ChordEdit withChord(const Settings& s, int strip, std::string_view text)
{
    if (!validStrip(strip)) return {};
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
    auto next = s;
    if (text.empty()) {
        next.chords[std::size_t(strip)].clear();
    } else {
        const auto chord = parse(text);
        if (!chord) return {std::nullopt, "\"" + std::string(text) + "\" is not a chord this page knows (try C, Am7, G/B, F#m7b5, Dsus4)."};
        next.chords[std::size_t(strip)] = chord->name;
    }
    return {next, {}};
}

std::optional<Settings> withKey(const Settings& s, int tonic, bool minor)
{
    const Key key{((tonic % 12) + 12) % 12, minor};
    if (key == s.key) return std::nullopt;
    if (auto next = filled(s, std::max(currentProgression(s), 0), key)) return next;
    auto next = s;
    next.key = key;
    return next;
}

std::optional<Settings> withProgression(const Settings& s, int index) { return filled(s, index, s.key); }

int keyOf(int strip, bool bass) noexcept
{
    return validStrip(strip) ? (bass ? ChordPlayer::BassKeys : ChordPlayer::ChordKeys)[std::size_t(strip)] : -1;
}

ChordPlayer::KeyMapping keyMapping(std::string_view stored) noexcept
{
    return stored == "zonekeys" ? ChordPlayer::KeyMapping::ZoneKeys : ChordPlayer::KeyMapping::Octaves;
}

std::vector<LiveNote> Presses::press(int strip, bool bass, int velocity, int zone, ChordPlayer::KeyMapping mapping)
{
    if (!validStrip(strip)) return {};
    m_whole = -1;
    const auto trigger = ChordPlayer::triggerNotes(strip, bass, zone, mapping);
    std::vector<LiveNote> out;
    auto& down = m_down[slot(strip, bass)];
    if (down >= 0) out.push_back({down, 0});
    down = trigger.stripKey;
    velocity = std::clamp(velocity, 1, 127);
    for (int i = 0; i < trigger.count; ++i) {
        const int key = trigger.keys[std::size_t(i)];
        out.push_back({key, velocity});
        if (key != trigger.stripKey) out.push_back({key, 0});   // a zone key: a short note
    }
    return out;
}

std::vector<LiveNote> Presses::release(int strip, bool bass)
{
    if (!validStrip(strip)) return {};
    auto& down = m_down[slot(strip, bass)];
    if (down < 0) return {};
    const int key = down;
    down = -1;
    return {{key, 0}};
}

std::vector<LiveNote> Presses::releaseAll()
{
    std::vector<LiveNote> out;
    for (auto& down : m_down)
        if (down >= 0) { out.push_back({down, 0}); down = -1; }
    return out;
}

std::vector<LiveNote> Presses::pressWhole(int strip, int velocity, ChordPlayer::KeyMapping mapping)
{
    auto out = press(strip, false, velocity, ChordPlayer::Middle, mapping);
    if (validStrip(strip)) m_whole = strip;
    return out;
}

bool Presses::follow(const Processor* instrument)
{
    int strip = -1;
    bool bass = false;
    int zone = ChordPlayer::Middle;
    guitar::Shape shape{};
    if (const auto* chordsInstrument = dynamic_cast<const ChordsInstrument*>(instrument)) {
        const auto& player = chordsInstrument->player();
        strip = player.activeStrip();
        bass = strip >= 0 && player.activeBass();
        zone = player.activeZone();
        shape = player.playingShape();
    }
    if (strip == m_strip && bass == m_bass && zone == m_zone && shape == m_shape) return false;
    if (m_whole >= 0 && m_strip == m_whole && (strip != m_whole || bass || zone != ChordPlayer::Middle)) m_whole = -1;
    m_strip = strip;
    m_bass = bass;
    m_zone = zone;
    m_shape = shape;
    return true;
}

PianoClip pianoClip(const TrackList* list, const Settings& s, bool chordsTrack, int trackId, int clipId)
{
    if (!list || !chordsTrack) return {{}, 0.0, 0.0, "Pick a Chords track first."};
    const auto& tracks = *list;
    const auto* clip = tracks.findClip(trackId, clipId);
    if (!clip || !tracks.isPatternClip(*clip)) return {{}, 0.0, 0.0, "Select a Chords clip on this track first."};
    PianoClip out;
    out.start = tracks.clipStartBeat(trackId, clipId);
    out.length = tracks.clipLengthBeats(trackId, clipId);
    const auto section = tracks.meterAtClip(trackId, clipId);
    out.notes = renderClip(s, tracks.clipNotes(trackId, clipId), out.start, out.length,
                           section.bpm, section.numerator, section.denominator);
    if (out.notes.empty()) out.error = "The clip plays no chords (no strip presses in it).";
    return out;
}

std::string keyLabel(const Settings& s, int key)
{
    switch (ChordPlayer::zoneOfKey(key)) {
    case ChordPlayer::Low: return "Zone low";
    case ChordPlayer::Middle: return "Zone middle";
    case ChordPlayer::High: return "Zone high";
    default: break;
    }
    bool bass = false;
    int zone = -1;
    const int strip = ChordPlayer::stripOfKey(key, bass, zone);
    if (strip < 0 || std::size_t(strip) >= s.chords.size()) return {};
    std::string label = (bass ? "Bass " : "") + std::to_string(strip + 1);
    if (zone == ChordPlayer::Low) label += " low";
    if (zone == ChordPlayer::High) label += " high";
    const auto& chord = s.chords[std::size_t(strip)];
    return chord.empty() ? label : label + " \u00b7 " + chord;
}

} // namespace chords::page
