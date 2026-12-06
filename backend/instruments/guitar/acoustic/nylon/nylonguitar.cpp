#include "instruments/guitar/acoustic/nylon/nylonguitar.h"

namespace nylonguitar {

const acousticguitar::Layout& layout() noexcept
{
    // The library's map crossfades finger -> light pick -> firm pick around velocities 42 and
    // 85; the splits sit there.
    static const acousticguitar::Layout nylon{"AcousticGuitar/MetaNylonGuitar", "Meta Nylon Guitar", "INSGuitarNylon",
                                              {"Vel01Finger", "Vel02Pick", "Vel03Pick"}, {42, 85, 127}};
    return nylon;
}

std::shared_ptr<acousticguitar::Library> library()
{
    return acousticguitar::Library::shared(layout());
}

std::shared_ptr<AcousticGuitar> create()
{
    return std::make_shared<AcousticGuitar>(TypeId, library());
}

} // namespace nylonguitar
