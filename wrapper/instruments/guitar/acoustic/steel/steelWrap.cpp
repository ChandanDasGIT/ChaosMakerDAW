#include "steelWrap.h"
#include "instruments/guitar/acoustic/steel/steelguitar.h"

SteelWrap::SteelWrap(QObject* parent)
    : AcousticGuitarWrap(QStringLiteral("Acoustic Guitar"), steelguitar::library(), parent) {}
