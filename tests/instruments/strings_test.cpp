#include "testkit.h"
#include "common/persistence/projectdocument.h"
#include "common/session/project.h"
#include "common/trackEffectsPanel/effectchain.h"
#include "instruments/common/instrumentcatalog.h"
#include "instruments/common/instrumentfactory.h"
#include "instruments/common/sampler/sampler.h"
#include "instruments/strings/strings.h"
#include "instruments/strings/stringsjson.h"
#include "instruments/strings/stringslibrary.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using strings::Articulation;
using strings::Section;

void put16(std::vector<std::uint8_t>& b, std::uint32_t v) { b.push_back(std::uint8_t(v)); b.push_back(std::uint8_t(v >> 8)); }
void put32(std::vector<std::uint8_t>& b, std::uint32_t v) { put16(b, v & 0xFFFF); put16(b, v >> 16); }
void tag(std::vector<std::uint8_t>& b, const char* t) { b.insert(b.end(), t, t + 4); }

// A mono 16-bit WAV at 48 kHz: a sine at half level for `seconds`, then a 0.5 s fade to silence.
void writeWav(const fs::path& path, double seconds, double hz = 220.0)
{
    const int steady = int(seconds * 48000), tail = 24000, frames = steady + tail;
    std::vector<std::uint8_t> b;
    tag(b, "RIFF"); put32(b, 36 + std::uint32_t(frames) * 2); tag(b, "WAVE");
    tag(b, "fmt "); put32(b, 16); put16(b, 1); put16(b, 1); put32(b, 48000); put32(b, 96000); put16(b, 2); put16(b, 16);
    tag(b, "data"); put32(b, std::uint32_t(frames * 2));
    for (int i = 0; i < frames; ++i) {
        const double gain = i < steady ? 0.5 : 0.5 * (1.0 - double(i - steady) / tail);
        put16(b, std::uint16_t(std::int16_t(std::lround(32767.0 * gain * std::sin(2.0 * M_PI * hz * i / 48000.0)))));
    }
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
}

// A few sets laid out like VS Chamber Orchestra 2 CE (folder and file names as there).
struct FakeKit {
    fs::path folder;
    explicit FakeKit(const char* name) : folder(fs::temp_directory_path() / (std::string("chaosmaker-strings-") + name))
    {
        fs::remove_all(folder);
        const fs::path s = folder / "Strings";
        for (const char* f : {"VlnEns_susVib_G2_v1.wav", "VlnEns_susVib_G2_v2.wav", "VlnEns_susVib_D3_v1.wav", "VlnEns_susVib_D3_v2.wav"})
            writeWav(s / "Violin Section/susVib" / f, 3.0);
        // C1 has three loudness levels (v1 and v3 kept) and a second take of v3 (left out).
        for (const char* f : {"susvib_C1_v1_1.wav", "susvib_C1_v2_1.wav", "susvib_C1_v3_1.wav", "susvib_C1_v3_2.wav", "susvib_G1_v1_1.wav"})
            writeWav(s / "Cello Section/susvib" / f, 3.0);
        for (const char* f : {"VlnEns_Pizz_G2_v1_rr1.wav", "VlnEns_Pizz_G2_v1_rr2.wav", "VlnEns_Pizz_G2_v2_rr1.wav", "VlnEns_Pizz_G2_v2_rr2.wav"})
            writeWav(s / "Violin Section/Pizz" / f, 0.3);
        for (const char* f : {"LLVln_ArcoVib_G3_p.wav", "LLVln_ArcoVib_G3_f.wav", "not-a-sample.txt", "LLVln_ArcoVib_notes.wav"})
            writeWav(s / "Solo Violin/Arco Vib" / f, 3.0);
    }
    ~FakeKit() { fs::remove_all(folder); }
};

