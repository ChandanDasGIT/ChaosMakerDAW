#pragma once

#include <cstdint>
#include <string>
#include <string_view>

class Project;
class TrackList;
struct AudioClip;

// What the analyzers share about the clip they read: finding it, whether it can be analysed,
// where its found bar line lies and their common messages.
namespace analysis {

constexpr double MaxClipSeconds = 600.0;                  // TrackList::ownerAudio reads at most 10 minutes

struct FoundClip {
    const AudioClip* clip = nullptr;
    int trackId = -1;
};
FoundClip findAudioClip(const Project& project, int clipId);
std::string clipLabel(const TrackList& tracks, int clipId);

// "" when the clip can be analysed, otherwise why not. `selectText` asks for the clip.
std::string clipProblem(const TrackList* tracks, int clipId, double minSeconds, std::string_view selectText);

// The project sample a bar line found `seconds` into a clip starting at `clipStart` lands on.
std::int64_t barLineSample(std::int64_t clipStart, double seconds, double sampleRate) noexcept;
// " The song moved 0.12 s later to sit on the bars." ("" when it did not move).
std::string songMovedText(double seconds);

// A worker's progress, passed on in steps of 1 % (and at the end).
class ProgressSteps {
public:
    bool due(double value) noexcept;
private:
    double m_last = -1.0;
};

inline constexpr std::string_view Analysing = "Analysing…";
inline constexpr std::string_view Cancelled = "Cancelled.";
inline constexpr std::string_view NoAudio = "This clip has no audio to analyse.";
inline constexpr std::string_view AnalyseFirst = "Analyse a clip first.";

} // namespace analysis
