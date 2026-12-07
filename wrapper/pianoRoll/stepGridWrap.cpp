#include "stepGridWrap.h"
#include "pianoRollWrap.h"
#include "pianoRoll/stepgrid.h"

StepGridWrap::StepGridWrap(QObject* parent) : QObject(parent), m_sizeIndex(stepgrid::DefaultSize) {}

void StepGridWrap::setPianoRoll(PianoRollWrap* pianoRoll)
{
    if (pianoRoll == m_pianoRoll) return;
    for (const auto& c : m_connections) disconnect(c);
    m_connections.clear();
    m_pianoRoll = pianoRoll;
    if (m_pianoRoll)
        for (auto signal : {&PianoRollWrap::notesChanged, &PianoRollWrap::bindingChanged, &PianoRollWrap::clipStartChanged})
            m_connections << connect(m_pianoRoll, signal, this, &StepGridWrap::gridChanged);
    emit pianoRollChanged();
    emit gridChanged();
}

QStringList StepGridWrap::sizeNames()
{
    QStringList names;
    for (const auto& name : stepgrid::sizeNames()) names << QString::fromStdString(name);
    return names;
}

void StepGridWrap::setSizeIndex(int index)
{
    if (index == m_sizeIndex) return;
    m_sizeIndex = index;
    emit gridChanged();
}

namespace {
const Track* trackOf(const PianoRollWrap* roll)
{
    if (!roll || !roll->trackList()) return nullptr;
    return roll->trackList()->domain().project().findTrack(roll->trackId());
}
} // namespace

QVariantList StepGridWrap::rows() const
{
    QVariantList out;
    if (const auto* track = trackOf(m_pianoRoll))
        for (const auto& row : stepgrid::rows(*track, m_pianoRoll->backend().notes()))
            out.append(QVariantMap{{"note", row.note}, {"name", QString::fromStdString(row.name)}});
    return out;
}

int StepGridWrap::stepCount() const
{
    return stepgrid::stepCount(m_pianoRoll ? m_pianoRoll->clipLengthBeats() : 0.0, stepgrid::sizeBeats(m_sizeIndex));
}

QVariantList StepGridWrap::cells() const
{
    QVariantList out;
    const auto* track = trackOf(m_pianoRoll);
    if (!track) return out;
    const auto& notes = m_pianoRoll->backend().notes();
    for (const auto& cell : stepgrid::cells(stepgrid::rows(*track, notes), notes, stepgrid::sizeBeats(m_sizeIndex), stepCount()))
        out.append(QVariantMap{{"row", int(cell.row)}, {"step", cell.step}, {"velocity", cell.velocity}});
    return out;
}

bool StepGridWrap::startsBeat(int step) const
{
    return stepgrid::startsBeat(step, stepgrid::sizeBeats(m_sizeIndex));
}

bool StepGridWrap::toggle(int row, int step)
{
    const auto* track = trackOf(m_pianoRoll);
    if (!track) return false;
    const auto next = stepgrid::toggledRow(*track, m_pianoRoll->backend().notes(), row, step,
                                           stepgrid::sizeBeats(m_sizeIndex), m_pianoRoll->newNoteVelocity());
    return next && m_pianoRoll->replaceNotes(*next);
}
