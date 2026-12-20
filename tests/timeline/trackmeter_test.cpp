#include "testkit.h"
#include "trackList/trackmeter.h"
#include "common/session/project.h"

TEST(trackmeter, the_card_meter_shows_the_output_and_the_input_while_armed_or_monitoring)
{
    Project project;
    auto& vocal = project.addTrack(TrackKind::Audio, "Vocal 1", "Vocal");
    CHECK(trackmeter::source(vocal) == trackmeter::Output);
    vocal.recordArmed = true;
    CHECK(trackmeter::source(vocal) == trackmeter::Input);
    vocal.recordArmed = false; vocal.monitorEnabled = true;
    CHECK(trackmeter::source(vocal) == trackmeter::Input);

    auto& piano = project.addTrack(TrackKind::Instrument, "Piano 1", "Piano");
    CHECK(trackmeter::source(piano) == trackmeter::Output);
    piano.monitorEnabled = true;
    CHECK(trackmeter::source(piano) == trackmeter::Input);

    auto& folder = project.addTrack(TrackKind::Folder, "Folder 1", std::string(FolderTrackType));
    folder.recordArmed = true; folder.monitorEnabled = true;       // a folder takes no input: its bus output
    CHECK(trackmeter::source(folder) == trackmeter::Output);
}
