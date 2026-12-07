#pragma once

#include "common/session/project.h"
#include "common/session/tracklist.h"

#include <string>
#include <string_view>

// The first session format's "project" object (tracks, clips and the tempo as JSON), still read
// from old session files. restoreSessionState() builds a whole new document or nothing; audio
// that cannot be loaded is kept as offline clips and named in `missing`.
namespace persistence {

std::string sessionState(const Project& project, const TrackList::MediaPaths& mediaPaths);

struct RestoredSession {
    bool ok = false;
    std::string error;                   // why not, when !ok
    std::string missing;                 // a note about offline clips, when ok
    Project project;
    TrackList::AudioMap audio;
    TrackList::MediaPaths mediaPaths;
};
RestoredSession restoreSessionState(std::string_view json, double sampleRate);

} // namespace persistence
