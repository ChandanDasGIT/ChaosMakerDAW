#include "instruments/strings/stringslibrary.h"

#include "common/audiofile/wavreader.h"
#include "instruments/common/samplekits.h"
#include "instruments/common/sampler/sampler.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <regex>
#include <set>

namespace strings {

namespace fs = std::filesystem;

namespace {

constexpr const char* SectionFolders[SectionCount] = {
    "Violin Section", "Viola Section", "Cello Section", "Solo Contrabass", "Solo Violin"};
constexpr const char* ArticulationFolders[SectionCount][ArticulationCount] = {
    {"susVib", "Spic", "Pizz", "Trem"},
    {"susvib", "spic", "pizz", "trem"},
    {"susvib", "spic", "pizzT", "trem"},
    {"SusVib", "Spic", "Pizz", "Trem"},
    {"Arco Vib", "spic", "Pizz", "Trem"},
};
constexpr const char* ArticulationNames[ArticulationCount] = {"sustain", "spiccato", "pizzicato", "tremolo"};

int pitchClass(char letter, bool sharp) noexcept
{
    static constexpr int classes[7] = {9, 11, 0, 2, 4, 5, 7};   // A B C D E F G
    return (classes[letter - 'A'] + (sharp ? 1 : 0)) % 12;
}

// RMS of each block of `block` frames, all channels together.
std::vector<double> blockLevels(const AudioData& audio, std::int64_t block)
{
    std::vector<double> levels(std::size_t(audio.frames / block), 0.0);
    for (std::size_t b = 0; b < levels.size(); ++b) {
        double sum = 0.0;
        for (const auto& channel : audio.channels)
            for (std::int64_t i = std::int64_t(b) * block; i < std::int64_t(b + 1) * block; ++i)
                sum += double(channel[std::size_t(i)]) * channel[std::size_t(i)];
        levels[b] = std::sqrt(sum / double(block * std::int64_t(audio.channels.size())));
    }
    return levels;
}

// How alike the frames before `a` and before `b` are (-1..1), over `length` frames, all channels.
double likeness(const AudioData& audio, std::int64_t a, std::int64_t b, std::int64_t length)
{
    double ab = 0.0, aa = 0.0, bb = 0.0;
    for (const auto& channel : audio.channels)
        for (std::int64_t i = 0; i < length; ++i) {
            const double x = channel[std::size_t(a - length + i)], y = channel[std::size_t(b - length + i)];
            ab += x * y; aa += x * x; bb += y * y;
        }
    return aa > 0.0 && bb > 0.0 ? ab / std::sqrt(aa * bb) : 0.0;
}

} // namespace

std::string findFolder()
{
    const auto kits = samplekits::folder();
    return kits.empty() ? std::string() : (fs::path(kits) / KitFolder).string();
}

std::string setFolder(Section section, Articulation articulation)
{
    return std::string("Strings/") + SectionFolders[int(section)] + "/" + ArticulationFolders[int(section)][int(articulation)];
}

int octaveShift(Section section, Articulation articulation) noexcept
{
    const bool namedRight = section == Section::SoloViolin
                         && (articulation == Articulation::Sustain || articulation == Articulation::Pizzicato);
    return namedRight ? 0 : 12;
}

std::vector<Sample> findSamples(const std::string& folder, Section section, Articulation articulation)
{
    std::vector<Sample> samples;
    if (folder.empty()) return samples;
    const fs::path dir = fs::path(folder) / setFolder(section, articulation);
    std::error_code error;
    if (!fs::is_directory(dir, error)) return samples;

    // <note>_<loudness>[_<round robin>].wav: loudness v1..v3 or p / f; round robin rr1, RR1 or 1.
    static const std::regex name(R"(_([A-G])(#?)(-?[0-9])_(?:v([0-9])|(p|f))(?:_(?:rr|RR)?([0-9]))?\.wav$)");
    struct Found { int key, rank, take; std::string path; };
    std::vector<Found> found;
    for (const auto& entry : fs::directory_iterator(dir, error)) {
        if (!entry.is_regular_file(error)) continue;
        const std::string file = entry.path().filename().string();
        std::smatch m;
        if (!std::regex_search(file, m, name)) continue;
        const int key = pitchClass(m[1].str()[0], m[2].matched && m[2].length() > 0)
                      + 12 * (std::stoi(m[3].str()) + 1) + octaveShift(section, articulation);
        const int rank = m[4].matched ? std::stoi(m[4].str()) : (m[5].str() == "p" ? 1 : 2);
        const int take = m[6].matched ? std::stoi(m[6].str()) : 1;
        if (key < 0 || key > 127) continue;
        found.push_back({key, rank, take, entry.path().string()});
    }
    // In name order, so the takes and duplicates come out the same on every system.
    std::sort(found.begin(), found.end(), [](const Found& a, const Found& b) {
        return std::tie(a.key, a.rank, a.take, a.path) < std::tie(b.key, b.rank, b.take, b.path);
    });
    found.erase(std::unique(found.begin(), found.end(), [](const Found& a, const Found& b) {
        return a.key == b.key && a.rank == b.rank && a.take == b.take;
    }), found.end());

    const bool held = isHeld(articulation);
    for (std::size_t i = 0; i < found.size();) {
        // One key: its softest and loudest recordings (a middle one is left out).
        std::size_t end = i;
        while (end < found.size() && found[end].key == found[i].key) ++end;
        const int soft = found[i].rank, loud = found[end - 1].rank;
        const std::vector<int> ranks = soft == loud ? std::vector<int>{soft} : std::vector<int>{soft, loud};
        for (std::size_t layer = 0; layer < ranks.size(); ++layer) {
            std::vector<const Found*> takes;
            for (std::size_t j = i; j < end; ++j)
                if (found[j].rank == ranks[layer]) takes.push_back(&found[j]);
            if (held && takes.size() > 1) takes.resize(1);
            for (std::size_t t = 0; t < takes.size(); ++t)
                samples.push_back({takes[t]->key, int(layer), int(t) + 1, int(takes.size()), takes[t]->path});
        }
        i = end;
    }
    return samples;
}

LoopedSample makeLoop(std::shared_ptr<const AudioData> audio)
{
    LoopedSample out{SampleAudio::from(audio), false, 0, 0};
    if (!audio || audio->channels.empty() || audio->frames <= 0) return out;
    for (const auto& channel : audio->channels)
        if (std::int64_t(channel.size()) < audio->frames) return out;
    const double rate = audio->sampleRate;
    const std::int64_t block = std::max<std::int64_t>(1, std::int64_t(rate * 0.02));
    const auto levels = blockLevels(*audio, block);
    if (levels.size() < 10) return out;

    // The steady part: after the bow's start, up to where the level falls 3 dB under the note's
    // own (the median of everything above -12 dB of its peak) as the bow lifts.
    const double peak = *std::max_element(levels.begin(), levels.end());
    std::vector<double> body;
    for (const double l : levels) if (l >= peak * 0.25) body.push_back(l);
    if (body.empty() || peak <= 0.0) return out;
    std::nth_element(body.begin(), body.begin() + std::ptrdiff_t(body.size() / 2), body.end());
    const double level = body[body.size() / 2];
    std::size_t first = std::size_t(0.6 * rate / double(block)), last = levels.size();
    while (first < levels.size() && levels[first] < level * 0.7) ++first;
    while (last > first && levels[last - 1] < level * 0.7) --last;
    const std::int64_t steadyStart = std::int64_t(first) * block;
    const std::int64_t steadyEnd = std::int64_t(last) * block - 2 * block;     // a little before the fall
    const std::int64_t steady = steadyEnd - steadyStart;
    if (steady < std::int64_t(1.5 * rate)) return out;                        // too short: plays to its end

    // Where the loop starts and ends: the recording's own level drifts as the players bow, so
    // pick the pair whose levels (200 ms around each) match best, among loops of 1.5 s or more
    // with their end in the last second of the steady part; a longer loop wins a near tie.
    const auto blocksPer = [&](double seconds) { return std::max<std::int64_t>(1, std::int64_t(seconds * rate / double(block))); };
    const std::int64_t span = blocksPer(0.2);
    const auto levelAt = [&](std::int64_t b) {           // mean of `span` blocks from b, in dB
        double sum = 0.0;
        for (std::int64_t i = b; i < b + span; ++i) sum += levels[std::size_t(i)];
        return 20.0 * std::log10(std::max(sum / double(span), 1e-9));
    };
    const std::int64_t firstBlock = std::int64_t(first), lastBlock = steadyEnd / block;
    const std::int64_t minLength = blocksPer(1.5), maxLength = blocksPer(5.0);
    double bestScore = 1e9;
    std::int64_t startBlock = -1, endBlock = -1;
    for (std::int64_t e = lastBlock; e >= std::max(firstBlock + minLength, lastBlock - blocksPer(1.0)); --e) {
        const std::int64_t length = std::min(maxLength, e - firstBlock);
        const std::int64_t fadeBlocks = std::min(length / 4, blocksPer(0.6));
        const std::int64_t before = e - fadeBlocks - span;    // the level the fade leaves from
        if (before < firstBlock) continue;
        const double endLevel = levelAt(before);
        for (std::int64_t b = std::max(firstBlock + fadeBlocks, e - maxLength); b + minLength <= e; ++b) {
            if (b + span > e) break;
            const double score = std::abs(levelAt(b) - endLevel) - 0.1 * double(e - b) / double(maxLength);
            if (score < bestScore) { bestScore = score; startBlock = b; endBlock = e; }
        }
    }
    if (startBlock < 0) return out;
    const std::int64_t loopEnd = endBlock * block - 1;                        // the last frame played
    std::int64_t loopStart = startBlock * block;
    const std::int64_t fade = std::min<std::int64_t>((loopEnd + 1 - loopStart) / 4, std::int64_t(0.6 * rate));
    // Nudge the start (by up to 15 ms) to where the sound is most like the end's, so the
    // crossfade joins like with like.
    const std::int64_t reach = std::int64_t(0.015 * rate), window = std::int64_t(0.04 * rate);
    double best = -2.0;
    std::int64_t bestStart = loopStart;
    for (std::int64_t s = loopStart - reach; s <= loopStart + reach; ++s) {
        if (s - window < fade || s - fade < 0) continue;
        const double like = likeness(*audio, s, loopEnd + 1, window);
        if (like > best) { best = like; bestStart = s; }
    }
    loopStart = bestStart;
    if (loopStart - fade < 0 || loopStart >= loopEnd) return out;

    // The kept copy ends at the loop; its last `fade` frames turn into the frames before the
    // start, so playing on from the start continues the sound. Sounds that are much alike fade
    // with equal gain, others with equal power (no dip in the middle).
    auto copy = std::make_shared<AudioData>();
    copy->sampleRate = rate;
    copy->frames = loopEnd + 1;
    copy->path = audio->path;
    const bool alike = best > 0.6;
    for (const auto& channel : audio->channels) {
        std::vector<float> data(channel.begin(), channel.begin() + std::ptrdiff_t(loopEnd + 1));
        for (std::int64_t i = 0; i < fade; ++i) {
            const double t = double(i + 1) / double(fade);
            const double in = alike ? t : std::sin(t * 1.5707963267948966);
            const double out = alike ? 1.0 - t : std::cos(t * 1.5707963267948966);
            const std::size_t at = std::size_t(loopEnd + 1 - fade + i);
            data[at] = float(channel[at] * out + channel[std::size_t(loopStart - fade + i)] * in);
        }
        copy->channels.push_back(std::move(data));
    }
    out.audio = SampleAudio::from(*copy);
    out.looping = true;
    out.loopStart = loopStart;
    out.loopEnd = loopEnd;
    return out;
}

std::vector<SampleZone> buildZones(const ArticulationSamples& samples, Articulation articulation,
                                   int role, const Settings& in)
{
    const Settings settings = sanitize(in);
    const bool held = isHeld(articulation);
    const bool blend = held && settings.modWheel;
    std::vector<SampleZone> zones;
    if (role == 1 && !blend) return zones;

    const double cutoff = brightnessCutoff(settings.brightness);
    auto curve = std::make_shared<SampleZone::VelocityCurve>();
    const double range = dynamicsRangeDb(settings.dynamics);
    for (int v = 0; v < 128; ++v)
        (*curve)[std::size_t(v)] = float(std::pow(10.0, range * (1.0 - double(v) / 127.0) / 20.0));

    for (int s = 0; s < SectionCount; ++s) {
        const auto& section = settings.sections[std::size_t(s)];
        const auto& set = samples[std::size_t(s)];
        if (!section.on || set.empty()) continue;
        // Each recorded note covers the keys nearer to it than to its neighbours; the top one
        // reaches Stretch semitones higher.
        std::vector<int> keys;
        for (const auto& l : set) keys.push_back(l.sample.key);
        std::sort(keys.begin(), keys.end());
        keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
        std::set<int> twoLayers;
        for (const auto& l : set) if (l.sample.layer == 1) twoLayers.insert(l.sample.key);

        for (const auto& l : set) {
            if (!l.audio.audio) continue;
            const int key = l.sample.key;
            const bool single = !twoLayers.count(key);
            if (blend && !single && l.sample.layer != role) continue;
            const auto at = std::size_t(std::lower_bound(keys.begin(), keys.end(), key) - keys.begin());
            SampleZone zone;
            zone.audio = l.audio.audio;
            zone.rootKey = key;
            zone.loKey = at == 0 ? std::min(key, std::max(LowestKeys[s], key - Stretch)) : (keys[at - 1] + key) / 2 + 1;
            zone.hiKey = at + 1 == keys.size() ? std::min(127, key + Stretch) : (key + keys[at + 1]) / 2;
            if (blend || single) { zone.loVelocity = 0; zone.hiVelocity = 127; }
            else if (l.sample.layer == 0) { zone.loVelocity = 0; zone.hiVelocity = LoudVelocity - 1; }
            else { zone.loVelocity = LoudVelocity; zone.hiVelocity = 127; }
            zone.roundRobinLength = l.sample.roundRobins;
            zone.roundRobinPosition = l.sample.roundRobin;
            zone.looping = l.audio.looping;
            zone.loopStart = l.audio.loopStart;
            zone.loopEnd = l.audio.loopEnd;
            zone.oneShot = !held;
            zone.attack = held ? float(attackSeconds(settings.attack)) : 0.0f;
            zone.release = !held ? 0.05f
                         : settings.sustain ? float(settings.sustainSeconds)
                         : float(releaseSeconds(settings.release));
            zone.offSeconds = 0.05f;
            zone.velocityCurve = curve;
            zone.volumeDb = float(TrimDb + settings.volumeDb + section.levelDb);
            if (cutoff > 0.0) zone.cutoffHz = float(cutoff);
            zones.push_back(std::move(zone));
        }
    }
    return zones;
}

Player::Player()
{
    for (auto& pair : samplers)
        for (auto& sampler : pair) {
            sampler = std::make_shared<Sampler>();
            sampler->setPolyphony(96);
        }
}

Library::Library(std::string folder)
    : m_folder(std::move(folder)), m_worker([this] { run(); }) {}

Library::~Library()
{
    {
        std::lock_guard lock(m_mutex);
        m_stop = true;
    }
    m_wake.notify_all();
    if (m_worker.joinable()) m_worker.join();
}

std::shared_ptr<Library> Library::shared()
{
    static std::mutex mutex;
    static std::shared_ptr<Library> library;
    std::lock_guard lock(mutex);
    if (!library) library = std::make_shared<Library>(findFolder());
    return library;
}

void Library::request(std::weak_ptr<Player> player, const Settings& settings)
{
    {
        std::lock_guard lock(m_mutex);
        const auto same = std::find_if(m_tracks.begin(), m_tracks.end(), [&player](const Track& t) {
            return !t.player.owner_before(player) && !player.owner_before(t.player);
        });
        if (same == m_tracks.end()) m_tracks.push_back({std::move(player), sanitize(settings), 0, true});
        else { same->settings = sanitize(settings); same->built = 0; same->dirty = true; }
    }
    m_wake.notify_all();
}

void Library::poke()
{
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

bool Library::loaded(Articulation articulation) const
{
    std::lock_guard lock(m_mutex);
    return (m_loaded >> int(articulation)) & 1u;
}

unsigned Library::pending(const Track& track) const
{
    const auto player = track.player.lock();
    if (!player) return 0;
    const unsigned needed = (1u << track.settings.articulation) | player->wanted.load(std::memory_order_relaxed);
    return needed & ~track.built;
}

void Library::waitUntilIdle()
{
    std::unique_lock lock(m_mutex);
    m_idle.wait(lock, [this] {
        if (m_busy) return false;
        return std::none_of(m_tracks.begin(), m_tracks.end(), [this](const Track& t) { return pending(t) != 0; });
    });
}

bool Library::load(Articulation articulation)
{
    const int a = int(articulation);
    ArticulationSamples set;
    bool any = false;
    for (int s = 0; s < SectionCount; ++s) {
        const auto found = findSamples(m_folder, Section(s), articulation);
        if (found.empty()) continue;
        if (!any) {
            std::lock_guard lock(m_mutex);
            m_state = State::Loading;
            m_message = std::string("Loading the strings (") + ArticulationNames[a] + ")...";
            any = true;
        }
        for (const auto& sample : found) {
            std::shared_ptr<const AudioData> audio;
            try {
                audio = audiofile::readWav(sample.path).audio;
            } catch (const std::exception&) {
                continue;                                   // a damaged file: that note is left out
            }
            set[std::size_t(s)].push_back({sample, isHeld(articulation) ? makeLoop(audio) : LoopedSample{SampleAudio::from(audio), false, 0, 0}});
        }
    }
    m_samples[std::size_t(a)] = std::move(set);
    std::lock_guard lock(m_mutex);
    m_loaded |= 1u << a;
    if (!any) m_missing |= 1u << a;
    return any;
}

bool Library::work()
{
    // What the tracks need now, in one look; the settings are copied with it.
    struct Need { std::shared_ptr<Player> player; Settings settings; unsigned build; };
    std::vector<Need> needs;
    {
        std::lock_guard lock(m_mutex);
        std::erase_if(m_tracks, [](const Track& t) { return t.player.expired(); });
        for (auto& t : m_tracks) {
            const unsigned build = pending(t);
            if (build) needs.push_back({t.player.lock(), t.settings, build});
        }
    }
    if (needs.empty()) return false;
    for (const auto& need : needs) {
        for (int a = 0; a < ArticulationCount; ++a) {
            if (!((need.build >> a) & 1u)) continue;
            bool have;
            {
                std::lock_guard lock(m_mutex);
                have = (m_loaded >> a) & 1u;
            }
            if (!have) load(Articulation(a));
            for (int role = 0; role < 2; ++role) {
                auto& sampler = need.player->samplers[std::size_t(a)][std::size_t(role)];
                sampler->stageZones(buildZones(m_samples[std::size_t(a)], Articulation(a), role, need.settings));
                sampler->collectRetired();
            }
        }
        std::lock_guard lock(m_mutex);
        for (auto& t : m_tracks)
            if (t.player.lock() == need.player && t.settings == need.settings) t.built |= need.build;
    }
    std::lock_guard lock(m_mutex);
    // Not found: every set read so far was missing (the kit is not there).
    const bool kitMissing = m_folder.empty() || (m_loaded != 0 && (m_loaded & ~m_missing) == 0);
    if (kitMissing) {
        m_state = State::Missing;
        m_message = m_folder.empty()
            ? "Strings not found: put the VS Chamber Orchestra 2 strings in " + samplekits::userFolder() + "/" + KitFolder
            : "Strings not found: no VS Chamber Orchestra 2 strings in " + m_folder;
    } else {
        m_state = State::Ready;
        m_message.clear();
    }
    return true;
}

void Library::run()
{
    for (;;) {
        {
            std::unique_lock lock(m_mutex);
            m_wake.wait_for(lock, std::chrono::milliseconds(50), [this] {
                return m_stop || std::any_of(m_tracks.begin(), m_tracks.end(), [this](const Track& t) { return pending(t) != 0; });
            });
            if (m_stop) return;
            m_busy = true;
        }
        work();
        {
            std::lock_guard lock(m_mutex);
            m_busy = false;
        }
        m_idle.notify_all();
    }
}

} // namespace strings
