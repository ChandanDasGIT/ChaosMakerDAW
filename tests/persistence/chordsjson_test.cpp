#include "testkit.h"
#include "instruments/common/instrumentfactory.h"
#include "instruments/chords/chordsjson.h"
#include "common/persistence/projectdocument.h"
#include "common/session/tracklist.h"
#include "common/persistence/effectchainjson.h"

using persistence::ProjectDocument;
using persistence::ProjectFileContent;
using nlohmann::json;

TEST(chordsjson, settings_round_trip_and_bad_ones_are_refused)
{
    chords::Settings s;
    s.chords = {"Am", "G", "F", "E", "", "Dm7", "G/B", "Csus4"};
    s.autoplay = 2;
    s.variation = 3;
    s.dynamics = chords::DynamicsTopNote;
    s.bassWithChords = false;
    s.key = {9, true};
    chords::Settings loaded;
    std::string error;
    CHECK(persistence::chordsjson::fromJson(persistence::chordsjson::toJson(s), loaded, error));
    CHECK(loaded == s && error.empty());

    // Spellings are tidied on the way in.
    json tidy = persistence::chordsjson::toJson(s);
    tidy["chords"][0] = "Amin7";
    CHECK(persistence::chordsjson::fromJson(tidy, loaded, error) && loaded.chords[0] == "Am7");
    CHECK(persistence::chordsjson::toJson(s)["dynamics"] == "top" && persistence::chordsjson::toJson(s)["bassWithChords"] == false);
    auto accents = s;
    accents.dynamics = chords::DynamicsMeter;
    CHECK(persistence::chordsjson::toJson(accents)["dynamics"] == "accents");
    CHECK(persistence::chordsjson::fromJson(persistence::chordsjson::toJson(accents), loaded, error) && loaded.dynamics == chords::DynamicsMeter);
    CHECK(persistence::chordsjson::toJson(s)["variation"] == 3);
    // Older files without the field keep the default (same volume, bass with chords).
    CHECK(persistence::chordsjson::fromJson(json::object(), loaded, error) && loaded == chords::Settings{});
    CHECK(loaded.dynamics == chords::DynamicsEven && loaded.bassWithChords);

    const chords::Settings before = loaded;
    const auto refused = [&](auto edit) {
        json j = persistence::chordsjson::toJson(s);
        edit(j);
        const bool ok = persistence::chordsjson::fromJson(j, loaded, error);
        return !ok && loaded == before && !error.empty();
    };
    CHECK(refused([](json& j) { j["chords"][2] = "H7"; }));
    CHECK(refused([](json& j) { j["chords"] = json::array({"C"}); }));
    CHECK(refused([](json& j) { j["autoplay"] = 7; }));
    CHECK(refused([](json& j) { j["key"] = 12; }));
    CHECK(refused([](json& j) { j["minor"] = "yes"; }));
    CHECK(refused([](json& j) { j["variation"] = 4; }));
    CHECK(refused([](json& j) { j["variation"] = "two"; }));
    CHECK(refused([](json& j) { j["dynamics"] = "loud"; }));
    CHECK(refused([](json& j) { j["dynamics"] = 1; }));
    CHECK(refused([](json& j) { j["bassWithChords"] = "on"; }));
    CHECK(refused([](json& j) { j = json::array(); }));

    // sanitize: autoplay and key into range, an unreadable chord becomes an empty strip.
    chords::Settings odd;
    odd.autoplay = 99; odd.key.tonic = -3; odd.chords[1] = "nonsense";
    const auto clean = chords::sanitize(odd);
    CHECK(clean.autoplay == 4 && clean.key.tonic == 9 && clean.chords[1].empty());
    const auto strips = chords::playerStrips(clean);
    CHECK(strips[0].count == 3 && strips[1].count == 0);
}

