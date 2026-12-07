#include "common/persistence/sidechainjson.h"
#include "common/session/project.h"

namespace persistence::sidechainjson {

void write(const Project& project, nlohmann::json& tracks)
{
    const auto& list = project.tracks();
    for (std::size_t i = 0; i < list.size() && i < tracks.size(); ++i)
        for (const auto& [type, settings] : list[i]->mixEffects) {
            if (settings.keyTrack == 0) continue;
            for (std::size_t row = 0; row < list.size(); ++row)
                if (list[row]->id == settings.keyTrack) tracks[i]["mixEffects"][type]["keyRow"] = row;
        }
}

void read(const nlohmann::json& tracks, Project& project)
{
    const auto& list = project.tracks();
    for (std::size_t i = 0; i < list.size() && i < tracks.size(); ++i) {
        const auto& item = tracks[i];
        if (!item.is_object() || !item.contains("mixEffects") || !item["mixEffects"].is_object()) continue;
        for (const auto& [type, entry] : item["mixEffects"].items()) {
            if (!entry.is_object() || !entry.contains("keyRow") || !entry["keyRow"].is_number_unsigned()) continue;
            const auto row = entry["keyRow"].get<std::size_t>();
            if (row >= list.size() || row == i) continue;
            auto settings = list[i]->mixEffect(type);
            settings.keyTrack = list[row]->id;
            project.setTrackMixEffect(list[i]->id, type, settings);
        }
    }
}

} // namespace persistence::sidechainjson
