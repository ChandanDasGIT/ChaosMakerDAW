#include "trackList/trackmeter.h"

#include "common/session/project.h"

std::string_view trackmeter::source(const Track& track) noexcept
{
    return track.takesInput() && (track.recordArmed || track.monitorEnabled) ? Input : Output;
}
