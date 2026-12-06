#include "testkit.h"
#include "wrapper/common/engine/audioEngineWrap.h"
#include "wrapper/common/engine/engineController.h"
#include "common/audiodevice/audiodevice.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QStandardPaths>
#include <QTimer>

namespace {

class DummyOfflineDevice final : public AudioDevice {
public:
    AudioCallback* callback = nullptr;
    bool open(AudioCallback* c, int frames) override {
        callback = c;
        c->deviceChanged(48000.0, frames);
        return true;
    }
    void close() override { callback = nullptr; }
    double sampleRate() const override { return 48000.0; }
    DeviceLatency latency() const override { return {128, 128, 128}; }
    bool setBufferSize(int) override { return true; }
    std::vector<std::string> inputNames() const override { return {"dummy:in_1", "dummy:in_2"}; }
    std::vector<std::string> outputNames() const override { return {"dummy:out_1", "dummy:out_2"}; }
    bool connectInput(const std::string& source) override {
        connectedInput = source;
        return true;
    }
    int connectInputChannel(const std::string& source) override {
        return connectInput(source) ? 0 : -1;
    }
    bool connectOutput(const std::string& left, const std::string& right) override {
        connectedLeft = left;
        connectedRight = right;
        return true;
    }
    std::string lastError() const override { return {}; }

    std::string connectedInput;
    std::string connectedLeft;
    std::string connectedRight;

    // MIDI devices: `plugged` is what is there now, the list is what was last looked at.
    std::vector<std::string> plugged, midiList;
    std::string connectedMidi;
    bool midiOff = false;                                          // as JackAudioDevice
    std::vector<std::string> midiInputNames() const override { return midiList; }
    void refreshMidiInputs() override
    {
        midiList = plugged;
        if (connectedMidi.empty() && !midiOff && !midiList.empty()) connectedMidi = midiList.front();
    }
    bool connectMidiInput(const std::string& source) override { connectedMidi = source; midiOff = source.empty(); return true; }
    std::string connectedMidiInput() const override { return connectedMidi; }
};

} // namespace

TEST(qtaudioengine, lifecycle_and_properties)
{
    auto device = std::make_unique<DummyOfflineDevice>();
    auto* devPtr = device.get();
    AudioEngineWrap wrapper(std::move(device));

    CHECK(!wrapper.isAudioReady());
    CHECK(wrapper.engine() != nullptr);

    CHECK(wrapper.start(128));
    CHECK(wrapper.isAudioReady());
    CHECK(wrapper.sampleRate() == 48000.0);
    CHECK(wrapper.latencyFrames() == 128);
    CHECK(wrapper.bufferSize() == 128);

    CHECK(!wrapper.isPlaying());
    CHECK(!wrapper.isRecording());
    CHECK(!wrapper.isCountingIn());
    CHECK(wrapper.positionFrames() == 0);

    CHECK(wrapper.connectInput(QStringLiteral("dummy:in_1")));
    CHECK(devPtr->connectedInput == "dummy:in_1");
    CHECK(wrapper.connectInputChannel(QStringLiteral("dummy:in_2")) == 0);

    CHECK(wrapper.connectOutput(QStringLiteral("dummy:out_1"), QStringLiteral("dummy:out_2")));
    CHECK(devPtr->connectedLeft == "dummy:out_1");
    CHECK(devPtr->connectedRight == "dummy:out_2");

    // Metering
    auto levels = wrapper.takeMonitorLevels();
    CHECK(levels.contains(QStringLiteral("raw")));
    CHECK(levels.contains(QStringLiteral("left")));
    CHECK(levels.contains(QStringLiteral("right")));

    wrapper.clearMonitorClips();

    // Master volume and mute
    CHECK_NEAR(wrapper.engine()->masterVolume(), 1.0f, 1e-6);
    CHECK(!wrapper.engine()->masterMuted());
    wrapper.engine()->setMasterVolume(1.4f);
    CHECK_NEAR(wrapper.engine()->masterVolume(), 1.4f, 1e-6);
    wrapper.engine()->setMasterMuted(true);
    CHECK(wrapper.engine()->masterMuted());

    wrapper.stop();
    CHECK(!wrapper.isAudioReady());
}