std::vector<float> block(Strings& g, std::vector<MidiEvent> events, int frames = 256)
{
    std::vector<float> l(std::size_t(frames), 0.0f), r(std::size_t(frames), 0.0f);
    float* ch[2] = {l.data(), r.data()};
    MidiBuffer midi;
    for (const auto& e : events) midi.add(e);
    ProcessContext c;
    c.audio = {ch, 2, frames};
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

int sounding(const Sampler& s)
{
    int n = 0;
    for (const auto& v : s.voices()) n += v.active() && !v.fading();
    return n;
}

int held(const Sampler& s)
{
    int n = 0;
    for (const auto& v : s.voices()) n += v.active() && !v.releasing();
    return n;
}

std::map<int, std::vector<strings::Sample>> byKey(const std::vector<strings::Sample>& samples)
{
    std::map<int, std::vector<strings::Sample>> out;
    for (const auto& s : samples) out[s.key].push_back(s);
    return out;
}

} // namespace

TEST(strings, file_names_give_the_sounding_note_its_loudness_and_its_takes)
{
    FakeKit kit("names");
    const std::string folder = kit.folder.string();
    // The ensembles' notes sound an octave above their names; the solo violin's sustain does not.
    CHECK(strings::octaveShift(Section::Violins, Articulation::Sustain) == 12);
    CHECK(strings::octaveShift(Section::SoloViolin, Articulation::Sustain) == 0);
    CHECK(strings::octaveShift(Section::SoloViolin, Articulation::Pizzicato) == 0);
    CHECK(strings::octaveShift(Section::SoloViolin, Articulation::Tremolo) == 12);

    const auto violins = byKey(strings::findSamples(folder, Section::Violins, Articulation::Sustain));
    CHECK(violins.size() == 2 && violins.count(55) && violins.count(62));   // G3, D4
    for (const auto& [key, takes] : violins) {
        CHECK(takes.size() == 2);
        std::set<int> layers;
        for (const auto& t : takes) { layers.insert(t.layer); CHECK(t.roundRobins == 1); }
        CHECK(layers == (std::set<int>{0, 1}));
    }
    // Softest and loudest of three levels, one take each for a held articulation.
    const auto cellos = byKey(strings::findSamples(folder, Section::Cellos, Articulation::Sustain));
    CHECK(cellos.size() == 2 && cellos.count(36) && cellos.count(43));
    CHECK(cellos.at(36).size() == 2);
    for (const auto& t : cellos.at(36))
        CHECK((t.layer == 0 && t.path.find("_v1_1") != std::string::npos) || (t.layer == 1 && t.path.find("_v3_1") != std::string::npos));
    CHECK(cellos.at(43).size() == 1 && cellos.at(43)[0].layer == 0);       // one level only
    // Short notes keep their round robins.
    const auto pizz = strings::findSamples(folder, Section::Violins, Articulation::Pizzicato);
    CHECK(pizz.size() == 4);
    for (const auto& p : pizz) CHECK(p.key == 55 && p.roundRobins == 2 && (p.roundRobin == 1 || p.roundRobin == 2));
    // p / f names, no octave shift; other files in the folder are ignored.
    const auto solo = strings::findSamples(folder, Section::SoloViolin, Articulation::Sustain);
    CHECK(solo.size() == 2);
    for (const auto& s : solo) CHECK(s.key == 55 && (s.layer == 1) == (s.path.find("_f.wav") != std::string::npos));

    CHECK(strings::findSamples(folder, Section::Violas, Articulation::Sustain).empty());
    CHECK(strings::findSamples("", Section::Violins, Articulation::Sustain).empty());
    CHECK(strings::findSamples("/nonexistent/chaosmaker/strings", Section::Violins, Articulation::Sustain).empty());
}

