#include "testkit.h"
#include "common/engine/enginestatus.h"
#include "statusstrip.h"
#include "common/audiodevice/devicechoice.h"
#include "topBar/deviceline.h"
#include "common/engine/audioengine.h"
#include <limits>

TEST(enginestatus, sample_rate_buffer_and_xrun_readouts)
{
    CHECK(enginestatus::sampleRate(48000.0) == "48 kHz");
    CHECK(enginestatus::sampleRate(44100.0) == "44.1 kHz");
    CHECK(enginestatus::sampleRate(88200.0) == "88.2 kHz");
    CHECK(enginestatus::sampleRate(0.0) == "\xe2\x80\x94");
    CHECK(enginestatus::sampleRate(std::numeric_limits<double>::quiet_NaN()) == "\xe2\x80\x94");

    CHECK(statusstrip::buffer(128, 48000.0) == "128 smp \xc2\xb7 2.7 ms");
    CHECK(statusstrip::buffer(1024, 44100.0) == "1024 smp \xc2\xb7 23.2 ms");
    CHECK(statusstrip::buffer(0, 48000.0) == "\xe2\x80\x94");
    CHECK(statusstrip::buffer(128, 0.0) == "\xe2\x80\x94");

    CHECK(statusstrip::bufferTooltip(128, 128, 48000.0) == "Buffer 128 frames = 2.67 ms at 48 kHz");
    CHECK(statusstrip::bufferTooltip(256, 128, 48000.0) == "Buffer 256 frames = 5.33 ms at 48 kHz (128 requested)");
    CHECK(statusstrip::bufferTooltip(0, 128, 48000.0) == "Audio device not running");

    CHECK(statusstrip::xruns(0) == "0 xruns");
    CHECK(statusstrip::xruns(1) == "1 xrun");
    CHECK(statusstrip::xruns(12) == "12 xruns");
    CHECK(statusstrip::xrunTooltip(0) == "Audio dropouts (xruns): none");
    CHECK(statusstrip::xrunTooltip(3).find("click to reset") != std::string::npos);
}

TEST(enginestatus, status_line_shows_the_newest_message_on_one_line)
{
    statusstrip::StatusLine line;
    CHECK(line.text().empty());
    line.status("Connected \xc2\xb7 A \xe2\x86\x92 B");
    CHECK(line.text() == "Connected \xc2\xb7 A \xe2\x86\x92 B");
    line.notice("Project saved");
    CHECK(line.text() == "Project saved");
    // The same device status again does not hide the newer message.
    line.status("Connected \xc2\xb7 A \xe2\x86\x92 B");
    CHECK(line.text() == "Project saved");
    line.notice("");
    CHECK(line.text() == "Project saved");
    // A changed device status (an error) replaces it.
    line.status("Could not change the output device \xc2\xb7 that device is no longer connected.");
    CHECK(line.text() == "Could not change the output device \xc2\xb7 that device is no longer connected.");
    // A repeated message comes back over a newer status.
    line.notice("Project saved");
    CHECK(line.text() == "Project saved");
    line.notice("JACK error:\n  port gone\nretry");
    CHECK(line.text() == "JACK error: \xc2\xb7 port gone \xc2\xb7 retry");
}

TEST(enginestatus, device_status_names_devices_not_ports)
{
    const std::string in = "Scarlett Solo (3rd Gen.) Input 2 Inst/Line:capture_MONO";
    const std::string out = "Scarlett Solo (3rd Gen.) Headphones / Line 1-2:playback_FL";
    const std::string route = "Scarlett Solo (3rd Gen.) Input 2 Inst/Line \xe2\x86\x92 Scarlett Solo (3rd Gen.) Headphones / Line 1-2";
    CHECK(devicechoice::deviceName(in) == "Scarlett Solo (3rd Gen.) Input 2 Inst/Line");
    CHECK(devicechoice::deviceName("Midi-Bridge:Midi Through: Port-0") == "Midi-Bridge");
    CHECK(devicechoice::deviceName("system") == "system");
    CHECK(devicechoice::audioStatus({false, true, true, "", in, out}) == "Connected \xc2\xb7 " + route);
    CHECK(devicechoice::audioStatus({true, true, true, "", in, out}) == "Monitoring \xc2\xb7 " + route);
    CHECK(devicechoice::audioStatus({true, false, true, "", in, out}) == "Monitor armed \xc2\xb7 select a connected input and output.");
    CHECK(devicechoice::audioStatus({false, false, false, "", "", ""}) == "Choose an input on a track and an output in Preferences.");
    CHECK(devicechoice::audioStatus({false, true, true, "JACK could not connect the left output port.", in, out})
          == "JACK could not connect the left output port.");
}

TEST(enginestatus, device_summary_reads_like_the_top_bar_line)
{
    CHECK(deviceline::summary(48000.0, 128, 128, 128, "JACK")
          == "48 kHz \xc2\xb7 128 smp \xc2\xb7 ~2.7/2.7 ms \xc2\xb7 JACK");
    CHECK(deviceline::summary(44100.0, 512, 512, 1024, "")
          == "44.1 kHz \xc2\xb7 512 smp \xc2\xb7 ~11.6/23.2 ms");
    CHECK(deviceline::summary(0.0, 128, 128, 128, "JACK") == "Audio device closed");
    CHECK(deviceline::summary(48000.0, 0, 0, 0, "JACK") == "Audio device closed");

    CHECK(deviceline::summaryTooltip(48000.0, 128, 128, 128, 0)
          == "Sample rate 48 kHz \xc2\xb7 buffer 128 frames \xc2\xb7 input latency 2.67 ms, output latency 2.67 ms"
             " \xc2\xb7 click for audio settings");
    CHECK(deviceline::summaryTooltip(48000.0, 128, 128, 128, 480).find("hardware round trip 10.00 ms")
          != std::string::npos);
    CHECK(deviceline::summaryTooltip(0.0, 0, 0, 0, 0) == "Audio device closed \xc2\xb7 click for audio settings");
}

TEST(enginestatus, engine_counts_xruns_from_the_device_and_resets)
{
    AudioEngine engine(nullptr);
    CHECK(engine.xrunCount() == 0);
    engine.xrunOccurred();
    engine.xrunOccurred();
    CHECK(engine.xrunCount() == 2);
    engine.resetXruns();
    CHECK(engine.xrunCount() == 0);
    // Far more than the 512-entry event queue holds: the counter never saturates.
    for (int i = 0; i < 1000; ++i) engine.xrunOccurred();
    CHECK(engine.xrunCount() == 1000);
}
