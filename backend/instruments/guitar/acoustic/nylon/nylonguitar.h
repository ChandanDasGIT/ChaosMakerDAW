#pragma once
#include "instruments/guitar/acoustic/common/acousticguitar.h"

#include <memory>

// The nylon-string classical guitar (track type "Nylon Guitar"): Meta Nylon Guitar, E2 to B5,
// three takes by strength: fingerstyle, a light pick and a firm pick.
namespace nylonguitar {

constexpr const char* TypeId = "nylonguitar";              // the instrument and its FX page
constexpr const char* TrackType = "Nylon Guitar";                  // the track type that plays it

const acousticguitar::Layout& layout() noexcept;
std::shared_ptr<acousticguitar::Library> library();
std::shared_ptr<AcousticGuitar> create();

} // namespace nylonguitar