TEST(strings, a_held_sample_gets_a_seamless_loop_in_its_steady_part)
{
    auto audio = std::make_shared<AudioData>();
    audio->sampleRate = 48000.0;
    const int steady = 4 * 48000, tail = 24000;
    audio->frames = steady + tail;
    std::vector<float> wave(std::size_t(audio->frames));
    for (int i = 0; i < audio->frames; ++i)
        wave[std::size_t(i)] = float((i < steady ? 0.5 : 0.5 * (1.0 - double(i - steady) / tail)) * std::sin(2.0 * M_PI * 220.0 * i / 48000.0));
    audio->channels = {wave, wave};

    const auto looped = strings::makeLoop(audio);
    CHECK(looped.looping && looped.audio);
    if (!looped.looping) return;
    // The loop sits in the steady part and the copy ends with it (the fall, from 3 dB down, is
    // left out: the fade reaches that 0.15 s into it).
    CHECK(looped.loopStart > 48000 * 0.6 && looped.loopEnd < steady + 0.15 * 48000 && looped.loopStart < looped.loopEnd);
    CHECK(looped.loopEnd - looped.loopStart >= 48000);
    CHECK(looped.audio->frames == looped.loopEnd + 1 && looped.audio->channelCount() == 2);
    // Playing on from the end into the start is no bigger a step than the wave itself takes.
    const auto& data = looped.audio->pcmFloat.at(0);              // crossfaded: kept as float
    const double maxStep = 0.5 * 2.0 * M_PI * 220.0 / 48000.0;
    CHECK(std::abs(data[std::size_t(looped.loopStart)] - data[std::size_t(looped.loopEnd)]) <= maxStep * 1.5);
    // ... and the level stays even through the crossfade.
    float lowest = 1.0f;
    for (std::int64_t i = looped.loopEnd - 4800; i <= looped.loopEnd; i += 1)
        if (i % 218 == 0) lowest = std::min(lowest, std::abs(data[std::size_t(i)]));
    double rms = 0.0;
    for (std::int64_t i = looped.loopEnd - 4800; i <= looped.loopEnd; ++i) rms += double(data[std::size_t(i)]) * data[std::size_t(i)];
    CHECK_NEAR(std::sqrt(rms / 4801.0), 0.5 / std::sqrt(2.0), 0.02);

    // Too short for a loop: it plays to its end.
    auto shortOne = std::make_shared<AudioData>();
    shortOne->sampleRate = 48000.0; shortOne->frames = 48000; shortOne->channels = {std::vector<float>(48000, 0.25f)};
    const auto plain = strings::makeLoop(shortOne);
    CHECK(!plain.looping && plain.audio && plain.audio->frames == 48000 && plain.audio->pcm16.size() == 1);
    CHECK(!strings::makeLoop(nullptr).looping);
}

