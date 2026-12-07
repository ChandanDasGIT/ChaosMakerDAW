#include "testkit.h"
#include "instruments/common/instrumentfactory.h"
#include "instruments/common/samplekits.h"
#include "instruments/common/sampler/sampler.h"
#include "instruments/guitar/acoustic/common/acousticguitar.h"
#include "instruments/guitar/acoustic/common/acousticjson.h"
#include "instruments/guitar/acoustic/nylon/nylonguitar.h"
#include "instruments/guitar/acoustic/steel/steelguitar.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

void put16(std::vector<std::uint8_t>& b, std::uint32_t v) { b.push_back(std::uint8_t(v)); b.push_back(std::uint8_t(v >> 8)); }
void put32(std::vector<std::uint8_t>& b, std::uint32_t v) { put16(b, v & 0xFFFF); put16(b, v >> 16); }
void tag(std::vector<std::uint8_t>& b, const char* t) { b.insert(b.end(), t, t + 4); }

// A mono 16-bit WAV at half level.
void writeWav(const fs::path& path, int frames)
{
    std::vector<std::uint8_t> b;
    tag(b, "RIFF"); put32(b, 36 + std::uint32_t(frames) * 2); tag(b, "WAVE");
    tag(b, "fmt "); put32(b, 16); put16(b, 1); put16(b, 1); put32(b, 48000); put32(b, 96000); put16(b, 2); put16(b, 16);
    tag(b, "data"); put32(b, std::uint32_t(frames * 2));
    for (int i = 0; i < frames; ++i) put16(b, 16384u);
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
}

const acousticguitar::Layout& testLayout()
{
    static const acousticguitar::Layout layout{"Test/Guitar", "Test Guitar", "INSTest", {"Soft", "Mid", "Hard"}, {40, 90, 127}};
    return layout;
}

// A few notes laid out like the Meta libraries. A2 (45) only on the low E string (its first-
// position string, A, is missing); B2 (47) on the A string; D3 (50) has only two takes on the
// D string, so it comes from the A string.
struct FakeGuitar {
    fs::path folder;
    explicit FakeGuitar(const char* name) : folder(fs::temp_directory_path() / (std::string("chaosmaker-guitar-") + name))
    {
        fs::remove_all(folder);
        const auto put = [this](const char* string, const char* note, std::initializer_list<const char*> layers) {
            for (const char* layer : layers)
                writeWav(folder / (std::string("INSTest_String") + string + "_" + layer + "_" + note + "_01.wav"), 48000);
        };
        put("LowE", "A2", {"Soft", "Mid", "Hard"});
        put("A", "B2", {"Soft", "Mid", "Hard"});
        put("D", "D3", {"Soft", "Mid"});
        put("A", "D3", {"Soft", "Mid", "Hard"});
    }
    ~FakeGuitar() { fs::remove_all(folder); }
};

std::vector<float> block(AcousticGuitar& g, std::vector<MidiEvent> events)
{
    std::vector<float> l(256, 0.0f), r(256, 0.0f);
    float* ch[2] = {l.data(), r.data()};
    MidiBuffer midi;
    for (const auto& e : events) midi.add(e);
    ProcessContext c;
    c.audio = {ch, 2, 256};
    c.midi = &midi;
    c.sampleRate = 48000.0;
    g.process(c);
    return l;
}

float peak(const std::vector<float>& v)
{
    float p = 0.0f;
    for (const float x : v) p = std::max(p, std::abs(x));
    return p;
}

int sounding(const AcousticGuitar& g)
{
    int n = 0;
    for (const auto& v : g.sampler().voices()) n += v.active() && !v.fading();
    return n;
}

} // namespace

