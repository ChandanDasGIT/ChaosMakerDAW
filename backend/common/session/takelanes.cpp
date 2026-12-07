#include "common/session/takelanes.h"
#include "common/session/cliptakes.h"

#include <algorithm>
#include <cmath>

namespace takelanes {
namespace {

Source sourceFor(const SourceOf& sourceOf, const std::string& poolId, bool reversed)
{
    Source s = sourceOf ? sourceOf(poolId, reversed) : Source{};
    if (!std::isfinite(s.ratio) || s.ratio <= 0) s.ratio = 1.0;
    if (!std::isfinite(s.frames)) s.frames = 0.0;
    return s;
}

struct TakeSource {
    std::string poolId;
    bool reversed = false;
    double origin = 0.0;   // project sample where its frame 0 plays
    Source source;
};

std::optional<TakeSource> takeSource(const AudioClip& clip, int take, const SourceOf& sourceOf)
{
    const int count = cliptakes::count(clip), active = cliptakes::active(clip);
    if (take < 0 || take >= count) return std::nullopt;
    const Source own = sourceFor(sourceOf, clip.poolId, clip.reversed);
    const double activeOrigin = double(clip.start) - double(clip.sourceOffset) / own.ratio;
    if (take == active) return TakeSource{clip.poolId, clip.reversed, activeOrigin, own};
    const auto& t = clip.takes.list[std::size_t(take)];
    return TakeSource{t.poolId, t.reversed, activeOrigin + t.lead, sourceFor(sourceOf, t.poolId, t.reversed)};
}

} // namespace

int laneCount(const Track& track) noexcept
{
    if (!track.takeLanesShown) return 0;
    int most = 0;
    for (const auto& clip : track.audioClips) most = std::max(most, cliptakes::count(clip));
    return most > 1 ? most : 0;
}

std::vector<Block> blocks(const AudioClip& clip, const SourceOf& sourceOf)
{
    std::vector<Block> out;
    const int count = cliptakes::count(clip);
    if (count < 2) return out;
    const std::int64_t clipEnd = clip.start + clip.length;
    for (int take = 0; take < count; ++take) {
        const auto source = takeSource(clip, take, sourceOf);
        if (!source) continue;
        const double contentEnd = source->source.frames > 0 ? source->origin + source->source.frames / source->source.ratio
                                                            : double(clipEnd);
        const std::int64_t from = std::max(clip.start, std::int64_t(std::ceil(source->origin - 1e-6)));
        const std::int64_t to = std::min(clipEnd, std::int64_t(std::floor(contentEnd + 1e-6)));
        if (to <= from) continue;
        out.push_back({clip.id, take, from, to - from, take == cliptakes::active(clip)});
    }
    return out;
}

std::vector<Block> blocks(const Track& track, const SourceOf& sourceOf)
{
    std::vector<Block> out;
    for (const auto& clip : track.audioClips) {
        auto more = blocks(clip, sourceOf);
        out.insert(out.end(), more.begin(), more.end());
    }
    return out;
}

std::optional<AudioClip> takeClip(const AudioClip& clip, int take, std::int64_t start, std::int64_t length,
                                  const SourceOf& sourceOf)
{
    const auto source = takeSource(clip, take, sourceOf);
    if (!source || length <= 0) return std::nullopt;
    const double offset = (double(start) - source->origin) * source->source.ratio;
    if (!std::isfinite(offset) || offset < -0.5) return std::nullopt;
    AudioClip out;
    out.id = clip.id;
    out.poolId = source->poolId;
    out.reversed = source->reversed;
    out.start = start;
    out.length = length;
    out.sourceOffset = std::max<std::int64_t>(0, std::llround(offset));
    out.gainDb = clip.gainDb;
    out.polarityInverted = clip.polarityInverted;
    return out;
}

std::string label(int take)
{
    return "Take " + std::to_string(take + 1);
}

} // namespace takelanes
