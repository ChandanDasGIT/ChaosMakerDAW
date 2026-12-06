#pragma once

#include "instruments/strings/stringssettings.h"

#include <nlohmann/json.hpp>
#include <string>

// Strings settings in save files, written for Strings tracks:
//   {"volume": 0, "brightness": 1, "attack": 0, "release": 0.5, "dynamics": 0.5,
//    "articulation": "sustain", "modWheel": false, "keyswitches": true,
//    "sections": {"violins": {"on": true, "level": 0}, "violas": ..., "cellos": ..., "basses": ...,
//                 "soloViolin": {"on": false, "level": 0}}}
// Volume and levels in dB, the other numbers 0..1. A missing field keeps its default.
namespace persistence::stringsjson {

nlohmann::json toJson(const strings::Settings& settings);

// False, with a message and no change to settings, for anything malformed or out of range.
bool fromJson(const nlohmann::json& json, strings::Settings& settings, std::string& error);

} // namespace persistence::stringsjson