TEST(acousticguitar, a_note_plays_where_a_hand_in_first_position_would_play_it)
{
    using acousticguitar::firstPositionString;
    CHECK(firstPositionString(40) == 0 && firstPositionString(44) == 0);      // low E, frets 0-4
    CHECK(firstPositionString(45) == 1 && firstPositionString(49) == 1);      // A
    CHECK(firstPositionString(50) == 2 && firstPositionString(55) == 3);      // D, G
    CHECK(firstPositionString(59) == 3);                                       // B3: G string, fret 4
    CHECK(firstPositionString(60) == 4 && firstPositionString(63) == 4);      // B string
    CHECK(firstPositionString(64) == 5 && firstPositionString(85) == 5);      // high E up to fret 21
    CHECK(firstPositionString(39) == -1 && firstPositionString(86) == -1);
}

TEST(acousticguitar, samples_are_picked_by_string_and_strength_with_the_nearest_string_as_fallback)
{
    FakeGuitar fake("picks");
    const auto picks = acousticguitar::findPicks(testLayout(), fake.folder.string());
    CHECK(picks.size() == 9);
    std::set<std::pair<int, int>> keyString;
    for (const auto& p : picks) keyString.insert({p.key, p.string});
    CHECK(keyString == (std::set<std::pair<int, int>>{{45, 0}, {47, 1}, {50, 1}}));
    // The layers split the velocities with no gap: 0-40, 41-90, 91-127.
    for (const auto& p : picks) {
        if (p.key != 47) continue;
        CHECK((p.layer == 0 && p.loVelocity == 0 && p.hiVelocity == 40) || (p.layer == 1 && p.loVelocity == 41 && p.hiVelocity == 90)
              || (p.layer == 2 && p.loVelocity == 91 && p.hiVelocity == 127));
    }
    CHECK(acousticguitar::findPicks(testLayout(), "").empty());
    CHECK(acousticguitar::findPicks(testLayout(), "/nonexistent/chaosmaker/guitar").empty());
}

TEST(acousticguitar, zones_take_the_settings_and_one_string_plays_one_note)
{
    FakeGuitar fake("zones");
    const auto picks = acousticguitar::findPicks(testLayout(), fake.folder.string());
    std::map<std::string, std::shared_ptr<const SampleAudio>> audio;
    AudioData decoded;
    decoded.frames = 10; decoded.channels = {std::vector<float>(10, 0.5f)};
    const auto data = SampleAudio::from(decoded);
    for (const auto& p : picks) audio[p.path] = data;
    audio[picks[0].path] = nullptr;                                  // an unreadable file: left out

    acousticguitar::Settings s;
    s.volumeDb = -3.0; s.brightness = 0.5; s.release = 1.0; s.dynamics = 1.0;
    const auto zones = acousticguitar::buildZones(picks, s, audio);
    CHECK(zones.size() == picks.size() - 1);
    for (const auto& z : zones) {
        CHECK(z.loKey == z.hiKey && z.rootKey == z.loKey);
        CHECK(z.group >= 1 && z.group <= 6 && z.offBy == z.group);
        CHECK_NEAR(z.release, 3.0, 1e-4);
        CHECK_NEAR(z.volumeDb, acousticguitar::TrimDb - 3.0, 1e-5);
        CHECK_NEAR(z.cutoffHz, 1000.0 * std::pow(20.0, 0.5), 1e-2);
        CHECK(z.velocityCurve && std::abs((*z.velocityCurve)[127] - 1.0f) < 1e-6f);
        CHECK(std::abs((*z.velocityCurve)[0] - 0.1f) < 1e-4f);    // 20 dB quieter at the softest
    }
    // Defaults: as recorded, a short release, half the dynamics.
    const auto plain = acousticguitar::buildZones(picks, {}, audio);
    CHECK(plain[0].cutoffHz == 0.0f);
    CHECK_NEAR(plain[0].release, 0.05 * std::sqrt(60.0), 1e-4);
    CHECK(std::abs((*plain[0].velocityCurve)[0] - std::pow(10.0f, -0.5f)) < 1e-4f);
}

