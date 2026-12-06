#include "guitardefinition.h"

#include <array>

std::span<const InstrumentDefinition> guitardefinition::variants() noexcept
{
    // The acoustic guitars: their own sampled instrument's page first, then GuitarSuite for the
    // live input. ("Acoustic Guitar" is the steel-string one: the type saved projects know.)
    static constexpr std::array<InstrumentDefinition, 3> definitions{{
        {"Acoustic Guitar", "Acoustic Guitar", true, true, "steelguitar", "Guitar", "Acoustic", "guitarsuite", false, "Steel"},
        {"Nylon Guitar", "Nylon Guitar", true, true, "nylonguitar", "Guitar", "Acoustic", "guitarsuite", false, "Nylon"},
        {"Electric Guitar", "Electric Guitar", true, true, "guitarsuite", "Guitar", "Electric"}
    }};
    return definitions;
}
