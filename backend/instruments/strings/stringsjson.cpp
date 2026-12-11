#include "instruments/strings/stringsjson.h"
#include "common/persistence/jsonnumber.h"

#include <cmath>

namespace persistence::stringsjson {
namespace {

using nlohmann::json;

constexpr const char* SectionKeys[strings::SectionCount] = {"violins", "violas", "cellos", "basses", "soloViolin"};
constexpr const char* ArticulationKeys[strings::ArticulationCount] = {"sustain", "spiccato", "pizzicato", "tremolo"};

// Optional number: absent keeps `out`; present must be finite and in range.
bool number(const json& object, const char* key, double min, double max, double& out)
{
    if (!object.contains(key)) return true;
    if (!object[key].is_number()) return false;
    const double value = object[key].get<double>();
    if (!std::isfinite(value) || value < min || value > max) return false;
    out = value;
    return true;
}

bool flag(const json& object, const char* key, bool& out)
{
    if (!object.contains(key)) return true;
    if (!object[key].is_boolean()) return false;
    out = object[key].get<bool>();
    return true;
}

} // namespace

json toJson(const strings::Settings& s)
{
    json sections = json::object();
    for (int i = 0; i < strings::SectionCount; ++i)
        sections[SectionKeys[i]] = {{"on", s.sections[std::size_t(i)].on}, {"level", s.sections[std::size_t(i)].levelDb}};
    const int a = s.articulation >= 0 && s.articulation < strings::ArticulationCount ? s.articulation : 0;
    return {{"volume", s.volumeDb}, {"brightness", s.brightness}, {"attack", s.attack}, {"release", s.release},
            {"dynamics", s.dynamics}, {"articulation", ArticulationKeys[a]}, {"modWheel", s.modWheel},
            {"keyswitches", s.keyswitches}, {"sustain", s.sustain}, {"sustainTime", s.sustainSeconds},
            {"bendRange", s.bendSemitones},
            {"sections", std::move(sections)}};
}

bool fromJson(const json& j, strings::Settings& settings, std::string& error)
{
    error = "Invalid strings settings.";
    if (!j.is_object()) return false;
    strings::Settings r;
    if (!number(j, "volume", strings::MinVolumeDb, strings::MaxVolumeDb, r.volumeDb)
        || !number(j, "brightness", 0.0, 1.0, r.brightness) || !number(j, "attack", 0.0, 1.0, r.attack)
        || !number(j, "release", 0.0, 1.0, r.release) || !number(j, "dynamics", 0.0, 1.0, r.dynamics)
        || !flag(j, "modWheel", r.modWheel) || !flag(j, "keyswitches", r.keyswitches)
        || !flag(j, "sustain", r.sustain)          // older files: off
        || !number(j, "sustainTime", strings::MinSustainSeconds, strings::MaxSustainSeconds, r.sustainSeconds))
        return false;
    if (j.contains("bendRange")) {                         // older files: the default
        if (!j["bendRange"].is_number_integer()) return false;
        const int range = persistence::jsonnumber::get<int>(j["bendRange"]).value_or(-1);
        if (range < 0 || range > strings::MaxBendSemitones) return false;
        r.bendSemitones = range;
    }
    if (j.contains("articulation")) {
        if (!j["articulation"].is_string()) return false;
        const auto name = j["articulation"].get<std::string>();
        int found = -1;
        for (int a = 0; a < strings::ArticulationCount; ++a)
            if (name == ArticulationKeys[a]) found = a;
        if (found < 0) return false;
        r.articulation = found;
    }
    if (j.contains("sections")) {
        const auto& sections = j["sections"];
        if (!sections.is_object()) return false;
        for (int i = 0; i < strings::SectionCount; ++i) {
            if (!sections.contains(SectionKeys[i])) continue;
            const auto& section = sections[SectionKeys[i]];
            auto& out = r.sections[std::size_t(i)];
            if (!section.is_object() || !flag(section, "on", out.on)
                || !number(section, "level", strings::MinSectionDb, strings::MaxSectionDb, out.levelDb))
                return false;
        }
    }
    settings = r;
    error.clear();
    return true;
}

} // namespace persistence::stringsjson