TEST(acousticguitar, settings_stay_in_range_and_round_trip_through_json)
{
    acousticguitar::Settings s;
    s.volumeDb = 99.0; s.brightness = -1.0; s.release = std::nan(""); s.dynamics = 2.0;
    const auto clean = acousticguitar::sanitize(s);
    CHECK(clean.volumeDb == acousticguitar::MaxVolumeDb && clean.brightness == 0.0);
    CHECK(clean.release == acousticguitar::DefaultRelease && clean.dynamics == 1.0);

    acousticguitar::Settings t;
    t.volumeDb = -6.5; t.brightness = 0.25; t.release = 0.75; t.dynamics = 0.1;
    acousticguitar::Settings back;
    std::string error;
    CHECK(persistence::acousticjson::fromJson(persistence::acousticjson::toJson(t), back, error) && back == t);
    CHECK(persistence::acousticjson::fromJson(nlohmann::json::object(), back, error) && back == acousticguitar::Settings{});
    CHECK(!persistence::acousticjson::fromJson({{"release", 2.0}}, back, error) && !error.empty());
    CHECK(!persistence::acousticjson::fromJson({{"volume", "loud"}}, back, error));
    CHECK(!persistence::acousticjson::fromJson(nlohmann::json::array(), back, error));

    // The bend range: 2 semitones in older files, 0 to 12, saved.
    CHECK(acousticguitar::Settings{}.bendSemitones == 2);
    s = {};
    s.bendSemitones = 40;
    CHECK(acousticguitar::sanitize(s).bendSemitones == 12);
    s.bendSemitones = -3;
    CHECK(acousticguitar::sanitize(s).bendSemitones == 0);
    t.bendSemitones = 0;
    CHECK(persistence::acousticjson::toJson(t)["bendRange"] == 0);
    CHECK(persistence::acousticjson::fromJson(persistence::acousticjson::toJson(t), back, error) && back == t && back.bendSemitones == 0);
    CHECK(!persistence::acousticjson::fromJson({{"bendRange", 13}}, back, error));
    CHECK(!persistence::acousticjson::fromJson({{"bendRange", 1.5}}, back, error));

    // Sustain: off in older files, saved, a true or false only.
    CHECK(!acousticguitar::Settings{}.sustain);
    t.sustain = true;
    CHECK(persistence::acousticjson::toJson(t)["sustain"] == true);
    CHECK(persistence::acousticjson::fromJson(persistence::acousticjson::toJson(t), back, error) && back.sustain);
    CHECK(!persistence::acousticjson::fromJson({{"sustain", 1}}, back, error));
}

TEST(acousticguitar, sustain_holds_the_pedal_down_whatever_comes_in)
{
    AcousticGuitar guitar(steelguitar::TypeId, nullptr, true, false);
    guitar.prepare(48000.0, 256);
    std::vector<float> l(256), r(256);
    float* ch[2] = {l.data(), r.data()};
    const auto block = [&](std::initializer_list<MidiEvent> events) {
        MidiBuffer midi;
        for (const auto& e : events) midi.add(e);
        ProcessContext c;
        c.audio = {ch, 2, 256};
        c.midi = &midi;
        c.sampleRate = 48000.0;
        guitar.process(c);
    };
    block({});
    CHECK(guitar.sampler().controller(64) == 0);                           // off: no pedal
    block({{0, 0xB0, 64, 127}});
    CHECK(guitar.sampler().controller(64) == 127);                         // a keyboard's pedal still works
    block({{0, 0xB0, 64, 0}});
    CHECK(guitar.sampler().controller(64) == 0);
    acousticguitar::Settings s;
    s.sustain = true;
    guitar.setSettings(s);
    block({});
    CHECK(guitar.sampler().controller(64) >= 64);                          // held down
    block({{0, 0xB0, 64, 0}});
    CHECK(guitar.sampler().controller(64) >= 64);                          // a pedal let up does not lift it
    s.sustain = false;
    guitar.setSettings(s);
    block({});
    CHECK(guitar.sampler().controller(64) == 0);                           // the keyboard's pedal is up
}