TEST(strings, zones_cover_the_keys_split_the_loudness_and_take_the_settings)
{
    FakeKit kit("zones");
    strings::ArticulationSamples sustain, pizz;
    AudioData decoded;
    decoded.frames = 10; decoded.channels = {std::vector<float>(10, 0.5f)};
    const auto data = SampleAudio::from(decoded);
    for (int s = 0; s < strings::SectionCount; ++s) {
        for (const auto& sample : strings::findSamples(kit.folder.string(), Section(s), Articulation::Sustain))
            sustain[std::size_t(s)].push_back({sample, {data, true, 2, 8}});
        for (const auto& sample : strings::findSamples(kit.folder.string(), Section(s), Articulation::Pizzicato))
            pizz[std::size_t(s)].push_back({sample, {data, false, 0, 0}});
    }

    strings::Settings s;
    const auto zones = strings::buildZones(sustain, Articulation::Sustain, 0, s);
    // Violins (2 notes x 2 levels) and cellos (C2 x 2, G2 x 1); the solo violin is off at first.
    CHECK(zones.size() == 7);
    std::map<int, std::pair<int, int>> range;                  // root -> keys, violins only
    for (const auto& z : zones) {
        CHECK(z.looping && z.loopStart == 2 && z.loopEnd == 8 && !z.oneShot);
        CHECK_NEAR(z.volumeDb, strings::TrimDb, 1e-5);
        CHECK(z.cutoffHz == 0.0f && z.attack == 0.0f);
        CHECK_NEAR(z.release, strings::releaseSeconds(strings::DefaultRelease), 1e-5);
        if (z.rootKey >= 55) range[z.rootKey] = {z.loKey, z.hiKey};
        // Two levels split at LoudVelocity; a note with one level takes every velocity.
        if (z.rootKey == 43) CHECK(z.loVelocity == 0 && z.hiVelocity == 127);
        else CHECK((z.loVelocity == 0 && z.hiVelocity == strings::LoudVelocity - 1) || (z.loVelocity == strings::LoudVelocity && z.hiVelocity == 127));
    }
    // G3 from itself up to halfway to D4; D4 on, and Stretch semitones above the top note.
    CHECK(range[55] == (std::pair<int, int>{55, 58}) && range[62] == (std::pair<int, int>{59, 62 + strings::Stretch}));
    // The cellos' lowest note is their C string: nothing below it.
    for (const auto& z : zones) if (z.rootKey == 36) CHECK(z.loKey == 36);
    CHECK(strings::buildZones(sustain, Articulation::Sustain, 1, s).empty());     // no loud sampler

    // The mod wheel: each sampler gets one level over every velocity.
    s.modWheel = true;
    const auto soft = strings::buildZones(sustain, Articulation::Sustain, 0, s);
    const auto loud = strings::buildZones(sustain, Articulation::Sustain, 1, s);
    CHECK(soft.size() == 4 && loud.size() == 4);              // G2 (one level) is in both
    for (const auto& z : soft) CHECK(z.loVelocity == 0 && z.hiVelocity == 127);
    // ... but not for short notes.
    CHECK(strings::buildZones(pizz, Articulation::Pizzicato, 1, s).empty());

    // Sections on and off, their levels, tone and bowing.
    s = {};
    s.sections[std::size_t(Section::Cellos)].on = false;
    s.sections[std::size_t(Section::Violins)].levelDb = -6.0;
    s.sections[std::size_t(Section::SoloViolin)].on = true;
    s.volumeDb = 3.0; s.brightness = 0.5; s.attack = 1.0; s.release = 1.0;
    const auto shaped = strings::buildZones(sustain, Articulation::Sustain, 0, s);
    CHECK(shaped.size() == 6);
    for (const auto& z : shaped) {
        CHECK(z.rootKey == 55 || z.rootKey == 62);
        const bool soloViolin = z.audio == data && z.loKey == 55 && z.hiKey == 55 + strings::Stretch;
        if (!soloViolin) CHECK_NEAR(z.volumeDb, strings::TrimDb + 3.0 - 6.0, 1e-5);
        CHECK_NEAR(z.attack, 1.5, 1e-5);
        CHECK_NEAR(z.release, 3.0, 1e-4);
        CHECK_NEAR(z.cutoffHz, 1000.0 * std::pow(20.0, 0.5), 1e-2);
    }
    // Short notes play to their end and alternate takes.
    const auto plucks = strings::buildZones(pizz, Articulation::Pizzicato, 0, {});
    CHECK(plucks.size() == 4);
    for (const auto& z : plucks) CHECK(z.oneShot && !z.looping && z.attack == 0.0f && z.roundRobinLength == 2);
}

TEST(strings, settings_stay_in_range_and_round_trip_through_json)
{
    strings::Settings s;
    s.volumeDb = 99.0; s.brightness = -1.0; s.release = std::nan(""); s.attack = 3.0; s.articulation = 9;
    s.sections[0].levelDb = -99.0;
    const auto clean = strings::sanitize(s);
    CHECK(clean.volumeDb == strings::MaxVolumeDb && clean.brightness == 0.0 && clean.attack == 1.0);
    CHECK(clean.release == strings::DefaultRelease && clean.articulation == 0);
    CHECK(clean.sections[0].levelDb == strings::MinSectionDb);
    CHECK(strings::keyswitchArticulation(12) == 0 && strings::keyswitchArticulation(17) == 3);
    CHECK(strings::keyswitchArticulation(13) == -1 && strings::keyswitchArticulation(60) == -1);

    using namespace persistence::stringsjson;
    strings::Settings t;
    t.volumeDb = -6.5; t.brightness = 0.25; t.attack = 0.3; t.release = 0.75; t.dynamics = 0.1;
    t.articulation = 2; t.modWheel = true; t.keyswitches = false;
    t.sections[3].on = false; t.sections[4] = {true, -4.5};
    strings::Settings back;
    std::string error;
    CHECK(toJson(t)["articulation"] == "pizzicato");
    CHECK(fromJson(toJson(t), back, error) && back == t);
    CHECK(fromJson(nlohmann::json::object(), back, error) && back == strings::Settings{});
    CHECK(!fromJson({{"release", 2.0}}, back, error) && !error.empty());
    CHECK(!fromJson({{"articulation", "legato"}}, back, error));
    CHECK(!fromJson({{"sections", {{"violins", {{"level", 40}}}}}}, back, error));
    CHECK(!fromJson({{"modWheel", 1}}, back, error));
    CHECK(!fromJson(nlohmann::json::array(), back, error));
    CHECK(back == strings::Settings{});
}

