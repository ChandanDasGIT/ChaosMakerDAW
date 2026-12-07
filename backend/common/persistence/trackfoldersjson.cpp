#include "common/persistence/trackfoldersjson.h"
#include "common/session/project.h"

namespace persistence::trackfoldersjson {

void write(const Project& project, nlohmann::json& tracks)
{
    const auto& list = project.tracks();
    const auto nest = project.nesting();
    for (std::size_t i = 0; i < list.size() && i < tracks.size(); ++i) {
        if (nest[i].parentId != 0)
            for (std::size_t row = 0; row < i; ++row)
                if (list[row]->id == nest[i].parentId) tracks[i]["parent"] = row;
        if (list[i]->isFolder() && list[i]->collapsed) tracks[i]["collapsed"] = true;
    }
}

bool read(const nlohmann::json& tracks, Project& project, std::string& error)
{
    const auto& list = project.tracks();
    for (std::size_t i = 0; i < list.size() && i < tracks.size(); ++i) {
        const auto& item = tracks[i];
        if (!item.is_object()) continue;
        if (item.contains("parent")) {
            const auto& parent = item["parent"];
            if (!parent.is_number_unsigned() || parent.get<std::size_t>() >= i || !list[parent.get<std::size_t>()]->isFolder()) {
                error = "Invalid track folder.";
                return false;
            }
            list[i]->folderId = list[parent.get<std::size_t>()]->id;
        }
        if (item.contains("collapsed")) {
            if (!item["collapsed"].is_boolean()) { error = "Invalid track folder."; return false; }
            list[i]->collapsed = list[i]->isFolder() && item["collapsed"].get<bool>();
        }
    }
    return true;
}

} // namespace persistence::trackfoldersjson
