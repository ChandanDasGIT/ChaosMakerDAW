#include "common/persistence/markersjson.h"
#include "common/persistence/jsonnumber.h"

namespace persistence::markersjson {

nlohmann::json toJson(const markers::List& list)
{
    auto marks = nlohmann::json::array(), regions = nlohmann::json::array();
    for (const auto& m : list.markers) marks.push_back({{"beat", m.beat}, {"name", m.name}});
    for (const auto& r : list.regions) regions.push_back({{"start", r.startBeat}, {"end", r.endBeat}, {"name", r.name}});
    return {{"markers", std::move(marks)}, {"regions", std::move(regions)},
            {"markerNumber", list.markerNumber}, {"regionNumber", list.regionNumber}};
}

bool fromJson(const nlohmann::json& j, markers::List& list, std::string& error)
{
    const auto fail = [&] { error = "Invalid markers."; return false; };
    if (!j.is_object()) return fail();
    markers::List read;
    const auto items = [&](const char* key) { return j.contains(key) ? j[key] : nlohmann::json::array(); };
    const auto named = [](const nlohmann::json& item) { return item.contains("name") && item["name"].is_string(); };
    for (const auto& m : items("markers")) {
        if (!m.is_object() || !m.contains("beat") || !m["beat"].is_number() || !named(m)) return fail();
        const auto id = markers::addMarker(read, m["beat"].get<double>());
        if (!id || !markers::rename(read, *id, m["name"].get<std::string>())) return fail();
    }
    for (const auto& r : items("regions")) {
        if (!r.is_object() || !r.contains("start") || !r["start"].is_number() || !r.contains("end") || !r["end"].is_number() || !named(r))
            return fail();
        const auto id = markers::addRegion(read, r["start"].get<double>(), r["end"].get<double>());
        if (!id || !markers::rename(read, *id, r["name"].get<std::string>())) return fail();
    }
    if (!items("markers").is_array() || !items("regions").is_array()) return fail();
    for (const auto& [key, number] : {std::pair{"markerNumber", &read.markerNumber}, {"regionNumber", &read.regionNumber}})
        if (j.contains(key)) {
            const auto value = j[key].is_number_integer() ? jsonnumber::get<int>(j[key]) : std::nullopt;
            if (!value || *value < 1) return fail();
            *number = std::max(*number, *value);
        }
    list = std::move(read);
    error.clear();
    return true;
}

} // namespace persistence::markersjson