TEST(chordsjson, a_chords_track_has_its_strips_then_the_piano_and_saves_both)
{
    // The picker lists Chords beside Vocal, Instrument and Folder (not inside the instrument list).
    std::vector<std::string> kinds;
    for (const auto& c : TrackList::trackChoices()) kinds.push_back(c.id);
    CHECK((kinds == std::vector<std::string>{"Vocal", "Instrument", "Chords", "Folder"}));
    for (const auto& c : TrackList::instrumentChoices()) CHECK(c.id != "Chords");

    TrackList tracks;
    const int id = tracks.addTrackChoice("Chords");
    CHECK(id >= 0);
    const auto* track = tracks.project().findTrack(id);
    CHECK(track && track->kind == TrackKind::Instrument && track->type == "Chords" && track->name == "Chords AutoPlay 1");
    CHECK(track->effects.size() == 2 && track->effects[0].type == "chords" && track->effects[1].type == "piano");
    CHECK(track->chords == chords::Settings{});                     // C major key chords, arpeggio
    CHECK(createInstrument("Chords") && createInstrument("Chords")->typeId() == "chords");

    chords::Settings s;
    s.chords = {"Am", "G", "F", "E", "", "", "", ""};
    s.autoplay = 1;
    CHECK(tracks.setChords(id, s).accepted);
    auto piano = track->piano;
    piano.volumeDb = -4.0;
    CHECK(tracks.setPiano(id, piano).accepted);

    const std::string text = ProjectDocument::serialize(tracks.project(), {}, {""});
    ProjectFileContent loaded;
    std::string error;
    CHECK(ProjectDocument::deserialize(text, loaded, error, 48000.0));
    CHECK(loaded.project.tracks().size() == 1);
    const auto* back = loaded.project.tracks()[0].get();
    CHECK(back->type == "Chords" && back->chords == s && back->piano.volumeDb == -4.0);
    CHECK(back->effects.size() == 2 && back->effects[0].type == "chords");
}

TEST(chordsjson, the_instrument_guitar_autoplay_and_click_loudness_round_trip)
{
    chords::Settings s;
    s.instrument = chords::InstrumentNylon;
    s.guitarAutoplay = 5;
    s.guitarVariation = 2;
    s.fixedClickVelocity = true;
    const json j = persistence::chordsjson::toJson(s);
    CHECK(j["instrument"] == "nylon" && j["guitarAutoplay"] == 5 && j["guitarVariation"] == 2 && j["clickVelocity"] == "fixed");
    chords::Settings loaded;
    std::string error;
    CHECK(persistence::chordsjson::fromJson(j, loaded, error) && loaded == s);
    // Older files: the piano, the guitars' strum, loudness by click height.
    CHECK(persistence::chordsjson::fromJson(json::object(), loaded, error));
    CHECK(loaded.instrument == chords::InstrumentPiano && loaded.guitarAutoplay == 1 && !loaded.fixedClickVelocity);
    for (const auto& [key, value] : {std::pair<const char*, json>{"instrument", "banjo"}, {"instrument", 1},
                                     {"guitarAutoplay", 8}, {"guitarVariation", 4}, {"clickVelocity", true}, {"clickVelocity", "loud"}}) {
        json bad = j;
        bad[key] = value;
        CHECK(!persistence::chordsjson::fromJson(bad, loaded, error) && !error.empty());
    }
    chords::Settings odd;
    odd.instrument = 9; odd.guitarAutoplay = 40; odd.guitarVariation = -2;
    const auto clean = chords::sanitize(odd);
    CHECK(clean.instrument == chords::InstrumentNylon && clean.guitarAutoplay == chords::GuitarModes - 1 && clean.guitarVariation == 0);
}

