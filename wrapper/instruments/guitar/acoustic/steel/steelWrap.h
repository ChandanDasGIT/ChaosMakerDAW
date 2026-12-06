#pragma once

#include "acousticGuitarWrap.h"

#include <QtQml/qqmlregistration.h>

// The steel-string guitar's page controls (Acoustic Guitar tracks).
class SteelWrap : public AcousticGuitarWrap {
    Q_OBJECT
    QML_ELEMENT
public:
    explicit SteelWrap(QObject* parent = nullptr);
};
