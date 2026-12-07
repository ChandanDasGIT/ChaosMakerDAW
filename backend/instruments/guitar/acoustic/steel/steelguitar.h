#pragma once
#include "instruments/guitar/acoustic/common/acousticguitar.h"

#include <memory>

// The steel-string acoustic guitar (track type "Acoustic Guitar"): Meta Steel Guitar, E2 to C6,
// three strengths (soft, medium, hard) that differ more in tone than in level.
namespace steelguitar {

constexpr const char* TypeId = "steelguitar";              // the instrument and its FX page
constexpr const char* TrackType = "Acoustic Guitar";                  // the track type that plays it

const acousticguitar::Layout& layout() noexcept;
std::shared_ptr<acousticguitar::Library> library();
std::shared_ptr<AcousticGuitar> create();

} // namespace steelguitar
