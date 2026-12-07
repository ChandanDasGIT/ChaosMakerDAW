#include "topBar/toolsMenu/common/analysedclip.h"

#include "common/session/project.h"
#include "common/session/tracklist.h"

#include <cmath>
#include <cstdio>

namespace analysis {

FoundClip findAudioClip(const Project& project, int clipId)
{
    if (clipId < 0) return {};
    for (const auto& track : project.tracks())
        for (const auto& c : track->audioClips)
            if (c.id == clipId) return {&c, track->id};
    return {};
}

std::string clipLabel(const TrackList& tracks, int clipId)
{
    if (!findAudioClip(tracks.project(), clipId).clip) return {};
    for (const auto& info : tracks.clips())
        if (info.clipId == clipId) return info.label;
    return {};
}

std::string clipProblem(const TrackList* tracks, int clipId, double minSeconds, std::string_view selectText)
{
    if (!tracks) return "No project is open.";
    const auto* c = findAudioClip(tracks->project(), clipId).clip;
    if (!c) return std::string(selectText);
    if (tracks->isPatternClip(*c)) return "This is a MIDI clip: select an audio clip.";
    const double rate = tracks->project().tempo().sampleRate();
    if (double(c->length) < minSeconds * rate)
        return "The clip is too short: it needs at least " + std::to_string(int(minSeconds)) + " seconds.";
    if (double(c->length) > MaxClipSeconds * rate)
        return "The clip is longer than " + std::to_string(int(MaxClipSeconds / 60)) + " minutes: split it first.";
    return {};
}

std::int64_t barLineSample(std::int64_t clipStart, double seconds, double sampleRate) noexcept
{
    return clipStart + std::int64_t(std::llround(seconds * sampleRate));
}

std::string songMovedText(double seconds)
{
    if (std::abs(seconds) < 0.0005) return {};
    char amount[32];
    std::snprintf(amount, sizeof amount, "%.2f", std::abs(seconds));
    return std::string(" The song moved ") + amount + " s " + (seconds > 0 ? "later" : "earlier") + " to sit on the bars.";
}

bool ProgressSteps::due(double value) noexcept
{
    if (value - m_last < 0.01 && value < 1.0) return false;
    m_last = value;
    return true;
}

} // namespace analysis
