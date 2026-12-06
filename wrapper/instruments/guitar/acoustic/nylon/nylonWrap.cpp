#include "nylonWrap.h"
#include "instruments/guitar/acoustic/nylon/nylonguitar.h"

NylonWrap::NylonWrap(QObject* parent)
    : AcousticGuitarWrap(QStringLiteral("Nylon Guitar"), nylonguitar::library(), parent) {}
