#include "instruments/piano/pianowatch.h"

#include "instruments/chords/chordsinstrument.h"
#include "instruments/piano/piano.h"

#include <algorithm>

PianoWatch::Seen PianoWatch::look(const std::shared_ptr<Processor>& instrument)
{
    Seen seen;
    const Piano* piano = dynamic_cast<const Piano*>(instrument.get());
    if (const auto* chords = dynamic_cast<const ChordsInstrument*>(instrument.get())) piano = &chords->piano();
    if (!piano) return seen;
    seen.piano = true;
    const bool fresh = m_watched.lock() != instrument;
    m_watched = instrument;
    for (int key = 0; key < 128; ++key) {
        const auto presses = piano->presses(key);
        auto& last = m_seen[std::size_t(key)];
        if (!fresh && presses != last) seen.struck.emplace_back(key, std::max(1, piano->keyVelocity(key)));
        last = presses;
        if (const int v = piano->keyVelocity(key); v > 0) seen.down.emplace_back(key, v);
    }
    seen.pedal = piano->pedal();
    return seen;
}
