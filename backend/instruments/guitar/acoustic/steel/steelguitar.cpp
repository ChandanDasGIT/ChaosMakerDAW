#include "instruments/guitar/acoustic/steel/steelguitar.h"

namespace steelguitar {

const acousticguitar::Layout& layout() noexcept
{
    // The velocity splits are the library's own map's (1-48, 49-96, 97-127).
    static const acousticguitar::Layout steel{"AcousticGuitar/MetaSteelGuitar", "Meta Steel Guitar", "INSGuitarSteel",
                                              {"Vel01", "Vel02", "Vel03"}, {48, 96, 127}};
    return steel;
}

std::shared_ptr<acousticguitar::Library> library()
{
    return acousticguitar::Library::shared(layout());
}

std::shared_ptr<AcousticGuitar> create()
{
    return std::make_shared<AcousticGuitar>(TypeId, library());
}

} // namespace steelguitar
