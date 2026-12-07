#include "steelWrap.h"
#include "instruments/guitar/acoustic/steel/steelguitar.h"

SteelWrap::SteelWrap(QObject* parent)
    : AcousticGuitarWrap(QString::fromLatin1(steelguitar::TrackType), steelguitar::library(), parent) {}
