#pragma once
#include <nlohmann/json.hpp>
#include <string>

class Project;

// Folder tracks in a saved list of tracks: a track in a folder has "parent", the folder's row
// in the list (rows, not ids: ids are new each time a file is loaded); a collapsed folder has
// "collapsed". The project file and the session file both use it.
namespace persistence::trackfoldersjson {

// Adds the entries to `tracks`, which has one object per track in the project's order.
void write(const Project& project, nlohmann::json& tracks);
// Reads them back into `project`, whose tracks were added in the same order. False (with
// `error`) for a parent that is not a folder above the track.
bool read(const nlohmann::json& tracks, Project& project, std::string& error);

} // namespace persistence::trackfoldersjson
