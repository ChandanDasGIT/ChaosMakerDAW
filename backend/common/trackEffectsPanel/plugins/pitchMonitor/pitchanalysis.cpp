#include "common/trackEffectsPanel/plugins/pitchMonitor/pitchanalysis.h"

#include "common/session/tracklist.h"
#include "common/trackEffectsPanel/effectchain.h"
#include "common/trackEffectsPanel/plugins/chaosEq/chaoseq.h"
#include "common/trackEffectsPanel/plugins/mixFx/mixfxfactory.h"
#include "common/trackEffectsPanel/plugins/tenbandeq/tenbandeq.h"

#include <algorithm>
#include <utility>

namespace pitchanalysis {

namespace {

constexpr int BlockFrames = 512;

// The owner's clips' spans, overlapping ones merged, in pieces of at most MaxPieceSeconds.
std::vector<std::pair<std::int64_t, std::int64_t>> pieces(const TrackList& tracks, int effectsId)
{
    const auto& project = tracks.project();
    std::vector<std::pair<std::int64_t, std::int64_t>> spans;
    const auto add = [&](const AudioClip& clip) {
        if (!tracks.isPatternClip(clip) && clip.length > 0) spans.emplace_back(clip.start, clip.start + clip.length);
    };
    if (const auto* clip = project.clipOfEffects(effectsId)) add(*clip);
    else if (const auto* track = project.findTrack(effectsId))
        for (const auto& clip : track->audioClips) add(clip);
    std::sort(spans.begin(), spans.end());
    std::vector<std::pair<std::int64_t, std::int64_t>> merged;
    for (const auto& span : spans) {
        if (!merged.empty() && span.first <= merged.back().second) merged.back().second = std::max(merged.back().second, span.second);
        else merged.push_back(span);
    }
    std::vector<std::pair<std::int64_t, std::int64_t>> out;
    const auto piece = std::int64_t(MaxPieceSeconds * project.tempo().sampleRate());
    for (const auto& [from, to] : merged)
        for (std::int64_t at = from; at < to; at += piece) out.emplace_back(at, std::min(to, at + piece));
    return out;
}

// Fresh copies of the effects on the list, in order, up to the Pitch Monitor when `toMonitor`.
// Pages that are not effects (an instrument's) do nothing to recorded audio and are skipped.
Chain chainOf(const EffectState& state, bool toMonitor, const std::shared_ptr<Processor>& guitarSuite,
              double sampleRate)
{
    Chain chain;
    for (const auto& slot : state.effects) {
        if (toMonitor && slot.type == mixfx::PitchMonitor) break;
        std::shared_ptr<Processor> effect;
        if (slot.type == effectchain::Eq) {
            auto eq = std::make_shared<TenBandEq>();
            eq->prepare(sampleRate, BlockFrames);
            for (int band = 0; band < 10; ++band) eq->setBandGain(band, state.eqGainDb[std::size_t(band)]);
            effect = std::move(eq);
        } else if (slot.type == effectchain::ChaosEq) {
            auto eq = std::make_shared<ChaosEq>();
            eq->prepare(sampleRate, BlockFrames);
            eq->setSettings(state.chaosEq);
            effect = std::move(eq);
        } else if (slot.type == effectchain::GuitarSuite) {
            if (guitarSuite) guitarSuite->prepare(sampleRate, BlockFrames);
            effect = guitarSuite;
        } else if (slot.type != mixfx::PitchMonitor && mixfx::isMixEffect(slot.type)) {
            auto mix = mixfx::create(slot.type);
            if (mix) {
                mix->prepare(sampleRate, BlockFrames);
                mix->apply(state.mixEffect(slot.type));
                mix->reset();                                  // a bypassed one starts bypassed
            }
            effect = std::move(mix);
        }
        if (effect) chain.push_back(std::move(effect));
    }
    return chain;
}

// `mono` (starting at song sample `start`) through the chain, both channels the same, read
// back as their average; the chain's delay is taken off so the result lines up with the song.
bool run(Chain& chain, std::vector<float>& mono, std::int64_t start, const TempoMap& tempo, const std::atomic<bool>* cancel)
{
    if (chain.empty() || mono.empty()) return true;
    std::int64_t delay = 0;
    for (const auto& effect : chain) delay += std::max(0, effect->latencySamples());
    const std::size_t length = mono.size();
    mono.resize(length + std::size_t(delay), 0.0f);
    std::vector<float> left(BlockFrames), right(BlockFrames);
    MidiBuffer midi;
    for (std::size_t at = 0; at < mono.size(); at += BlockFrames) {
        if (cancel && cancel->load(std::memory_order_relaxed)) return false;
        const int frames = int(std::min<std::size_t>(BlockFrames, mono.size() - at));
        std::copy_n(mono.begin() + std::ptrdiff_t(at), frames, left.begin());
        std::copy_n(mono.begin() + std::ptrdiff_t(at), frames, right.begin());
        float* channels[2] = {left.data(), right.data()};
        ProcessContext context;
        context.audio = {channels, 2, frames};
        context.midi = &midi;
        context.sampleRate = tempo.sampleRate();
        context.samplePosition = start + std::int64_t(at);
        context.beat = tempo.beatAt(context.samplePosition);
        context.bpm = tempo.bpm();
        context.beatsPerBar = tempo.beatsPerBar();
        context.timeSigNumerator = tempo.numerator();
        context.timeSigDenominator = tempo.denominator();
        context.playing = true;
        for (const auto& effect : chain) effect->process(context);
        for (int i = 0; i < frames; ++i) mono[at + std::size_t(i)] = 0.5f * (left[std::size_t(i)] + right[std::size_t(i)]);
    }
    mono.erase(mono.begin(), mono.begin() + std::ptrdiff_t(delay));
    return true;
}

} // namespace

std::vector<Segment> collect(const TrackList& tracks, int effectsId)
{
    std::vector<Segment> segments;
    for (const auto& [from, to] : pieces(tracks, effectsId)) {
        auto mono = tracks.ownerAudio(effectsId, from, to);
        if (!mono.empty()) segments.push_back({from, std::move(mono)});
    }
    return segments;
}

Heard collectAsHeard(const TrackList& tracks, int effectsId, std::shared_ptr<Processor> guitarSuite)
{
    Heard heard;
    const auto& project = tracks.project();
    heard.tempo = project.tempo();
    const double rate = heard.tempo.sampleRate();
    std::vector<const AudioClip*> clips;
    bool ownClip = false;
    if (const auto* clip = project.clipOfEffects(effectsId)) {
        clips.push_back(clip);
        ownClip = true;
    } else if (const auto* track = project.findTrack(effectsId)) {
        for (const auto& clip : track->audioClips) clips.push_back(&clip);
        heard.track = chainOf(*track, true, guitarSuite, rate);
    }
    // A clip's own monitor hears its effects before the monitor; a track's hears every clip
    // effect, then its own effects before the monitor.
    std::vector<std::shared_ptr<Chain>> clipChains;
    bool anyClipChain = false, anyPrinted = false;
    for (const auto* clip : clips) {
        auto chain = std::make_shared<Chain>(chainOf(clip->fx, ownClip, nullptr, rate));
        anyClipChain |= !chain->empty();
        anyPrinted |= clip->effectsPrinted;
        clipChains.push_back(chain->empty() ? nullptr : std::move(chain));
    }
    const bool perClip = anyClipChain || (!heard.track.empty() && anyPrinted);
    for (const auto& [from, to] : pieces(tracks, effectsId)) {
        if (!perClip) {
            auto mono = tracks.ownerAudio(effectsId, from, to);
            if (!mono.empty()) heard.segments.push_back({from, std::move(mono)});
            continue;
        }
        const std::size_t index = heard.segments.size();
        bool any = false;
        for (std::size_t c = 0; c < clips.size(); ++c) {
            const auto* clip = clips[c];
            if (tracks.isPatternClip(*clip)) continue;
            const std::int64_t s = std::max(from, clip->start), e = std::min(to, clip->start + clip->length);
            if (e <= s) continue;
            auto mono = tracks.ownerAudio(Project::clipEffectsId(clip->id), s, e);
            if (mono.empty()) continue;
            heard.parts.push_back({index, s - from, std::move(mono), clipChains[c], ownClip || !clip->effectsPrinted});
            any = true;
        }
        if (any) heard.segments.push_back({from, std::vector<float>(std::size_t(to - from), 0.0f)});
    }
    return heard;
}

std::vector<Segment> render(Heard heard, const std::atomic<bool>* cancel)
{
    if (heard.parts.empty() && heard.track.empty()) return std::move(heard.segments);
    std::int64_t previousEnd = -1;
    std::size_t next = 0;
    for (std::size_t i = 0; i < heard.segments.size(); ++i) {
        auto& segment = heard.segments[i];
        // A new stretch after silence: nothing rings over from the one before.
        if (segment.start != previousEnd) for (const auto& effect : heard.track) effect->reset();
        previousEnd = segment.start + std::int64_t(segment.mono.size());
        std::vector<float> direct;
        if (next < heard.parts.size() && heard.parts[next].segment == i) {
            auto& through = segment.mono;
            for (; next < heard.parts.size() && heard.parts[next].segment == i; ++next) {
                auto& part = heard.parts[next];
                if (part.chain && !run(*part.chain, part.mono, segment.start + part.offset, heard.tempo, cancel)) return {};
                auto& into = part.throughTrack ? through : direct;
                if (into.empty()) into.assign(through.size(), 0.0f);
                for (std::size_t k = 0; k < part.mono.size() && std::size_t(part.offset) + k < into.size(); ++k)
                    into[std::size_t(part.offset) + k] += part.mono[k];
            }
        }
        if (!run(heard.track, segment.mono, segment.start, heard.tempo, cancel)) return {};
        for (std::size_t k = 0; k < direct.size() && k < segment.mono.size(); ++k) segment.mono[k] += direct[k];
    }
    return std::move(heard.segments);
}

std::vector<Point> analyse(const std::vector<Segment>& segments, double sampleRate, const std::atomic<bool>* cancel)
{
    std::vector<Point> points;
    for (const auto& segment : segments) {
        const auto frames = pitch::Tracker::analyse(segment.mono, sampleRate, cancel);
        if (cancel && cancel->load(std::memory_order_relaxed)) return {};
        for (const auto& f : frames)
            points.push_back({segment.start + f.sample, f.hz > 0.0f ? float(pitch::midiOf(f.hz)) : 0.0f, f.clarity});
        if (!frames.empty()) points.push_back({segment.start + std::int64_t(segment.mono.size()), 0.0f, 0.0f});
    }
    return points;
}

} // namespace pitchanalysis
