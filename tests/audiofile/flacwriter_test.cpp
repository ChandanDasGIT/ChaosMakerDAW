#include "testkit.h"
#include "common/audiofile/flacreader.h"
#include "common/audiofile/flacwriter.h"
#include "common/audiofile/wavwriter.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <unistd.h>

// FLAC export: what is written decodes to exactly the samples put in.
namespace {

std::uint32_t nextRandom(std::uint32_t& s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }

// Music-like stereo: tones, a decay, noise, a silent stretch and a full-scale part.
std::vector<std::vector<std::int32_t>> testSignal(int bits, std::size_t frames, bool stereo)
{
    const double full = double((1 << (bits - 1)) - 1);
    std::uint32_t seed = 12345;
    std::vector<std::vector<std::int32_t>> out(stereo ? 2 : 1, std::vector<std::int32_t>(frames));
    for (std::size_t i = 0; i < frames; ++i) {
        const double t = double(i) / 48000.0;
        const double tone = 0.5 * std::sin(2 * M_PI * 220 * t) + 0.2 * std::sin(2 * M_PI * 1375 * t) * std::exp(-t);
        const double noise = (double(nextRandom(seed) % 2001) - 1000.0) / 1000.0 * 0.05;
        for (std::size_t c = 0; c < out.size(); ++c) {
            double v = c == 0 ? tone + noise : 0.8 * tone - noise;
            if (i > 20000 && i < 30000) v = 0.0;                                   // silence
            if (i >= 40000 && i < 40100) v = (i % 2 ? 1.0 : -1.0);                // full scale, both ends
            out[c][i] = std::int32_t(std::clamp(std::lround(v * full), long(-full - 1), long(full)));
        }
    }
    return out;
}

bool decodesExactly(const std::vector<std::vector<std::int32_t>>& in, int bits, double rate)
{
    const auto bytes = audiofile::encodeFlac(in, rate, bits);
    const auto decoded = audiofile::decodeFlac(bytes, "test.flac");
    if (!decoded.md5Checked || decoded.bitsPerSample != bits || decoded.audio->sampleRate != rate) return false;
    if (decoded.audio->channels.size() != in.size() || decoded.audio->frames != std::int64_t(in[0].size())) return false;
    const double scale = double(1 << (bits - 1));
    for (std::size_t c = 0; c < in.size(); ++c)
        for (std::size_t i = 0; i < in[c].size(); ++i)
            if (std::lround(double(decoded.audio->channels[c][i]) * scale) != in[c][i]) return false;
    return true;
}

} // namespace

TEST(flacwriter, sixteen_and_twenty_four_bit_stereo_and_mono_decode_sample_for_sample)
{
    for (const int bits : {16, 24})
        for (const bool stereo : {true, false}) {
            const auto in = testSignal(bits, 50000, stereo);                    // 12 frames, the last short
            CHECK(decodesExactly(in, bits, 48000.0));
        }
    CHECK(decodesExactly(testSignal(16, 4096, true), 16, 44100.0));            // exactly one frame
    CHECK(decodesExactly(testSignal(24, 5, true), 24, 96000.0));               // shorter than a minimum block
}

TEST(flacwriter, it_compresses_and_silence_costs_almost_nothing)
{
    const auto music = testSignal(16, 48000 * 4, true);
    const auto bytes = audiofile::encodeFlac(music, 48000.0, 16);
    CHECK(bytes.size() < music[0].size() * 4 * 7 / 10);                        // under 70 % of the WAV data
    const std::vector<std::vector<std::int32_t>> quiet(2, std::vector<std::int32_t>(48000 * 4, 0));
    CHECK(audiofile::encodeFlac(quiet, 48000.0, 16).size() < 2000);
}

TEST(flacwriter, a_flac_export_holds_the_same_samples_as_a_16_bit_wav)
{
    std::vector<std::vector<float>> song(2, std::vector<float>(30000));
    for (std::size_t i = 0; i < song[0].size(); ++i) {
        song[0][i] = float(0.7 * std::sin(i * 0.02));
        song[1][i] = float(1.4 * std::sin(i * 0.005));                          // clips at full scale
    }
    song[0][10] = NAN;
    const auto file = std::filesystem::temp_directory_path() / ("chaosmaker-flacwriter-" + std::to_string(getpid()) + ".flac");
    audiofile::writeFlac(file.string(), song, 48000.0, 16);
    const auto decoded = audiofile::readFlac(file.string());
    std::filesystem::remove(file);
    const auto expected = audiofile::toIntegers(song, 16);
    CHECK(decoded.md5Checked && decoded.audio->frames == 30000);
    bool same = true;
    for (std::size_t c = 0; c < 2; ++c)
        for (std::size_t i = 0; i < 30000; ++i)
            same = same && std::lround(double(decoded.audio->channels[c][i]) * 32768.0) == expected[c][i];
    CHECK(same);
    bool refused = false;                                                     // out of range for 16 bits
    try { audiofile::encodeFlac({{40000}}, 48000.0, 16); } catch (const std::runtime_error&) { refused = true; }
    CHECK(refused);
}