TEST(qtaudioengine, live_note_controller_methods)
{
    EngineController controller(std::make_unique<DummyOfflineDevice>(), false);
    controller.sendLiveNoteOn(1, 60, 100);
    controller.sendLiveNoteOff(1, 60);

    // Clamping & boundary checks
    controller.sendLiveNoteOn(1, -1, 100);
    controller.sendLiveNoteOn(1, 128, 100);
    controller.sendLiveNoteOff(1, -5);
}

TEST(qtaudioengine, a_midi_keyboard_switched_on_later_shows_up_on_refresh)
{
    auto device = std::make_unique<DummyOfflineDevice>();
    auto* dev = device.get();
    EngineController controller(std::move(device), false);
    CHECK(controller.midiInputPorts().isEmpty());
    CHECK(controller.connectedMidiPort().isEmpty());

    dev->plugged = {"Digital Piano:midi_out"};                    // switched on after the start
    CHECK(controller.midiInputPorts().isEmpty());                  // not looked at yet
    int changes = 0;
    QObject::connect(&controller, &EngineController::midiInputPortsChanged, &controller, [&changes] { ++changes; });
    controller.refreshMidiInputs();
    CHECK(changes == 1);
    CHECK(controller.midiInputPorts() == QStringList{"Digital Piano:midi_out"});
    CHECK(controller.connectedMidiPort() == "Digital Piano:midi_out");   // first one, nothing chosen before

    CHECK(controller.connectMidiInput(""));                        // "No MIDI input"
    CHECK(controller.connectedMidiPort().isEmpty());
    controller.refreshMidiInputs();                                // reopening IN keeps that choice
    CHECK(controller.connectedMidiPort().isEmpty());
    CHECK(controller.connectMidiInput("Digital Piano:midi_out"));
    CHECK(controller.connectedMidiPort() == "Digital Piano:midi_out");
}

TEST(qtaudioengine, output_device_errors_are_told_in_plain_words)
{
    if (!QCoreApplication::instance()) {
        static int argc = 1; static char name[] = "audioenginetests"; static char* argv[]{name, nullptr};
        static QCoreApplication app(argc, argv);
    }
    // pactl is pointed at a sound server that does not exist: never the real one, whose default
    // output the discovery would otherwise change.
    const QByteArray pulse = qgetenv("PULSE_SERVER"), pipewire = qgetenv("PIPEWIRE_REMOTE");
    qputenv("PULSE_SERVER", "unix:/tmp/chaosmaker-test-no-server");
    qputenv("PIPEWIRE_REMOTE", "chaosmaker-test-no-server");
    {
        EngineController controller(std::make_unique<DummyOfflineDevice>(), true);
        QElapsedTimer clock; clock.start();
        while (!controller.status().contains(QStringLiteral("output devices")) && clock.elapsed() < 10000) {
            QEventLoop loop; QTimer::singleShot(20, &loop, &QEventLoop::quit); loop.exec();
        }
        if (QStandardPaths::findExecutable(QStringLiteral("pactl")).isEmpty())
            CHECK(controller.status() == QStringLiteral("pactl is unavailable; system output devices cannot be listed."));
        else
            CHECK(controller.status() == QStringLiteral("Could not list the output devices · the system sound server (PipeWire or PulseAudio) is not running."));
        CHECK(!controller.status().contains(QStringLiteral("pa_context")));
    }
    const auto put = [](const char* name, const QByteArray& value) { if (value.isNull()) qunsetenv(name); else qputenv(name, value); };
    put("PULSE_SERVER", pulse); put("PIPEWIRE_REMOTE", pipewire);
}
