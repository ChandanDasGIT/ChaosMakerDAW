#pragma once
#include "instruments/guitar/acoustic/common/acousticsettings.h"
#include "instruments/common/sampler/samplezone.h"

#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class Sampler;

// A sampled acoustic guitar's samples, read once and shared by every track of that guitar (the
// steel-string and the nylon-string guitar each give their Layout). Every note of the guitar was recorded on each string
// that reaches it, at three strengths; a note plays where a guitarist's hand would be in first
// position (the lowest string that reaches it by the fourth fret, the high E from E4 up). A
// note on a string stops the note already ringing on that string, as on a real guitar.
//
// The folder is found as the piano's (see pianolibrary.h). Loading and every rebuild for new
// settings run on one background thread; finished zones go to the track's sampler with
// Sampler::stageZones(). The sustain pedal (CC 64) keeps let-go notes ringing.
namespace acousticguitar {

// How one guitar's samples are named and split: files are
// <prefix>_String<string>_<layer>_<note>_01.wav, e.g. INSGuitarSteel_StringA_Vel01_As2_01.wav.
struct Layout {
    const char* folder;                   // inside the sample kits, e.g. "AcousticGuitar/MetaSteelGuitar"
    const char* name;                     // "Meta Steel Guitar", for messages
    const char* prefix;
    const char* layers[3];                // soft, medium, hard
    int hiVelocity[3];                    // the top of each layer's velocity range
};

// Level trim on every zone, so a strummed chord leaves headroom (Settings::volumeDb on top).
constexpr double TrimDb = -6.0;

// Open strings, low E to high E (MIDI keys), and their names in the sample files.
constexpr int StringCount = 6;
constexpr int OpenKeys[StringCount] = {40, 45, 50, 55, 59, 64};
constexpr const char* StringNames[StringCount] = {"LowE", "A", "D", "G", "B", "HighE"};
constexpr int HighestFret = 21;

// Where a guitar's samples are looked for; empty when no sample kits folder is found.
std::string findFolder(const Layout& layout);

// One recorded note the guitar plays: `key` at strength `layer` (0 soft .. 2 hard) on `string`.
struct Pick {
    int key = 0, layer = 0, string = 0;
    int loVelocity = 0, hiVelocity = 127;
    std::string path;
};
// The string that plays `key` in first position, or -1 when no string reaches it.
int firstPositionString(int key) noexcept;
// The sample for each key and layer found in `folder`: the first-position string, else the
// nearest string that has the note. Empty when the folder holds none of the guitar's samples.
std::vector<Pick> findPicks(const Layout& layout, const std::string& folder);

// The zones for these picks and settings; `audio` gives each pick's decoded sample (null: the
// pick is left out). Without `stringGroups` a note does not stop the one on its sample's string:
// for a player that knows its own strings (the Chords track's shapes).
std::vector<SampleZone> buildZones(const std::vector<Pick>& picks, const Settings& settings,
                                   const std::map<std::string, std::shared_ptr<const SampleAudio>>& audio,
                                   bool stringGroups = true);

class Library {
public:
    enum class State { Idle, Loading, Ready, Missing };

    Library(const Layout& layout, std::string folder);
    ~Library();
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;

    // The library every track of this guitar uses, made on first use with findFolder().
    // `layout` lives as long as the program (each guitar's own constant).
    static std::shared_ptr<Library> shared(const Layout& layout);

    // Builds zones for `settings` in the background and stages them on `target` if it still
    // exists. A newer request for the same target replaces one not started yet.
    void request(std::weak_ptr<Sampler> target, const Settings& settings, bool stringGroups = true);

    State state() const;
    std::string message() const;          // loading, or where the samples were looked for
    std::string folder() const { return m_folder; }
    const Layout& layout() const { return m_layout; }
    void waitUntilIdle();                 // tests: every request handled

private:
    struct Job {
        std::weak_ptr<Sampler> target;
        Settings settings;
        bool stringGroups = true;
    };
    void run();
    bool load();                          // worker thread, once

    const Layout& m_layout;
    const std::string m_folder;
    mutable std::mutex m_mutex;
    std::condition_variable m_wake, m_idle;
    std::deque<Job> m_jobs;
    bool m_busy = false, m_stop = false;
    State m_state = State::Idle;
    std::string m_message;
    bool m_loaded = false;
    std::vector<Pick> m_picks;            // worker thread only after loading
    std::map<std::string, std::shared_ptr<const SampleAudio>> m_audio;
    std::thread m_worker;                 // last: started when everything above exists
};

} // namespace acousticguitar
