#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Writes a FLAC file, written from the format description (no library): a STREAMINFO block with
// the MD5 of the samples, then fixed-size frames of 4096 samples. Each channel of a frame is
// stored the cheapest of four ways (constant, verbatim, fixed prediction of order 0..4, or LPC
// up to order 8 with 15-bit coefficients), its residual Rice-coded in partitions; stereo frames
// pick the cheapest of left/right, left/side, side/right and mid/side. Lossless: a decoder gives
// back exactly the whole-number samples encoded. 16-bit files are dithered as WAV 16-bit is
// (toIntegers), so the two hold the same samples. Runs off the audio thread; throws
// std::runtime_error with a message a user can read.
namespace audiofile {

// `channels`: 1 or 2 planar channels of the same length. `bits`: 16 or 24.
void writeFlac(const std::string& path, const std::vector<std::vector<float>>& channels, double sampleRate,
               int bits, std::uint32_t ditherSeed = 0x2545F491u);
// The same from whole-number samples (each within `bits`), into memory.
std::vector<std::uint8_t> encodeFlac(const std::vector<std::vector<std::int32_t>>& samples, double sampleRate,
                                     int bits);

} // namespace audiofile