TEST(strings, the_instrument_plays_switches_articulation_and_follows_the_controllers)
{
    FakeKit kit("instrument");
    auto library = std::make_shared<strings::Library>(kit.folder.string());
    Strings g(library);
    g.prepare(48000.0, 256);
    library->waitUntilIdle();
    CHECK(library->state() == strings::Library::State::Ready && library->message().empty());
    CHECK(g.typeId() == "strings");
    CHECK(library->loaded(Articulation::Sustain) && !library->loaded(Articulation::Pizzicato));

    // G3: the violins (the cellos reach G2 + Stretch only).
    CHECK(peak(block(g, {{0, 0x90, 55, 100}})) > 0.01f);
    CHECK(sounding(g.sampler(Articulation::Sustain, 0)) == 1);
    block(g, {{0, 0x80, 55, 0}});
    CHECK(held(g.sampler(Articulation::Sustain, 0)) == 0);         // released

    // E0 switches to pizzicato, which is read then; until then its notes are silent.
    block(g, {{0, 0x90, 16, 100}, {10, 0x80, 16, 0}});
    CHECK(g.articulation() == Articulation::Pizzicato);
    library->poke();
    library->waitUntilIdle();
    CHECK(library->loaded(Articulation::Pizzicato));
    block(g, {{0, 0x90, 55, 100}});
    CHECK(held(g.sampler(Articulation::Pizzicato, 0)) == 1 && held(g.sampler(Articulation::Sustain, 0)) == 0);
    block(g, {{0, 0x80, 55, 0}});
    CHECK(sounding(g.sampler(Articulation::Pizzicato, 0)) == 1);  // a pluck rings on

    // A new articulation on the page wins over the key switch.
    strings::Settings s;
    s.articulation = int(Articulation::Tremolo);
    g.setSettings(s);
    block(g, {});
    CHECK(g.articulation() == Articulation::Tremolo);
    s.articulation = int(Articulation::Sustain);
    g.setSettings(s);
    block(g, {});
    CHECK(g.articulation() == Articulation::Sustain);
    // Key switches off: C0 is an ordinary (silent, out of range) note.
    s.keyswitches = false;
    g.setSettings(s);
    block(g, {{0, 0x90, 14, 100}});
    CHECK(g.articulation() == Articulation::Sustain);

    // Expression: CC 11 at 0 fades a held note out.
    library->waitUntilIdle();
    block(g, {{0, 0x90, 62, 127}});
    for (int i = 0; i < 20; ++i) block(g, {});
    const float full = peak(block(g, {}));
    block(g, {{0, 0xB0, 11, 0}});
    for (int i = 0; i < 40; ++i) block(g, {});
    CHECK(full > 0.01f && peak(block(g, {})) < full * 0.01f);
    block(g, {{0, 0xB0, 11, 127}, {0, 0xB0, 123, 0}});

    // The mod wheel on: both samplers play every held note, CC 1 moves between them.
    s.modWheel = true;
    g.setSettings(s);
    library->waitUntilIdle();
    block(g, {});
    CHECK(g.sampler(Articulation::Sustain, 0).zones().size() == 4 && g.sampler(Articulation::Sustain, 1).zones().size() == 4);
    block(g, {{0, 0x90, 62, 100}});
    CHECK(sounding(g.sampler(Articulation::Sustain, 0)) == 1 && sounding(g.sampler(Articulation::Sustain, 1)) == 1);
}

