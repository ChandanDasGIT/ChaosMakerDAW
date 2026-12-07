#pragma once

#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include "pianoRollWrap.h"   // full type needed by Q_PROPERTY

// The piano roll's step view in QML (backend stepgrid). It shows and edits the notes of the
// clip the piano roll is bound to, through the piano roll, so the edits are the same undoable
// note edits.
class StepGridWrap : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(PianoRollWrap* pianoRoll READ pianoRoll WRITE setPianoRoll NOTIFY pianoRollChanged)
    Q_PROPERTY(QStringList sizeNames READ sizeNames CONSTANT)
    Q_PROPERTY(int sizeIndex READ sizeIndex WRITE setSizeIndex NOTIFY gridChanged)
    // [{note, name}], highest key first.
    Q_PROPERTY(QVariantList rows READ rows NOTIFY gridChanged)
    Q_PROPERTY(int stepCount READ stepCount NOTIFY gridChanged)
    // [{row, step, velocity}] for the steps that are on.
    Q_PROPERTY(QVariantList cells READ cells NOTIFY gridChanged)

public:
    explicit StepGridWrap(QObject* parent = nullptr);

    PianoRollWrap* pianoRoll() const { return m_pianoRoll; }
    void setPianoRoll(PianoRollWrap* pianoRoll);
    static QStringList sizeNames();
    int sizeIndex() const { return m_sizeIndex; }
    void setSizeIndex(int index);
    QVariantList rows() const;
    int stepCount() const;
    QVariantList cells() const;

    Q_INVOKABLE bool startsBeat(int step) const;
    // Turns the step of the row's key on or off; false when the piano roll refused it.
    Q_INVOKABLE bool toggle(int row, int step);

signals:
    void pianoRollChanged();
    void gridChanged();

private:
    QPointer<PianoRollWrap> m_pianoRoll;
    int m_sizeIndex;
    QList<QMetaObject::Connection> m_connections;
};
