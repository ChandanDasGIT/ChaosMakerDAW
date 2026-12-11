#include "common/audiodevice/devicechoice.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>

namespace devicechoice {

namespace {

std::string lower(std::string_view s)
{
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return out;
}
bool contains(std::string_view s, std::string_view part) { return lower(s).find(lower(part)) != std::string::npos; }
bool startsWith(std::string_view s, std::string_view part) { return lower(s).rfind(lower(part), 0) == 0; }
bool endsWith(std::string_view s, std::string_view part)
{
    return s.size() >= part.size() && lower(s.substr(s.size() - part.size())) == lower(part);
}
std::string trimmed(std::string_view s)
{
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) return {};
    return std::string(s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1));
}
std::string text(const nlohmann::json& o, const char* key)
{
    const auto it = o.find(key);
    return it != o.end() && it->is_string() ? it->get<std::string>() : std::string();
}

} // namespace

std::string soundServerReason(std::string_view pactlError)
{
    const std::string_view e = pactlError;
    if (e.find("Connection refused") != e.npos || e.find("Connection failure") != e.npos || e.find("pa_context_connect") != e.npos)
        return "the system sound server (PipeWire or PulseAudio) is not running";
    if (e.find("No such entity") != e.npos) return "that device is no longer connected";
    if (e.find("Access denied") != e.npos) return "the system sound server refused access";
    std::size_t start = 0;
    while (start <= e.size()) {
        const auto end = e.find('\n', start);
        auto line = trimmed(e.substr(start, end == e.npos ? e.npos : end - start));
        while (!line.empty() && line.back() == '.') line.pop_back();
        if (!line.empty()) return line;
        if (end == e.npos) break;
        start = end + 1;
    }
    return "no reason was given";
}

int preferredInput(const std::vector<std::string>& ports)
{
    for (std::size_t i = 0; i < ports.size(); ++i)
        if (contains(ports[i], "inst") || contains(ports[i], "guitar")) return int(i);
    return 0;
}

std::vector<Sink> parseSinks(std::string_view json)
{
    std::vector<Sink> out;
    const auto sinks = nlohmann::json::parse(json, nullptr, false);
    if (!sinks.is_array()) return out;
    for (const auto& sink : sinks) {
        if (!sink.is_object()) continue;
        const auto name = text(sink, "name");
        if (name.empty()) continue;
        const auto description = text(sink, "description");
        out.push_back({name, description.empty() ? name : description});
    }
    return out;
}

int defaultSink(const std::vector<Sink>& sinks, std::string_view defaultName)
{
    for (std::size_t i = 0; i < sinks.size(); ++i)
        if (sinks[i].name == defaultName) return int(i);
    return 0;
}

std::vector<InputDevice> inputDevices(std::string_view json, const std::vector<std::string>& inputPorts)
{
    std::vector<InputDevice> out;
    const auto sources = nlohmann::json::parse(json, nullptr, false);
    if (!sources.is_array()) return out;
    for (const auto& source : sources) {
        if (!source.is_object()) continue;
        const auto name = text(source, "name");
        const auto monitor = source.find("monitor_of_sink");
        if (name.empty() || endsWith(name, ".monitor")
            || (monitor != source.end() && monitor->is_number() && monitor->get<double>() >= 0))
            continue;
        const auto description = text(source, "description");
        if (description.empty() || contains(description, "monitor of")) continue;
        const auto prefix = description + ':';
        std::string port;
        for (const auto& candidate : inputPorts) {
            if (!startsWith(candidate, prefix)) continue;
            if (port.empty() || contains(candidate, "capture")) {
                port = candidate;
                if (contains(candidate, "capture")) break;
            }
        }
        if (!port.empty()) out.push_back({description, port});
    }
    return out;
}

PortPair outputPorts(std::string_view description, const std::vector<std::string>& ports)
{
    const auto prefix = std::string(description) + ':';
    PortPair pair;
    for (const auto& port : ports) {
        if (!startsWith(port, prefix)) continue;
        if (contains(port, "playback_FL") || endsWith(port, "playback_1")) pair.left = port;
        else if (contains(port, "playback_FR") || endsWith(port, "playback_2")) pair.right = port;
    }
    return pair;
}

std::string deviceName(std::string_view port)
{
    return std::string(port.substr(0, port.find(':')));
}

std::string audioStatus(const Status& s)
{
    if (!s.error.empty()) return s.error;
    const std::string route = deviceName(s.input) + " → " + deviceName(s.output);
    if (s.monitor && s.inputConnected && s.outputConnected) return "Monitoring · " + route;
    if (s.monitor) return "Monitor armed · select a connected input and output.";
    if (s.inputConnected && s.outputConnected) return "Connected · " + route;
    return "Choose an input on a track and an output in Preferences.";
}

std::string audioUnavailable(std::string_view error) { return "Audio unavailable · " + std::string(error); }
std::string inputFailed(std::string_view error) { return "Input connection failed · " + std::string(error); }
std::string outputChangeFailed(std::string_view e) { return "Could not change the output device · " + soundServerReason(e) + "."; }
std::string listOutputsFailed(std::string_view e) { return "Could not list the output devices · " + soundServerReason(e) + "."; }
std::string outputFailed(std::string_view error) { return "JACK output connection failed · " + std::string(error); }
std::string trackInputUnavailable(std::string_view port) { return "Track input is unavailable · " + std::string(port); }
std::string trackInputFailed(std::string_view error) { return "Track input connection failed · " + std::string(error); }

} // namespace devicechoice
