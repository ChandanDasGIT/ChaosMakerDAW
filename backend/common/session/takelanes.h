#pragma once

#include "common/session/project.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

// Take lanes: under a track, one lane per take, each showing where that take has
// content inside its clips, so a take can be picked, or comped in over part of a clip.
namespace takelanes {

// A take's source: its file's frames (0 or less: no end, e.g. a pattern) and its rate over the
// project's.
struct Source {
    double frames = 0.0;
    double ratio = 1.0;
};
using SourceOf = std::function<Source(const std::string& poolId, bool reversed)>;

// How many lanes a track shows: the most takes of its clips, while its lanes are shown and some
// clip has two or more; else 0.
int laneCount(const Track& track) noexcept;

// One take of one clip, where it has content inside the clip (project samples). Lane = take.
struct Block {
    int clipId = 0;
    int take = 0;
    std::int64_t start = 0, length = 0;
    bool active = false;
};
std::vector<Block> blocks(const Track& track, const SourceOf& sourceOf);
std::vector<Block> blocks(const AudioClip& clip, const SourceOf& sourceOf);

// Take `take` of the clip as a clip of its own over [start, start + length), to draw it; nothing
// for a bad take or a range where it has no content.
std::optional<AudioClip> takeClip(const AudioClip& clip, int take, std::int64_t start, std::int64_t length,
                                  const SourceOf& sourceOf);

std::string label(int take);   // "Take 2"

} // namespace takelanes
