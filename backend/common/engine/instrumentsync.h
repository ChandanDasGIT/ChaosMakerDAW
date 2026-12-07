#pragma once

#include "common/session/project.h"

class Processor;

// A track's edited instrument settings handed to its live instrument (when it is that kind):
// straight in, or rebuilt in the background by the instrument itself; no playback rebuild.
namespace instrumentsync {

void apply(Processor* instrument, const harmonium::Settings& settings);
void apply(Processor* instrument, const drumkit::Settings& settings);
void apply(Processor* instrument, const piano::Settings& settings);       // a piano, or a Chords track's
void apply(Processor* instrument, const chords::Settings& settings);      // loads a guitar the first time
void apply(Processor* instrument, const synth::Settings& settings);
void apply(Processor* instrument, const bass::Settings& settings);
// An acoustic guitar track's, or the guitar `chordsInstrument` of a Chords track.
void apply(Processor* instrument, const acousticguitar::Settings& settings, int chordsInstrument);
void apply(Processor* instrument, const strings::Settings& settings);
void apply(Processor* instrument, const electrodrums::Settings& settings);

} // namespace instrumentsync