TEST(chordsjson, the_instrument_page_follows_the_instrument_and_each_guitar_keeps_its_settings)
{
    TrackList tracks;
    const int id = tracks.addTrackChoice("Chords");
    const auto* track = tracks.project().findTrack(id);
    const auto types = [&] {
        std::vector<std::string> out;
        for (const auto& slot : track->effects) out.push_back(slot.type);
        return out;
    };
    CHECK(tracks.addTrackEffect(id, "eq") > 0);
    CHECK((types() == std::vector<std::string>{"chords", "piano", "eq"}));
    // The piano has no guitar to edit.
    CHECK(!track->playedGuitar() && !tracks.setAcousticGuitar(id, {}).accepted);

    auto s = track->chords;
    s.instrument = chords::InstrumentSteel;
    CHECK(tracks.setChords(id, s).accepted);
    CHECK((types() == std::vector<std::string>{"chords", "steelguitar", "eq"}));
    acousticguitar::Settings steel;
    steel.volumeDb = -5.0;
    CHECK(tracks.setAcousticGuitar(id, steel).accepted && track->chordsGuitars[0].volumeDb == -5.0);

    s.instrument = chords::InstrumentNylon;
    CHECK(tracks.setChords(id, s).accepted);
    CHECK((types() == std::vector<std::string>{"chords", "nylonguitar", "eq"}));
    CHECK(track->playedGuitar() == &track->chordsGuitars[1] && track->chordsGuitars[1].volumeDb != -5.0);
    acousticguitar::Settings nylon;
    nylon.volumeDb = 3.0;
    CHECK(tracks.setAcousticGuitar(id, nylon).accepted);
    CHECK(track->chordsGuitars[0].volumeDb == -5.0 && track->chordsGuitars[1].volumeDb == 3.0);   // apart
    CHECK((track->fixedPages() == std::vector<std::string>{"chords", "nylonguitar"}));

    const std::string text = ProjectDocument::serialize(tracks.project(), {}, {""});
    ProjectFileContent loaded;
    std::string error;
    CHECK(ProjectDocument::deserialize(text, loaded, error, 48000.0));
    const auto* back = loaded.project.tracks()[0].get();
    CHECK(back->chords.instrument == chords::InstrumentNylon);
    CHECK(back->chordsGuitars[0].volumeDb == -5.0 && back->chordsGuitars[1].volumeDb == 3.0);
    std::vector<std::string> backTypes;
    for (const auto& slot : back->effects) backTypes.push_back(slot.type);
    CHECK((backTypes == std::vector<std::string>{"chords", "nylonguitar", "eq"}));

    // Back to the piano: its page again, the guitars' settings kept for later.
    s.instrument = chords::InstrumentPiano;
    CHECK(tracks.setChords(id, s).accepted);
    CHECK((types() == std::vector<std::string>{"chords", "piano", "eq"}));
    CHECK(track->chordsGuitars[1].volumeDb == 3.0);
}

TEST(chordsjson, an_fx_chain_brings_its_guitar_to_a_chords_track_playing_the_piano)
{
    TrackList tracks;
    const int from = tracks.addTrackChoice("Chords"), to = tracks.addTrackChoice("Chords");
    auto s = tracks.project().findTrack(from)->chords;
    s.instrument = chords::InstrumentSteel;
    CHECK(tracks.setChords(from, s).accepted);
    acousticguitar::Settings steel;
    steel.volumeDb = -7.0;
    CHECK(tracks.setAcousticGuitar(from, steel).accepted);

    const auto chain = persistence::chainjson::capture(*tracks.project().findTrack(from), nullptr);
    CHECK(chain.effects.size() == 2 && chain.effects[1].type == "steelguitar" && chain.effects[1].settings["volume"] == -7.0);
    persistence::chainjson::ImportPlan plan;
    std::string error;
    CHECK(persistence::chainjson::planImport(*tracks.project().findTrack(to), chain, plan, error));
    CHECK(plan.skipped.empty() && plan.chords && plan.chords->instrument == chords::InstrumentSteel);
    CHECK(plan.acousticGuitar && plan.acousticGuitar->volumeDb == -7.0);
}
