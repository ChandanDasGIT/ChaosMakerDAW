#pragma once

#include "common/core/audiodata.h"
#include "common/session/project.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// "Apply clip effects": a clip's audio printed through its clip effects into a new take. Runs
// off the UI and audio threads, with effects of its own, so playback carries on.
//
// Only the part of the file the clip plays is printed; reverbs and delays stop at the clip's end,
// as they do in playback. The clip keeps its gain, polarity and reverse and still sounds the same:
// the effects hear them, then they are taken out of the printed audio again. Its fades stay too,
// but from then on they come after the effects instead of before.
namespace clipeffectsrender {

struct Job {
    AudioClip clip;                           // as it was when the job was made
    std::shared_ptr<const AudioData> audio;   // what it plays (the reversed copy if it is reversed)
    double sampleRate = 48000.0;              // the project's; the printed file has it too
    double bpm = 120.0;                       // for delays in note lengths
};

struct Printed {
    Job job;
    std::shared_ptr<const AudioData> audio;   // stereo, saved at its path
};

struct Result {
    std::vector<Printed> clips;               // empty when cancelled or failed
    std::string error;                        // why it failed; empty when done or cancelled
    bool cancelled = false;
};

// One clip's printed audio (two channels, the clip's length). Empty when `progress` (0..1)
// returned false. Throws std::runtime_error with a message a user can read.
std::vector<std::vector<float>> print(const Job& job, const std::function<bool(double)>& progress = {});

// Every job printed and saved as a take in `folder`. All or none: when one fails, or on cancel,
// the files already written are removed.
Result run(const std::vector<Job>& jobs, const std::string& folder, const std::function<bool(double)>& progress = {});

// Removes the files of a result that is not going to be used.
void discard(const Result& result);

// The longest clip that can be printed, in samples: a longer file could not be opened again.
std::int64_t maxFrames() noexcept;

std::string applying(std::size_t clips);
// What happened, for the user; `placed`: the project took the result.
std::string finished(const Result& result, bool placed);

} // namespace clipeffectsrender
