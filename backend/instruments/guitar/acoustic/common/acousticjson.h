#pragma once

#include "instruments/guitar/acoustic/common/acousticsettings.h"

#include <nlohmann/json.hpp>
#include <string>

// Acoustic guitar settings in save files, written for Acoustic Guitar (steel) and Nylon Guitar tracks:
//   {"volume": 0, "brightness": 1, "release": 0.5, "dynamics": 0.5}
// Volume in dB, the rest 0..1. A missing field keeps its default.
namespace persistence::acousticjson {

nlohmann::json toJson(const acousticguitar::Settings& settings);

// False, with a message and no change to settings, for anything malformed or out of range.
bool fromJson(const nlohmann::json& json, acousticguitar::Settings& settings, std::string& error);

} // namespace persistence::acousticjson
