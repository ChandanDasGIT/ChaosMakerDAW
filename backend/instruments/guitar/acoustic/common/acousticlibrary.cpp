#include "instruments/guitar/acoustic/common/acousticlibrary.h"

#include "common/audiofile/wavreader.h"
#include "instruments/common/samplekits.h"
#include "instruments/common/sampler/sampler.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace acousticguitar {

namespace fs = std::filesystem;

namespace {

std::string noteName(int key)
{
    static const char* names[12] = {"C", "Cs", "D", "Ds", "E", "F", "Fs", "G", "Gs", "A", "As", "B"};
    return std::string(names[key % 12]) + std::to_string(key / 12 - 1);
}

std::string sampleFile(const Layout& l, int string, int layer, int key)
{
    return std::string(l.prefix) + "_String" + StringNames[string] + "_" + l.layers[layer] + "_" + noteName(key) + "_01.wav";
}

} // namespace

std::string findFolder(const Layout& layout)
{
    const auto kits = samplekits::folder();
    return kits.empty() ? std::string() : (fs::path(kits) / layout.folder).string();
}

int firstPositionString(int key) noexcept
{
    const int highE = StringCount - 1;
    if (key >= OpenKeys[highE]) return key - OpenKeys[highE] <= HighestFret ? highE : -1;
    for (int s = 0; s < highE; ++s)
        if (key >= OpenKeys[s] && key - OpenKeys[s] <= 4) return s;
    return -1;
}

std::vector<Pick> findPicks(const Layout& l, const std::string& folder)
{
    std::vector<Pick> picks;
    if (folder.empty()) return picks;
    std::error_code error;
    const int lowest = OpenKeys[0], highest = OpenKeys[StringCount - 1] + HighestFret;
    for (int key = lowest; key <= highest; ++key) {
        // The first-position string, then the others from the nearest outwards.
        std::vector<int> order;
        const int first = firstPositionString(key);
        if (first >= 0) order.push_back(first);
        for (int d = 1; d < StringCount; ++d)
            for (const int s : {first + d, first - d})
                if (s >= 0 && s < StringCount && key >= OpenKeys[s] && key - OpenKeys[s] <= HighestFret) order.push_back(s);
        for (const int s : order) {
            std::vector<Pick> layers;
            for (int layer = 0; layer < 3; ++layer) {
                const fs::path path = fs::path(folder) / sampleFile(l, s, layer, key);
                if (!fs::is_regular_file(path, error)) break;
                layers.push_back({key, layer, s, layer == 0 ? 0 : l.hiVelocity[layer - 1] + 1, l.hiVelocity[layer], path.string()});
            }
            if (layers.size() == 3) {
                picks.insert(picks.end(), layers.begin(), layers.end());
                break;
            }
        }
    }
    return picks;
}

std::vector<SampleZone> buildZones(const std::vector<Pick>& picks, const Settings& in,
                                   const std::map<std::string, std::shared_ptr<const SampleAudio>>& audio,
                                   bool stringGroups)
{
    const Settings settings = sanitize(in);
    const double cutoff = brightnessCutoff(settings.brightness);
    const float release = float(releaseSeconds(settings.release));
    // Softer is quieter over the whole range: the layers change the tone, this the level.
    auto curve = std::make_shared<SampleZone::VelocityCurve>();
    const double range = dynamicsRangeDb(settings.dynamics);
    for (int v = 0; v < 128; ++v)
        (*curve)[std::size_t(v)] = float(std::pow(10.0, range * (1.0 - double(v) / 127.0) / 20.0));

    std::vector<SampleZone> zones;
    zones.reserve(picks.size());
    for (const auto& pick : picks) {
        const auto found = audio.find(pick.path);
        if (found == audio.end() || !found->second) continue;
        SampleZone zone;
        zone.audio = found->second;
        zone.loKey = zone.hiKey = zone.rootKey = pick.key;
        zone.loVelocity = pick.loVelocity;
        zone.hiVelocity = pick.hiVelocity;
        if (stringGroups) zone.group = zone.offBy = pick.string + 1;   // one note at a time on each string
        zone.release = release;
        zone.offSeconds = 0.03f;
        zone.velocityCurve = curve;
        zone.volumeDb = float(TrimDb + settings.volumeDb);
        if (cutoff > 0.0) zone.cutoffHz = float(cutoff);
        zones.push_back(std::move(zone));
    }
    return zones;
}