TEST(acousticguitar, the_instrument_loads_plays_and_a_new_note_on_a_string_stops_the_old_one)
{
    FakeGuitar fake("instrument");
    auto library = std::make_shared<acousticguitar::Library>(testLayout(), fake.folder.string());
    AcousticGuitar g("steelguitar", library);
    g.prepare(48000.0, 256);
    library->waitUntilIdle();
    CHECK(library->state() == acousticguitar::Library::State::Ready && library->message().empty());
    CHECK(g.typeId() == "steelguitar");

    CHECK(peak(block(g, {{0, 0x90, 47, 100}})) > 0.05f);            // B2 on the A string
    CHECK(g.sampler().zones().size() == 9);
    CHECK(sounding(g) == 1);
    block(g, {{0, 0x90, 50, 100}});                                 // D3, also on the A string
    CHECK(sounding(g) == 1);
    block(g, {{0, 0x90, 45, 100}});                                 // A2 on the low E string
    CHECK(sounding(g) == 2);

    acousticguitar::Settings s;
    s.volumeDb = -12.0;
    g.setSettings(s);
    library->waitUntilIdle();
    block(g, {});
    CHECK(g.settings().volumeDb == -12.0);
    CHECK_NEAR(g.sampler().zones().zone(0).volumeDb, acousticguitar::TrimDb - 12.0, 1e-5);

    // The bend range reaches the sampler at once, without new zones; the wheel then bends.
    CHECK(g.sampler().bendRange() == 2.0f);
    s.bendSemitones = 5;
    g.setSettings(s);
    CHECK(g.sampler().bendRange() == 5.0f && g.settings().bendSemitones == 5);
    block(g, {{0, 0xE0, 0x7F, 0x7F}});
    CHECK(g.sampler().bend() > 0.99f);
    s.bendSemitones = 0;
    g.setSettings(s);
    CHECK(g.sampler().bendRange() == 0.0f);
}

TEST(acousticguitar, a_missing_guitar_says_where_it_looked_and_stays_silent)
{
    auto library = std::make_shared<acousticguitar::Library>(testLayout(), "/nonexistent/chaosmaker/guitar");
    AcousticGuitar g("nylonguitar", library);
    g.prepare(48000.0, 256);
    library->waitUntilIdle();
    CHECK(library->state() == acousticguitar::Library::State::Missing);
    CHECK(library->message().find("Test Guitar") != std::string::npos);
    CHECK(library->message().find("/nonexistent/chaosmaker/guitar") != std::string::npos);
    CHECK(peak(block(g, {{0, 0x90, 47, 100}})) == 0.0f);
}

TEST(acousticguitar, steel_and_nylon_are_separate_instruments_with_their_own_samples)
{
    const auto steel = createInstrument("Acoustic Guitar");
    const auto nylon = createInstrument("Nylon Guitar");
    CHECK(steel && steel->typeId() == steelguitar::TypeId);
    CHECK(nylon && nylon->typeId() == nylonguitar::TypeId);
    CHECK(steelguitar::library() != nylonguitar::library());
    CHECK(std::string(steelguitar::layout().folder) == "AcousticGuitar/MetaSteelGuitar");
    CHECK(std::string(nylonguitar::layout().folder) == "AcousticGuitar/MetaNylonGuitar");

    // With the real libraries in the sample kits: every note of each guitar is found, three
    // takes each (steel E2-C6, nylon E2-B5).
    const auto kits = samplekits::folder();
    for (const auto* layout : {&steelguitar::layout(), &nylonguitar::layout()}) {
        const fs::path folder = fs::path(kits) / layout->folder;
        if (kits.empty() || !fs::is_directory(folder)) continue;
        const auto picks = acousticguitar::findPicks(*layout, folder.string());
        std::set<int> keys;
        for (const auto& p : picks) keys.insert(p.key);
        const int highest = layout == &steelguitar::layout() ? 84 : 83;
        CHECK(*keys.begin() == 40 && *keys.rbegin() == highest);
        CHECK(int(keys.size()) == highest - 40 + 1 && picks.size() == keys.size() * 3);
    }
}
