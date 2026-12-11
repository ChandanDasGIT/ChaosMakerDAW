#pragma once

#include <cstdint>
#include <string>
#include <string_view>

// The status line's readouts: buffer size / latency, xruns, and its one-line message.
// Pure C++; invalid values (no device yet) render as an em dash.
namespace statusstrip {
// "128 smp · 2.7 ms" (one buffer of audio).
std::string buffer(int frames, double hz);
// "Buffer 128 frames = 2.67 ms at 48 kHz", plus " (64 requested)" when JACK runs another size.
std::string bufferTooltip(int frames, int requestedFrames, double hz);
// "0 xruns", "1 xrun", "12 xruns".
std::string xruns(std::uint64_t count);
std::string xrunTooltip(std::uint64_t count);
// The text on one line: line breaks (with the space around them) become " · ".
std::string oneLine(std::string_view text);

// The message the line shows: the newest of the device status and the app's messages.
class StatusLine {
public:
    // A device status replaces the line only when it changed.
    void status(std::string_view text);
    // An app message ("Project saved") always replaces it, even when it repeats; "" is ignored.
    void notice(std::string_view text);
    std::string text() const { return oneLine(m_shown); }

private:
    std::string m_status, m_shown;
};
}
