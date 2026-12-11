#include "chordsjson.h"
#include "common/persistence/jsonnumber.h"

namespace persistence::chordsjson {

using nlohmann::json;

json toJson(const chords::Settings& s)
{
    json names = json::array();
    for (const auto& n : s.chords) names.push_back(n);
    return {{"chords", std::move(names)}, {"autoplay", s.autoplay}, {"variation", s.variation},
            {"dynamics", s.dynamics == chords::DynamicsTopNote ? "top" : s.dynamics == chords::DynamicsMeter ? "accents" : "even"}, {"bassWithChords", s.bassWithChords},
            {"key", s.key.tonic}, {"minor", s.key.minor},
            {"instrument", s.instrument == chords::InstrumentSteel ? "steel" : s.instrument == chords::InstrumentNylon ? "nylon" : "piano"},
            {"guitarAutoplay", s.guitarAutoplay}, {"guitarVariation", s.guitarVariation},
            {"clickVelocity", s.fixedClickVelocity ? "fixed" : "height"}};
}

bool fromJson(const json& j, chords::Settings& settings, std::string& error)
{
    error = "Invalid Chords settings.";
    if (!j.is_object()) return false;
    chords::Settings r;
    if (j.contains("chords")) {
        const auto& names = j["chords"];
        if (!names.is_array() || names.size() != r.chords.size()) return false;
        for (std::size_t i = 0; i < r.chords.size(); ++i) {
            if (!names[i].is_string()) return false;
            const auto text = names[i].get<std::string>();
            if (text.size() > 32) return false;
            if (!text.empty() && !chords::parse(text)) return false;
            r.chords[i] = text;
        }
    }
    if (j.contains("autoplay")) {
        if (!j["autoplay"].is_number_integer()) return false;
        r.autoplay = persistence::jsonnumber::get<int>(j["autoplay"]).value_or(-1);
        if (r.autoplay < 0 || r.autoplay >= chords::AutoplayModes) return false;
    }
    if (j.contains("variation")) {                        // older projects: the style's first one
        if (!j["variation"].is_number_integer()) return false;
        r.variation = persistence::jsonnumber::get<int>(j["variation"]).value_or(-1);
        if (r.variation < 0 || r.variation >= chords::Variations) return false;
    }
    if (j.contains("dynamics")) {                         // older projects have neither: the defaults
        if (!j["dynamics"].is_string()) return false;
        const auto d = j["dynamics"].get<std::string>();
        if (d != "even" && d != "top" && d != "accents") return false;
        r.dynamics = d == "top" ? chords::DynamicsTopNote : d == "accents" ? chords::DynamicsMeter : chords::DynamicsEven;
    }
    if (j.contains("bassWithChords")) {
        if (!j["bassWithChords"].is_boolean()) return false;
        r.bassWithChords = j["bassWithChords"].get<bool>();
    }
    if (j.contains("key")) {
        if (!j["key"].is_number_integer()) return false;
        r.key.tonic = persistence::jsonnumber::get<int>(j["key"]).value_or(-1);
        if (r.key.tonic < 0 || r.key.tonic > 11) return false;
    }
    if (j.contains("minor")) {
        if (!j["minor"].is_boolean()) return false;
        r.key.minor = j["minor"].get<bool>();
    }
    // Older projects have none of these: the piano, the guitars' strum, loudness by click height.
    if (j.contains("instrument")) {
        if (!j["instrument"].is_string()) return false;
        const auto i = j["instrument"].get<std::string>();
        if (i != "piano" && i != "steel" && i != "nylon") return false;
        r.instrument = i == "steel" ? chords::InstrumentSteel : i == "nylon" ? chords::InstrumentNylon : chords::InstrumentPiano;
    }
    if (j.contains("guitarAutoplay")) {
        if (!j["guitarAutoplay"].is_number_integer()) return false;
        r.guitarAutoplay = persistence::jsonnumber::get<int>(j["guitarAutoplay"]).value_or(-1);
        if (r.guitarAutoplay < 0 || r.guitarAutoplay >= chords::GuitarModes) return false;
    }
    if (j.contains("guitarVariation")) {
        if (!j["guitarVariation"].is_number_integer()) return false;
        r.guitarVariation = persistence::jsonnumber::get<int>(j["guitarVariation"]).value_or(-1);
        if (r.guitarVariation < 0 || r.guitarVariation >= chords::Variations) return false;
    }
    if (j.contains("clickVelocity")) {
        if (!j["clickVelocity"].is_string()) return false;
        const auto c = j["clickVelocity"].get<std::string>();
        if (c != "fixed" && c != "height") return false;
        r.fixedClickVelocity = c == "fixed";
    }
    settings = chords::sanitize(r);
    error.clear();
    return true;
}

} // namespace persistence::chordsjson
