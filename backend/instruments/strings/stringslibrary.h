#pragma once
#include "instruments/strings/stringssettings.h"
#include "instruments/common/sampler/samplezone.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class Sampler;

// The Strings' samples (VS Chamber Orchestra 2 Community Edition, CC0), read once and shared by
// every Strings track. Each articulation of each section is a folder of recordings named
// <...>_<note><octave>_<loudness>[_<round robin>].wav; the loudness is v1 / v2 / v3 or p / f.
// Most sets name middle C "C3", so their notes sound an octave above the name; the solo
// violin's sustain and pizzicato name it C4 (both measured on every file).
//
// Held notes (sustain, tremolo) have no loop in the files, so one is made when a sample is read:
// in the steady part before the bow lifts, with the end crossfaded into the start. The copy
// kept ends at the loop, which also leaves out the recorded release.
//
// An articulation's samples are read the first time a track needs it (its page choice or a key
// switch), on the library's one background thread; until then its notes are silent.
namespace strings {

// Where the strings are looked for; empty when no sample kits folder is found.
std::string findFolder();
constexpr const char* KitFolder = "Strings/VSCO2CE";
// The folder of one section's articulation inside the kit folder, e.g. "Strings/Violin Section/susVib".
std::string setFolder(Section section, Articulation articulation);
// How far the set's notes sound above their names, in semitones (12 or 0).
int octaveShift(Section section, Articulation articulation) noexcept;

// One recording: `key` as it sounds, `layer` 0 the softest of the note .. 1 the loudest.
struct Sample {
    int key = 0;
    int layer = 0;
    int roundRobin = 1, roundRobins = 1;
    std::string path;
};
// The samples of one set in `folder` (the kit folder). Held articulations use one take of each
// note and loudness. Empty when the set has none.
std::vector<Sample> findSamples(const std::string& folder, Section section, Articulation articulation);

// A held sample made loopable: `audio` ends at loopEnd (included), whose last frames are
// crossfaded into the frames before loopStart.
struct LoopedSample {
    std::shared_ptr<const SampleAudio> audio;
    bool looping = false;
    std::int64_t loopStart = 0, loopEnd = 0;
};
LoopedSample makeLoop(std::shared_ptr<const AudioData> audio);

// Highest note a set's top sample is stretched to: this many semitones above it.
constexpr int Stretch = 5;
// Each section's lowest open string; a set whose lowest recording is higher reaches down to it
// (the bass's sustain starts at F#1, its E string is E1).
constexpr int LowestKeys[SectionCount] = {55, 48, 36, 28, 55};
// Velocities from here up play the loud recording (when the mod wheel does not blend them).
constexpr int LoudVelocity = 80;
// Level trim on every zone, so the five sections on one chord leave headroom.
constexpr double TrimDb = -10.0;

// What the library keeps of one sample.
struct Loaded {
    Sample sample;
    LoopedSample audio;
};
// Sounds of one articulation, by section; empty sections are missing from the kit.
using ArticulationSamples = std::array<std::vector<Loaded>, SectionCount>;

// The zones one sampler plays: `role` 0 is the soft (or only) sampler, 1 the loud one, which
// has zones only for held notes with the mod wheel on.
std::vector<SampleZone> buildZones(const ArticulationSamples& samples, Articulation articulation,
                                   int role, const Settings& settings);

// The samplers one Strings track plays through, one soft / loud pair per articulation.
struct Player {
    std::array<std::array<std::shared_ptr<Sampler>, 2>, ArticulationCount> samplers;
    std::atomic<unsigned> wanted{0};      // articulations asked for by key switches (audio thread)
    Player();
};

class Library {
public:
    enum class State { Idle, Loading, Ready, Missing };

    explicit Library(std::string folder);
    ~Library();
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;

    // The library every Strings track uses, made on first use with findFolder().
    static std::shared_ptr<Library> shared();

    // The track's samplers get zones for these settings: its page's articulation and those its
    // key switches asked for, read first when needed. A newer request for the same player
    // replaces one not handled yet.
    void request(std::weak_ptr<Player> player, const Settings& settings);
    // A key switch set a bit in player->wanted: look again soon (any thread but the audio one;
    // the audio thread's bits are seen within 50 ms anyway).
    void poke();

    State state() const;
    std::string message() const;          // loading, or where the samples were looked for
    std::string folder() const { return m_folder; }
    bool loaded(Articulation articulation) const;
    void waitUntilIdle();                 // tests: every request and wanted articulation handled

private:
    struct Track {
        std::weak_ptr<Player> player;
        Settings settings;
        unsigned built = 0;               // articulations with zones for these settings
        bool dirty = true;
    };
    void run();
    bool work();                          // one pass; true when something was done
    bool load(Articulation articulation); // worker thread
    unsigned pending(const Track& track) const;

    const std::string m_folder;
    mutable std::mutex m_mutex;
    std::condition_variable m_wake, m_idle;
    std::vector<Track> m_tracks;
    bool m_busy = false, m_stop = false;
    State m_state = State::Idle;
    std::string m_message;
    unsigned m_loaded = 0, m_missing = 0; // articulations read / found empty
    std::array<ArticulationSamples, ArticulationCount> m_samples;   // worker thread writes
    std::thread m_worker;                 // last: started when everything above exists
};

} // namespace strings
