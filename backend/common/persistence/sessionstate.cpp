#include "common/persistence/trackfoldersjson.h"
#include "common/persistence/sessionstate.h"

#include "common/recording/takerecorder.h"
#include "common/mixerpanel.h"
#include "trackList/tracklayout.h"

#include <nlohmann/json.hpp>

#include <climits>
#include <cmath>
#include <filesystem>

namespace persistence {

namespace {

using json = nlohmann::json;

double number(const json& o, const char* key, double fallback)
{
    const auto it = o.find(key);
    return it != o.end() && it->is_number() ? it->get<double>() : fallback;
}
int integer(const json& o, const char* key)
{
    const double v = number(o, key, 0.0);
    return v == std::floor(v) && std::abs(v) < INT_MAX ? int(v) : 0;
}
bool boolean(const json& o, const char* key, bool fallback = false)
{
    const auto it = o.find(key);
    return it != o.end() && it->is_boolean() ? it->get<bool>() : fallback;
}
std::string text(const json& o, const char* key)
{
    const auto it = o.find(key);
    return it != o.end() && it->is_string() ? it->get<std::string>() : std::string();
}
bool isNumber(const json& o, const char* key) { const auto it = o.find(key); return it != o.end() && it->is_number(); }
bool has(const json& o, const char* key) { return o.contains(key); }
std::optional<long long> wholeNumber(const json& o, const char* key)
{
    const auto s = text(o, key);
    if (s.empty()) return std::nullopt;
    try {
        std::size_t used = 0;
        const long long v = std::stoll(s, &used);
        return used == s.size() ? std::optional<long long>(v) : std::nullopt;
    } catch (...) { return std::nullopt; }
}

RestoredSession failed(std::string error)
{
    RestoredSession r;
    r.error = std::move(error);
    return r;
}

} // namespace

std::string sessionState(const Project& project, const TrackList::MediaPaths& mediaPaths)
{
    json tracks = json::array();
    for (const auto& track : project.tracks()) {
        json eq = json::array(), clips = json::array();
        for (float value : track->eqGainDb) eq.push_back(value);
        for (const auto& clip : track->audioClips)
            clips.push_back({{"path", clip.poolId}, {"hasAudio", mediaPaths.contains(clip.poolId)},
                             {"start", std::to_string(clip.start)}, {"length", std::to_string(clip.length)},
                             {"offset", std::to_string(clip.sourceOffset)}, {"gainDb", clip.gainDb},
                             {"effectsPrinted", clip.effectsPrinted}});
        json entry{{"name", track->name}, {"type", track->type}, {"instrument", track->kind == TrackKind::Instrument},
                   {"solo", track->solo}, {"muted", track->muted}, {"volume", track->volume}, {"pan", track->pan},
                   {"stripWidth", track->stripWidth}, {"rowHeight", track->rowHeight}, {"envelopeHeight", track->envelopeHeight},
                   {"input", track->inputPort}, {"recordDry", track->recordDry}, {"eq", eq}, {"clips", clips}};
        // No colour: the entry is left out, as the project file does (an empty one is not a colour).
        if (!track->colour.empty()) entry["colour"] = track->colour;
        tracks.push_back(std::move(entry));
    }
    trackfoldersjson::write(project, tracks);
    const auto& tempo = project.tempo();
    return json{{"version", 1}, {"tracks", tracks}, {"bpm", tempo.bpm()}, {"numerator", tempo.numerator()},
                {"denominator", tempo.denominator()}, {"sampleRate", tempo.sampleRate()}}.dump();
}

RestoredSession restoreSessionState(std::string_view text_, double rate)
{
    const json state = json::parse(text_, nullptr, false);
    if (!state.is_object()) return failed("Invalid session document.");
    const double bpm = number(state, "bpm", -1), oldRate = number(state, "sampleRate", -1);
    const int numerator = integer(state, "numerator"), denominator = integer(state, "denominator");
    if (integer(state, "version") != 1 || !state.contains("tracks") || !state["tracks"].is_array() || bpm < 0.01 || bpm > 10000
        || oldRate < 1000 || oldRate > 768000 || numerator <= 0 || denominator <= 0)
        return failed("Invalid session document.");
    RestoredSession r;
    auto& candidate = r.project;
    candidate.tempo().set(bpm, numerator, denominator, rate);
    const auto& tracks = state["tracks"];
    if (tracks.size() > 1024) return failed("Too many session tracks.");
    std::string missing;
    for (const auto& item : tracks) {
        if (!item.is_object()) return failed("Invalid session track.");
        auto& track = candidate.addTrack(text(item, "type") == FolderTrackType ? TrackKind::Folder
                                         : boolean(item, "instrument") ? TrackKind::Instrument : TrackKind::Audio,
                                         text(item, "name"), text(item, "type"));
        track.recordDry = boolean(item, "recordDry", track.type == "Audio");
        // An empty colour is a track without one (as a new track is).
        if (has(item, "colour")
            && (!item["colour"].is_string()
                || (!text(item, "colour").empty() && !candidate.setTrackColour(track.id, text(item, "colour")))))
            return failed("Invalid track colour.");
        track.solo = boolean(item, "solo");
        track.muted = boolean(item, "muted");
        track.volume = float(number(item, "volume", -1));
        track.pan = float(number(item, "pan", 0));                 // sessions before pan restore centred
        track.stripWidth = float(number(item, "stripWidth", Track{}.stripWidth));
        track.rowHeight = float(number(item, "rowHeight", Track{}.rowHeight));
        track.envelopeHeight = float(number(item, "envelopeHeight", Track{}.envelopeHeight));
        track.inputPort = text(item, "input");
        const json eq = has(item, "eq") && item["eq"].is_array() ? item["eq"] : json::array();
        if (track.volume < 0 || track.volume > 2 || (has(item, "pan") && !isNumber(item, "pan"))
            || !std::isfinite(track.pan) || track.pan < -1 || track.pan > 1
            || (has(item, "stripWidth") && !isNumber(item, "stripWidth"))
            || track.stripWidth < mixer::minStripWidth || track.stripWidth > mixer::maxStripWidth
            || (has(item, "rowHeight") && !isNumber(item, "rowHeight"))
            || (has(item, "envelopeHeight") && !isNumber(item, "envelopeHeight"))
            || track.rowHeight < trackheight::minTrack || track.rowHeight > trackheight::maxTrack
            || track.envelopeHeight < trackheight::minEnvelope || track.envelopeHeight > trackheight::maxEnvelope
            || eq.size() != 10 || !has(item, "clips") || !item["clips"].is_array())
            return failed("Invalid track controls.");
        for (int i = 0; i < 10; ++i) {
            const double gain = eq[std::size_t(i)].is_number() ? eq[std::size_t(i)].get<double>() : 1000.0;
            if (gain < -12 || gain > 12) return failed("Invalid track EQ.");
            track.eqGainDb[std::size_t(i)] = float(gain);
        }
        for (const auto& c : item["clips"]) {
            const json clipItem = c.is_object() ? c : json::object();
            AudioClip clip;
            const auto start = wholeNumber(clipItem, "start"), length = wholeNumber(clipItem, "length");
            const auto offset = wholeNumber(clipItem, "offset");
            if (!start || !length || !offset || *start < 0 || *length <= 0 || *offset < 0
                || double(*start) + double(*length) > double(INT64_MAX / 4) * std::min(1.0, oldRate / rate))
                return failed("Invalid clip timing.");
            clip.sourceOffset = *offset;
            clip.start = std::llround(double(*start) * rate / oldRate);
            clip.length = std::max<std::int64_t>(1, std::llround(double(*length) * rate / oldRate));
            const auto path = text(clipItem, "path");
            clip.poolId = path;
            clip.effectsPrinted = boolean(clipItem, "effectsPrinted", true);
            clip.gainDb = float(number(clipItem, "gainDb", 0));
            if (!std::isfinite(clip.gainDb) || clip.gainDb < -120 || clip.gainDb > 24) return failed("Invalid clip gain.");
            const bool hasAudio = boolean(clipItem, "hasAudio");
            if (hasAudio) r.mediaPaths.insert(path);
            if (hasAudio && !r.audio.contains(path)) {
                try { r.audio[path] = loadTakeWav(path); }
                catch (const std::exception&) {
                    missing += (missing.empty() ? "" : ", ") + std::filesystem::path(path).filename().string();
                }
            }
            if (candidate.addAudioClip(track.id, std::move(clip)) < 0) return failed("Invalid clip.");
        }
    }
    if (std::string error; !trackfoldersjson::read(tracks, candidate, error)) return failed(error);
    candidate.clearHistory();
    if (!missing.empty()) r.missing = "Missing audio (clips kept offline): " + missing;
    r.ok = true;
    return r;
}

} // namespace persistence
