#pragma once
#include <nlohmann/json.hpp>

class Project;

// Sidechain keys in a saved list of tracks: a compressor or gate that listens to
// another track has "keyRow" in its entry under "mixEffects", that track's row in the list
// (rows, not ids: ids are new each time a file is loaded).
namespace persistence::sidechainjson {

// Adds the entries to `tracks`, which has one object per track in the project's order.
void write(const Project& project, nlohmann::json& tracks);
// Reads them back into `project`, whose tracks and effect settings were loaded in that order.
// A row that is not another track is left out (the effect listens to its own track).
void read(const nlohmann::json& tracks, Project& project);

} // namespace persistence::sidechainjson
