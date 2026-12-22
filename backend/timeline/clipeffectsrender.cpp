#include "timeline/clipeffectsrender.h"

#include "common/audiofile/wavwriter.h"
#include "common/trackEffectsPanel/effectchain.h"
#include "common/trackEffectsPanel/plugins/chaosEq/chaoseq.h"
#include "common/trackEffectsPanel/plugins/mixFx/mixfxfactory.h"
#include "common/trackEffectsPanel/plugins/tenbandeq/tenbandeq.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <stdexcept>

namespace clipeffectsrender {

namespace {

constexpr int Block = 512;

// Settings go in before the last prepare / reset, so no effect glides in from its defaults.
std::shared_ptr<Processor> makeEffect(const EffectState& state, const std::string& type, double rate)
{
    if (type == effectchain::Eq) {
        auto eq = std::make_shared<TenBandEq>();
        eq->prepare(rate, Block);
        for (int band = 0; band < TenBandEq::BandCount; ++band) eq->setBandGain(band, state.eqGainDb[std::size_t(band)]);
        eq->reset();
        return eq;
    }
    if (type == effectchain::ChaosEq) {
        auto eq = std::make_shared<ChaosEq>();
        eq->prepare(rate, Block);
        eq->setSettings(state.chaosEq);
        eq->reset();
        return eq;
    }
    auto effect = mixfx::create(type);
    if (!effect) return nullptr;
    effect->prepare(rate, Block);
    effect->apply(state.mixEffect(type));
    effect->reset();
    return effect;
}

std::string clipName(const Job& job)
{
    return std::filesystem::path(job.clip.poolId).filename().string();
}

std::string newFile(const std::string& folder, const Job& job)
{
    const std::string stem = std::filesystem::path(job.clip.poolId).stem().string() + "-fx";
    auto target = std::filesystem::path(folder) / (stem + ".wav");
    for (int n = 2; std::filesystem::exists(target); ++n)
        target = std::filesystem::path(folder) / (stem + "-" + std::to_string(n) + ".wav");
    return target.string();
}

} // namespace

std::int64_t maxFrames() noexcept
{
    return (1024LL * 1024 * 1024 - 56) / 8;   // loadTakeWav's limit, 32-bit stereo
}

std::vector<std::vector<float>> print(const Job& job, const std::function<bool(double)>& progress)
{
    const auto& clip = job.clip;
    if (!job.audio || job.audio->channels.empty() || job.audio->frames <= 0)
        throw std::runtime_error("The audio of " + clipName(job) + " is missing.");
    if (clip.length > maxFrames())
        throw std::runtime_error(clipName(job) + " is too long to apply effects to: split it first.");

    std::vector<std::shared_ptr<Processor>> chain;
    std::int64_t delay = 0;
    for (const auto& slot : clip.fx.effects) {
        auto effect = makeEffect(clip.fx, slot.type, job.sampleRate);
        if (!effect) continue;
        delay += std::max(0, effect->latencySamples());
        chain.push_back(std::move(effect));
    }

    const float gain = float(std::pow(10.0, clip.gainDb / 20.0)) * (clip.polarityInverted ? -1.0f : 1.0f);
    const double ratio = job.audio->sampleRate / job.sampleRate;
    std::vector<std::vector<float>> out(2, std::vector<float>(std::size_t(clip.length)));
    std::vector<float> left(Block), right(Block);
    float* buffer[]{left.data(), right.data()};
    const std::int64_t total = clip.length + delay;
    for (std::int64_t done = 0; done < total;) {
        const int frames = int(std::min<std::int64_t>(Block, total - done));
        for (int c = 0; c < 2; ++c) {
            const auto& data = job.audio->channels[std::min<std::size_t>(std::size_t(c), job.audio->channels.size() - 1)];
            for (int i = 0; i < frames; ++i) {
                buffer[c][i] = 0.0f;
                if (done + i >= clip.length) continue;
                const double source = double(clip.sourceOffset) + double(done + i) * ratio;
                const auto at = std::size_t(source);
                if (source < 0 || source >= double(job.audio->frames) || at >= data.size()) continue;
                const float next = at + 1 < data.size() ? data[at + 1] : data[at];
                buffer[c][i] = (data[at] + float(source - double(at)) * (next - data[at])) * gain;
            }
        }
        ProcessContext context;
        context.audio = {buffer, 2, frames};
        context.sampleRate = job.sampleRate;
        context.samplePosition = clip.start - delay + done;
        context.bpm = job.bpm;
        context.playing = true;
        for (const auto& effect : chain) processSafely(*effect, context);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < frames; ++i)
                if (const auto to = done + i - delay; to >= 0) out[std::size_t(c)][std::size_t(to)] = buffer[c][i] / gain;
        done += frames;
        if (progress && !progress(double(done) / double(total))) return {};
    }
    if (clip.reversed) for (auto& channel : out) std::reverse(channel.begin(), channel.end());
    return out;
}

Result run(const std::vector<Job>& jobs, const std::string& folder, const std::function<bool(double)>& progress)
{
    Result result;
    std::string writing;
    const auto undoAll = [&] {
        std::error_code ignored;
        if (!writing.empty()) std::filesystem::remove(writing, ignored);
        discard(result);
        result.clips.clear();
    };
    try {
        double total = 0, before = 0;
        for (const auto& job : jobs) total += double(job.clip.length);
        std::filesystem::create_directories(folder);
        for (const auto& job : jobs) {
            auto channels = print(job, [&](double part) {
                return !progress || progress((before + part * double(job.clip.length)) / total);
            });
            if (channels.empty()) {
                undoAll();
                result.cancelled = true;
                return result;
            }
            auto audio = std::make_shared<AudioData>();
            audio->sampleRate = job.sampleRate;
            audio->frames = job.clip.length;
            audio->channels = std::move(channels);
            audio->path = writing = newFile(folder, job);
            audiofile::writeWav(audio->path, audio->channels, audio->sampleRate, audiofile::WavFormat::Float32);
            audio->buildWaveform();
            result.clips.push_back({job, std::move(audio)});
            writing.clear();
            before += double(job.clip.length);
        }
    } catch (const std::exception& e) {
        undoAll();
        result.error = e.what();
    }
    return result;
}

void discard(const Result& result)
{
    std::error_code ignored;
    for (const auto& clip : result.clips) std::filesystem::remove(clip.audio->path, ignored);
}

std::string applying(std::size_t clips)
{
    return "Applying clip effects to " + std::to_string(clips) + (clips == 1 ? " clip\u2026" : " clips\u2026");
}

std::string finished(const Result& result, bool placed)
{
    if (result.cancelled) return "Cancelled. Nothing was changed.";
    if (!result.error.empty()) return "Nothing was changed: " + result.error;
    if (!placed) return "Nothing was changed: the clips were edited or deleted meanwhile.";
    return "Clip effects applied to " + std::to_string(result.clips.size()) + (result.clips.size() == 1 ? " clip." : " clips.");
}

} // namespace clipeffectsrender
