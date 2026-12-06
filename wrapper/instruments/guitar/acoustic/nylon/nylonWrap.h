#pragma once

#include "acousticGuitarWrap.h"

#include <QtQml/qqmlregistration.h>

// The nylon-string guitar's page controls (Nylon Guitar tracks).
class NylonWrap : public AcousticGuitarWrap {
    Q_OBJECT
    QML_ELEMENT
public:
    explicit NylonWrap(QObject* parent = nullptr);
};
