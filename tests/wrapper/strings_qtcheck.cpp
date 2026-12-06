#include "testkit.h"
#include "wrapper/common/engine/engineController.h"
#include "wrapper/common/trackListModelWrap.h"
#include "wrapper/instruments/strings/stringsWrap.h"
#include "common/audiodevice/audiodevice.h"
#include "instruments/strings/strings.h"
#include "instruments/strings/stringslibrary.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

namespace {

class SilentDevice final : public AudioDevice {
public:
    bool open(AudioCallback* c, int frames) override { c->deviceChanged(48000, frames); return true; }
    void close() override {}
    double sampleRate() const override { return 48000; }
    DeviceLatency latency() const override { return {128, 128, 128}; }
    bool setBufferSize(int) override { return true; }
    std::vector<std::string> inputNames() const override { return {"test:input"}; }
    std::vector<std::string> outputNames() const override { return {"test:left", "test:right"}; }
    bool connectInput(const std::string&) override { return true; }
    int connectInputChannel(const std::string&) override { return 0; }
    bool connectOutput(const std::string&, const std::string&) override { return true; }
    std::string lastError() const override { return {}; }
};

void tick(int ms = 30) { QEventLoop loop; QTimer::singleShot(ms, &loop, &QEventLoop::quit); loop.exec(); }

// Throwaway settings and data folders: the tests never touch the real app's files.
struct Storage {
    QTemporaryDir dir{QStringLiteral("/tmp/chaosmaker-strings-XXXXXX")};
    Storage() {
        if (!QCoreApplication::instance()) {
            static int argc = 1; static char name[] = "stringstests"; static char* argv[]{name, nullptr};
            static QCoreApplication app(argc, argv);
        }
        CHECK(dir.isValid());
        QCoreApplication::setOrganizationName("ChaosMakerStringsTests");
        QCoreApplication::setApplicationName("Tests");
        qputenv("XDG_DATA_HOME", dir.path().toUtf8());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    }
};

} // namespace

TEST(qtstrings, the_page_edits_only_strings_tracks_and_follows_other_panels)
{
    Storage storage;
    TrackListModelWrap tracks;
    const int id = tracks.addInstrumentTrackOfType("Strings");
    const int piano = tracks.addInstrumentTrackOfType("Piano");
    CHECK(tracks.strings(id) && !tracks.strings(piano));

    StringsWrap a, b;
    a.setTrackModel(&tracks); a.setTrackId(id);
    b.setTrackModel(&tracks); b.setTrackId(id);
    CHECK(a.valid() && a.release() == strings::DefaultRelease && a.articulation() == 0 && a.keyswitches() && !a.modWheel());
    int changes = 0;
    QObject::connect(&tracks, &TrackListModelWrap::stringsChanged, &tracks, [&changes] { ++changes; });
    a.setVolume(-3.0);
    a.setBrightness(0.5);
    a.setAttack(0.4);
    a.setRelease(0.8);
    a.setDynamics(0.25);
    a.setArticulation(2);
    a.setModWheel(true);
    a.setKeyswitches(false);
    CHECK(a.setSectionOn(1, false) && a.setSectionLevel(4, -6.0) && a.setSectionOn(4, true));
    CHECK(changes == 11);
    const auto& stored = *tracks.strings(id);
    CHECK(stored.attack == 0.4 && stored.articulation == 2 && stored.modWheel && !stored.keyswitches);
    CHECK(!stored.sections[1].on && stored.sections[4].on && stored.sections[4].levelDb == -6.0);
    CHECK(b.volume() == -3.0 && b.articulation() == 2 && !b.sectionOn(1) && b.sectionLevel(4) == -6.0);
    const auto list = b.sections();
    CHECK(list.size() == strings::SectionCount && !list[1].toMap().value("on").toBool());
    CHECK(list[4].toMap().value("level").toDouble() == -6.0);

    a.setRelease(5.0);                                          // clamped to what is stored
    CHECK(a.release() == 1.0);
    a.setArticulation(7);                                       // not an articulation: back to sustain
    CHECK(a.articulation() == 0);
    CHECK(!a.setSectionOn(5, true) && !a.setSectionLevel(-1, 0.0));
    CHECK(a.releaseText(0.0) == "0.05 s" && a.releaseText(1.0) == "3.0 s");
    CHECK(a.attackText(0.0) == "As recorded" && a.attackText(1.0) == "1.5 s");
    // Sustain: off at first; its time kept in range and shared with the other panel.
    CHECK(!a.sustain() && a.sustainTime() == strings::DefaultSustainSeconds);
    CHECK(a.minSustainTime() == 1.0 && a.maxSustainTime() == 15.0);
    a.setSustain(true);
    a.setSustainTime(8.0);
    CHECK(tracks.strings(id)->sustain && tracks.strings(id)->sustainSeconds == 8.0 && b.sustain() && b.sustainTime() == 8.0);
    a.setSustainTime(40.0);
    CHECK(a.sustainTime() == 15.0);
    CHECK(a.bendRange() == 2 && a.maxBendRange() == 12);
    a.setBendRange(0);
    CHECK(tracks.strings(id)->bendSemitones == 0 && b.bendRange() == 0);
    CHECK(a.resetToDefaults() && *tracks.strings(id) == strings::Settings{});

    StringsWrap onPiano; onPiano.setTrackModel(&tracks); onPiano.setTrackId(piano);
    CHECK(!onPiano.valid() && !onPiano.setSectionOn(0, false) && !onPiano.resetToDefaults());
    onPiano.setVolume(-6.0);
    CHECK(!tracks.strings(piano));
}

TEST(qtstrings, the_track_plays_the_strings_and_edits_reach_them)
{
    Storage storage;
    EngineController controller(std::make_unique<SilentDevice>(), false);
    TrackListModelWrap tracks;
    controller.attachProject(&tracks);
    const int id = tracks.addInstrumentTrackOfType("Strings");
    const auto instrument = controller.trackInstrument(id);
    CHECK(instrument && instrument->typeId() == "strings");
    if (!instrument || instrument->typeId() != "strings") return;
    const auto& section = static_cast<const Strings&>(*instrument);

    StringsWrap page;
    page.setTrackModel(&tracks); page.setTrackId(id);
    page.setArticulation(3);
    page.setSectionOn(3, false);
    CHECK(section.settings().articulation == 3 && !section.settings().sections[3].on);
    CHECK(controller.projectDirty());

    CHECK(controller.setBufferSize(256));                        // a new instrument keeps them
    const auto fresh = controller.trackInstrument(id);
    CHECK(fresh && fresh != instrument && fresh->typeId() == "strings");
    if (fresh && fresh->typeId() == "strings")
        CHECK(static_cast<const Strings&>(*fresh).settings().articulation == 3);

    // The tests point the sample folder at a path that does not exist: the page says so.
    section.library()->waitUntilIdle();
    for (int i = 0; i < 20 && !page.missing(); ++i) tick();
    CHECK(page.missing());
    // (The library is made once per program: the first test to use it fixes the folder.)
    CHECK(page.status().contains("VS Chamber Orchestra 2") && page.status().contains("sample-kits"));
    controller.shutdownSession();
}