TEST(strings, sustain_lets_a_note_die_away_slowly_until_the_next_key)
{
    // Settings: off at first, the time kept in range, saved; older files have neither.
    strings::Settings s;
    CHECK(!s.sustain && s.sustainSeconds == strings::DefaultSustainSeconds);
    s.sustainSeconds = 99.0;
    CHECK(strings::sanitize(s).sustainSeconds == strings::MaxSustainSeconds);
    s.sustainSeconds = 0.1;
    CHECK(strings::sanitize(s).sustainSeconds == strings::MinSustainSeconds);
    s.sustain = true;
    s.sustainSeconds = 9.5;
    strings::Settings back;
    std::string error;
    CHECK(persistence::stringsjson::toJson(s)["sustain"] == true && persistence::stringsjson::toJson(s)["sustainTime"] == 9.5);
    CHECK(persistence::stringsjson::fromJson(persistence::stringsjson::toJson(s), back, error) && back == s);
    CHECK(!(back == strings::Settings{}));
    CHECK(!persistence::stringsjson::fromJson({{"sustainTime", 20.0}}, back, error));
    CHECK(!persistence::stringsjson::fromJson({{"sustain", "on"}}, back, error));

    // The bend range: 2 semitones in older files, 0 to 12, saved.
    CHECK(strings::Settings{}.bendSemitones == 2);
    s.bendSemitones = 30;
    CHECK(strings::sanitize(s).bendSemitones == 12);
    s.bendSemitones = 7;
    CHECK(persistence::stringsjson::fromJson(persistence::stringsjson::toJson(s), back, error) && back.bendSemitones == 7);
    CHECK(persistence::stringsjson::fromJson(nlohmann::json::object(), back, error) && back.bendSemitones == 2);
    CHECK(!persistence::stringsjson::fromJson({{"bendRange", -1}}, back, error));
    s.bendSemitones = 2;

    // The held notes' release becomes the sustain time; short notes keep theirs.
    FakeKit kit("sustain");
    strings::ArticulationSamples sustain, pizz;
    AudioData decoded;
    decoded.frames = 10; decoded.channels = {std::vector<float>(10, 0.5f)};
    const auto data = SampleAudio::from(decoded);
    for (int sec = 0; sec < strings::SectionCount; ++sec) {
        for (const auto& sample : strings::findSamples(kit.folder.string(), Section(sec), Articulation::Sustain))
            sustain[std::size_t(sec)].push_back({sample, {data, true, 2, 8}});
        for (const auto& sample : strings::findSamples(kit.folder.string(), Section(sec), Articulation::Pizzicato))
            pizz[std::size_t(sec)].push_back({sample, {data, false, 0, 0}});
    }
    for (const auto& z : strings::buildZones(sustain, Articulation::Sustain, 0, s)) CHECK_NEAR(z.release, 9.5, 1e-5);
    for (const auto& z : strings::buildZones(pizz, Articulation::Pizzicato, 0, s)) CHECK_NEAR(z.release, 0.05, 1e-5);

    // Playing: a let-go note still sounds two seconds on with sustain, not without.
    auto library = std::make_shared<strings::Library>(kit.folder.string());
    Strings g(library);
    g.prepare(48000.0, 256);
    library->waitUntilIdle();
    const auto seconds = [&](double t) { for (int i = 0; i < int(t * 48000 / 256); ++i) block(g, {}); };
    const auto level = [&] { return peak(block(g, {})); };
    block(g, {{0, 0x90, 55, 100}});
    seconds(0.5);
    const float full = level();
    block(g, {{0, 0x80, 55, 0}});
    seconds(2.0);
    CHECK(full > 0.01f && level() < full * 0.01f);                  // Release (0.39 s): gone

    strings::Settings on;
    on.sustain = true;
    on.sustainSeconds = 6.0;
    g.setSettings(on);
    library->waitUntilIdle();
    block(g, {{0, 0x90, 55, 100}});
    seconds(0.5);
    block(g, {{0, 0x80, 55, 0}});
    seconds(2.0);
    const float dying = level();
    CHECK(dying > full * 0.05f && dying < full * 0.2f);              // a third of the way to silence: about -20 dB
    CHECK(sounding(g.sampler(Articulation::Sustain, 0)) == 1);
    // A new key: the dying note goes within a fraction of a second; the new one sounds.
    block(g, {{0, 0x90, 62, 100}});
    seconds(strings::SustainCutSeconds * 3);
    int now = 0;
    for (const auto& v : g.sampler(Articulation::Sustain, 0).voices())
        if (v.active() && v.key() == 62 && !v.releasing()) ++now;
    CHECK(now == 1);
    for (const auto& v : g.sampler(Articulation::Sustain, 0).voices()) if (v.active() && v.key() == 55) CHECK(v.level() < 0.05f);
    // Let go and press again in the same block (fast legato): the tail is cut all the same.
    block(g, {{0, 0x80, 62, 0}, {10, 0x90, 55, 100}});
    seconds(strings::SustainCutSeconds * 3);
    for (const auto& v : g.sampler(Articulation::Sustain, 0).voices()) if (v.active() && v.key() == 62) CHECK(v.level() < 0.05f);

    // The bend range reaches every articulation's samplers.
    for (int a = 0; a < strings::ArticulationCount; ++a)
        for (int layer = 0; layer < 2; ++layer) CHECK(g.sampler(Articulation(a), layer).bendRange() == 2.0f);
    on.bendSemitones = 0;
    g.setSettings(on);
    for (int a = 0; a < strings::ArticulationCount; ++a)
        for (int layer = 0; layer < 2; ++layer) CHECK(g.sampler(Articulation(a), layer).bendRange() == 0.0f);
}

