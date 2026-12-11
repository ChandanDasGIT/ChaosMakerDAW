#include "acousticjson.h"
#include "common/persistence/jsonnumber.h"

#include <cmath>

namespace persistence::acousticjson {
namespace {

using nlohmann::json;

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

} // namespace

json toJson(const acousticguitar::Settings& s)
{
    return {{"volume", s.volumeDb}, {"brightness", s.brightness}, {"release", s.release}, {"dynamics", s.dynamics},
            {"bendRange", s.bendSemitones}, {"sustain", s.sustain}};
}

bool fromJson(const json& j, acousticguitar::Settings& settings, std::string& error)
{
    error = "Invalid acoustic guitar settings.";
    if (!j.is_object()) return false;
    acousticguitar::Settings r;
    if (!number(j, "volume", acousticguitar::MinVolumeDb, acousticguitar::MaxVolumeDb, r.volumeDb)
        || !number(j, "brightness", 0.0, 1.0, r.brightness) || !number(j, "release", 0.0, 1.0, r.release)
        || !number(j, "dynamics", 0.0, 1.0, r.dynamics))
        return false;
    if (j.contains("bendRange")) {                         // older files: the default
        if (!j["bendRange"].is_number_integer()) return false;
        const int range = persistence::jsonnumber::get<int>(j["bendRange"]).value_or(-1);
        if (range < 0 || range > acousticguitar::MaxBendSemitones) return false;
        r.bendSemitones = range;
    }
    if (j.contains("sustain")) {                           // older files: off
        if (!j["sustain"].is_boolean()) return false;
        r.sustain = j["sustain"].get<bool>();
    }
    settings = r;
    error.clear();
    return true;
}

} // namespace persistence::acousticjson
