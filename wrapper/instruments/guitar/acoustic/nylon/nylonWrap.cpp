#include "nylonWrap.h"
#include "instruments/guitar/acoustic/nylon/nylonguitar.h"

NylonWrap::NylonWrap(QObject* parent)
    : AcousticGuitarWrap(QString::fromLatin1(nylonguitar::TrackType), nylonguitar::library(), parent) {}