TEST(strings, a_missing_kit_says_where_it_looked_and_stays_silent)
{
    auto library = std::make_shared<strings::Library>("/nonexistent/chaosmaker/strings");
    Strings g(library);
    g.prepare(48000.0, 256);
    library->waitUntilIdle();
    CHECK(library->state() == strings::Library::State::Missing);
    CHECK(library->message().find("/nonexistent/chaosmaker/strings") != std::string::npos);
    CHECK(peak(block(g, {{0, 0x90, 60, 100}})) == 0.0f);

    auto nowhere = std::make_shared<strings::Library>("");
    Strings h(nowhere);
    nowhere->waitUntilIdle();
    CHECK(nowhere->state() == strings::Library::State::Missing);
    CHECK(nowhere->message().find("Strings/VSCO2CE") != std::string::npos);
}

TEST(strings, strings_tracks_get_the_instrument_its_page_and_save_its_settings)
{
    const auto instrument = createInstrument("Strings");
    CHECK(instrument && instrument->typeId() == Strings::TypeId);
    CHECK(instrumentcatalog::find("Strings")->page == "strings");
    CHECK(effectchain::initialEffects("Strings") == (std::vector<std::string>{"strings"}));
    CHECK(!effectchain::canRemove("strings") && !effectchain::canAdd({}, "strings"));

    Project project;
    auto& track = project.addTrack(TrackKind::Instrument, "Strings", "Strings");
    auto& piano = project.addTrack(TrackKind::Instrument, "Keys", "Piano");
    strings::Settings s;
    s.articulation = 3; s.sections[1].on = false; s.attack = 0.4;
    CHECK(project.setTrackStrings(track.id, s) && project.findTrack(track.id)->strings == s);
    CHECK(!project.setTrackStrings(999, s));

    const auto text = persistence::ProjectDocument::serialize(project, {}, {"", ""});
    const auto parsed = nlohmann::json::parse(text);
    CHECK(parsed["project"]["tracks"][0].contains("strings") && parsed["project"]["tracks"][1].contains("strings"));   // every instrument track keeps every instrument's
    persistence::ProjectFileContent loaded;
    std::string error;
    CHECK(persistence::ProjectDocument::deserialize(text, loaded, error, 48000.0));
    CHECK(loaded.project.tracks().size() == 2 && loaded.project.tracks()[0]->strings == s);
    (void)piano;

    // A file from before the strings had a page: the page comes back, the settings are the defaults.
    auto older = parsed;
    older["project"]["tracks"][0].erase("strings");
    older["project"]["tracks"][0]["effects"] = nlohmann::json::array();
    persistence::ProjectFileContent old;
    CHECK(persistence::ProjectDocument::deserialize(older.dump(), old, error, 48000.0));
    if (!old.project.tracks().empty()) {
        CHECK(old.project.tracks()[0]->strings == strings::Settings{});
        CHECK(old.project.tracks()[0]->effects.size() == 1 && old.project.tracks()[0]->effects[0].type == "strings");
    }
    auto bad = parsed;
    bad["project"]["tracks"][0]["strings"]["attack"] = 5;
    persistence::ProjectFileContent rejected;
    CHECK(!persistence::ProjectDocument::deserialize(bad.dump(), rejected, error, 48000.0));
}
