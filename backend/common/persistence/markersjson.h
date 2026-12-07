#pragma once
#include "common/session/markers.h"

#include <nlohmann/json.hpp>
#include <string>

// Markers and regions in a project file: {"markers": [{beat, name}], "regions": [{start, end,
// name}]}. Ids are not saved; they are given again on loading.
namespace persistence::markersjson {

nlohmann::json toJson(const markers::List& list);
// False, with a message, when the entry is not valid; an item the rules refuse is invalid too.
bool fromJson(const nlohmann::json& j, markers::List& list, std::string& error);

} // namespace persistence::markersjson