Library::Library(const Layout& layout, std::string folder)
    : m_layout(layout), m_folder(std::move(folder)), m_worker([this] { run(); }) {}

Library::~Library()
{
    {
        std::lock_guard lock(m_mutex);
        m_stop = true;
    }
    m_wake.notify_all();
    if (m_worker.joinable()) m_worker.join();
}

std::shared_ptr<Library> Library::shared(const Layout& layout)
{
    static std::mutex mutex;
    static std::map<const Layout*, std::shared_ptr<Library>> libraries;
    std::lock_guard lock(mutex);
    auto& library = libraries[&layout];
    if (!library) library = std::make_shared<Library>(layout, findFolder(layout));
    return library;
}

void Library::request(std::weak_ptr<Sampler> target, const Settings& settings, bool stringGroups)
{
    {
        std::lock_guard lock(m_mutex);
        const auto same = [&target](const Job& job) {
            return !job.target.owner_before(target) && !target.owner_before(job.target);
        };
        std::erase_if(m_jobs, same);
        m_jobs.push_back({std::move(target), settings, stringGroups});
    }
    m_wake.notify_all();
}

Library::State Library::state() const
{
    std::lock_guard lock(m_mutex);
    return m_state;
}

std::string Library::message() const
{
    std::lock_guard lock(m_mutex);
    return m_message;
}

void Library::waitUntilIdle()
{
    std::unique_lock lock(m_mutex);
    m_idle.wait(lock, [this] { return m_jobs.empty() && !m_busy; });
}

bool Library::load()
{
    auto picks = findPicks(m_layout, m_folder);
    if (picks.empty()) {
        std::lock_guard lock(m_mutex);
        m_state = State::Missing;
        m_message = m_folder.empty()
            ? std::string("Guitar not found: put ") + m_layout.name + " in " + samplekits::userFolder() + "/" + m_layout.folder
            : std::string("Guitar not found: no ") + m_layout.name + " samples in " + m_folder;
        return false;
    }
    {
        std::lock_guard lock(m_mutex);
        m_state = State::Loading;
        m_message = "Loading the guitar...";
    }
    for (const auto& pick : picks) {
        if (m_audio.count(pick.path)) continue;
        std::shared_ptr<const SampleAudio> audio;
        try {
            audio = SampleAudio::from(audiofile::readWav(pick.path).audio);
        } catch (const std::exception&) {
            audio = nullptr;                                // a damaged file: that note is left out
        }
        m_audio[pick.path] = std::move(audio);
    }
    m_picks = std::move(picks);
    m_loaded = true;
    return true;
}

void Library::run()
{
    for (;;) {
        Job job;
        {
            std::unique_lock lock(m_mutex);
            m_wake.wait(lock, [this] { return m_stop || !m_jobs.empty(); });
            if (m_stop) return;
            job = std::move(m_jobs.front());
            m_jobs.pop_front();
            m_busy = true;
        }
        if ((m_loaded || load()) && !job.target.expired()) {
            auto zones = buildZones(m_picks, job.settings, m_audio, job.stringGroups);
            if (auto sampler = job.target.lock()) {
                sampler->stageZones(std::move(zones));
                sampler->collectRetired();
            }
            std::lock_guard lock(m_mutex);
            m_state = State::Ready;
            m_message.clear();
        }
        {
            std::lock_guard lock(m_mutex);
            m_busy = false;
        }
        m_idle.notify_all();
    }
}

} // namespace acousticguitar
