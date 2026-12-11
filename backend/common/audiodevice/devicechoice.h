#pragma once

#include <string>
#include <string_view>
#include <vector>

// Which system devices and JACK ports the app offers and connects, from what pactl and JACK
// report, and the audio status texts.
namespace devicechoice {

// Why pactl failed, in a few plain words for the status strip (its own text names library calls).
std::string soundServerReason(std::string_view pactlError);
// The input port to start on: one named for an instrument or guitar, else the first.
int preferredInput(const std::vector<std::string>& ports);

// `pactl -f json list sinks`: the output devices, and which one is the default (else the first).
struct Sink {
    std::string name, description;
};
std::vector<Sink> parseSinks(std::string_view json);
int defaultSink(const std::vector<Sink>& sinks, std::string_view defaultName);

// `pactl -f json list sources`: the real inputs (no monitors) that have a JACK capture port.
struct InputDevice {
    std::string description, port;
};
std::vector<InputDevice> inputDevices(std::string_view json, const std::vector<std::string>& inputPorts);

// A device's left and right JACK playback ports ("" when none).
struct PortPair {
    std::string left, right;
};
PortPair outputPorts(std::string_view description, const std::vector<std::string>& ports);

struct Status {
    bool monitor = false, inputConnected = false, outputConnected = false;
    std::string error, input, output;
};
// A JACK port's device: "Scarlett Solo:capture_MONO" -> "Scarlett Solo".
std::string deviceName(std::string_view port);
std::string audioStatus(const Status& status);

std::string audioUnavailable(std::string_view error);
std::string inputFailed(std::string_view error);
std::string outputChangeFailed(std::string_view pactlError);
std::string listOutputsFailed(std::string_view pactlError);
std::string outputFailed(std::string_view error);
std::string trackInputUnavailable(std::string_view port);
std::string trackInputFailed(std::string_view error);
inline constexpr std::string_view NoInputPorts = "JACK is running, but no input ports were found.";
inline constexpr std::string_view NoOutputDevices = "No system output devices found.";
inline constexpr std::string_view PactlMissing = "pactl is unavailable; system output devices cannot be listed.";
inline constexpr std::string_view PactlMissingForChange = "pactl is unavailable; cannot change the system output device.";
inline constexpr std::string_view NotStarted = "Audio not started.";
inline constexpr std::string_view NoPlaybackPorts = "System output changed, but no matching JACK playback ports were found.";

} // namespace devicechoice
