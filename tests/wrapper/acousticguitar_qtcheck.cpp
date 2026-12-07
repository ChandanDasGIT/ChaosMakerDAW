#include "testkit.h"
#include "wrapper/common/engine/engineController.h"
#include "wrapper/common/trackListModelWrap.h"
#include "wrapper/instruments/guitar/acoustic/nylon/nylonWrap.h"
#include "wrapper/instruments/guitar/acoustic/steel/steelWrap.h"
#include "common/audiodevice/audiodevice.h"
#include "instruments/guitar/acoustic/common/acousticguitar.h"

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
    QTemporaryDir dir{QStringLiteral("/tmp/chaosmaker-acousticguitar-XXXXXX")};
    Storage() {
        if (!QCoreApplication::instance()) {
            static int argc = 1; static char name[] = "acousticguitartests"; static char* argv[]{name, nullptr};
            static QCoreApplication app(argc, argv);
        }
        CHECK(dir.isValid());
        QCoreApplication::setOrganizationName("ChaosMakerAcousticGuitarTests");
        QCoreApplication::setApplicationName("Tests");
        qputenv("XDG_DATA_HOME", dir.path().toUtf8());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    }
};

} // namespace

TEST(qtacousticguitar, each_guitar_page_edits_only_its_own_tracks_and_follows_other_panels)
{
    Storage storage;
    TrackListModelWrap tracks;
    const int steel = tracks.addInstrumentTrackOfType("Acoustic Guitar");
    const int nylon = tracks.addInstrumentTrackOfType("Nylon Guitar");
    const int piano = tracks.addInstrumentTrackOfType("Piano");
    CHECK(tracks.acousticGuitar(steel) && tracks.acousticGuitar(nylon) && !tracks.acousticGuitar(piano));

    SteelWrap a, b;
    a.setTrackModel(&tracks); a.setTrackId(steel);
    b.setTrackModel(&tracks); b.setTrackId(steel);
    CHECK(a.valid() && a.release() == acousticguitar::DefaultRelease && a.brightness() == 1.0);
    int changes = 0;
    QObject::connect(&tracks, &TrackListModelWrap::acousticGuitarChanged, &tracks, [&changes] { ++changes; });
    a.setVolume(-3.0);
    a.setBrightness(0.5);
    a.setRelease(0.8);
    a.setDynamics(0.25);
    CHECK(changes == 4);
    CHECK(tracks.acousticGuitar(steel)->release == 0.8 && tracks.acousticGuitar(steel)->dynamics == 0.25);
    CHECK(b.volume() == -3.0 && b.brightness() == 0.5);
    CHECK(*tracks.acousticGuitar(nylon) == acousticguitar::Settings{});   // the other guitar is untouched
    a.setRelease(5.0);                                                     // clamped to what is stored
    CHECK(a.release() == 1.0);
    CHECK(a.releaseText(0.0) == "0.05 s" && a.releaseText(1.0) == "3.0 s");
    CHECK(a.bendRange() == 2 && a.maxBendRange() == 12);
    a.setBendRange(7);
    CHECK(tracks.acousticGuitar(steel)->bendSemitones == 7 && b.bendRange() == 7);
    a.setBendRange(30);
    CHECK(a.bendRange() == 12);
    CHECK(!a.sustain());
    a.setSustain(true);
    CHECK(tracks.acousticGuitar(steel)->sustain && a.sustain() && b.sustain());
    a.setSustain(false);
    CHECK(!tracks.acousticGuitar(steel)->sustain);

    CHECK(a.resetToDefaults() && *tracks.acousticGuitar(steel) == acousticguitar::Settings{});

    // A page edits only its own guitar's tracks.
    SteelWrap wrongSteel; wrongSteel.setTrackModel(&tracks); wrongSteel.setTrackId(nylon);
    NylonWrap wrongNylon; wrongNylon.setTrackModel(&tracks); wrongNylon.setTrackId(steel);
    NylonWrap onPiano; onPiano.setTrackModel(&tracks); onPiano.setTrackId(piano);
    CHECK(!wrongSteel.valid() && !wrongNylon.valid() && !onPiano.valid());
    wrongSteel.setVolume(-6.0);
    CHECK(tracks.acousticGuitar(nylon)->volumeDb == 0.0 && !wrongNylon.resetToDefaults());
    NylonWrap n; n.setTrackModel(&tracks); n.setTrackId(nylon);
    n.setDynamics(0.9);
    CHECK(n.valid() && tracks.acousticGuitar(nylon)->dynamics == 0.9);
}

TEST(qtacousticguitar, the_tracks_play_their_own_guitar_and_edits_reach_it)
{
    Storage storage;
    EngineController controller(std::make_unique<SilentDevice>(), false);
    TrackListModelWrap tracks;
    controller.attachProject(&tracks);
    const int steel = tracks.addInstrumentTrackOfType("Acoustic Guitar");
    const int nylon = tracks.addInstrumentTrackOfType("Nylon Guitar");
    const auto steelGuitar = controller.trackInstrument(steel);
    const auto nylonGuitar = controller.trackInstrument(nylon);
    CHECK(steelGuitar && steelGuitar->typeId() == "steelguitar");
    CHECK(nylonGuitar && nylonGuitar->typeId() == "nylonguitar");
    if (!steelGuitar || !nylonGuitar || steelGuitar->typeId() != "steelguitar") return;
    const auto& guitar = static_cast<const AcousticGuitar&>(*steelGuitar);

    SteelWrap page;
    page.setTrackModel(&tracks); page.setTrackId(steel);
    page.setRelease(0.75);
    CHECK(guitar.settings().release == 0.75);
    CHECK(static_cast<const AcousticGuitar&>(*nylonGuitar).settings().release == acousticguitar::DefaultRelease);
    CHECK(controller.projectDirty());

    CHECK(controller.setBufferSize(256));                        // a new instrument keeps them
    const auto fresh = controller.trackInstrument(steel);
    CHECK(fresh && fresh != steelGuitar && fresh->typeId() == "steelguitar");
    if (fresh && fresh->typeId() == "steelguitar")
        CHECK(static_cast<const AcousticGuitar&>(*fresh).settings().release == 0.75);

    // The tests point the sample folder at a path that does not exist: the page says so.
    guitar.library()->waitUntilIdle();
    for (int i = 0; i < 20 && !page.missing(); ++i) tick();
    CHECK(page.missing());
    CHECK(page.status().contains("Meta Steel Guitar") && page.status().contains("/nonexistent/chaosmaker-tests/sample-kits"));
    controller.shutdownSession();
}
