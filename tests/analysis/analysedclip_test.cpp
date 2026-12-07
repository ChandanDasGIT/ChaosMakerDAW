#include "testkit.h"

#include "common/session/tracklist.h"
#include "topBar/toolsMenu/common/analysedclip.h"

TEST(analysedclip, the_clip_rules_and_shared_texts)
{
    CHECK(analysis::clipProblem(nullptr, 1, 4.0, "Pick one.") == "No project is open.");
    TrackList tracks;
    CHECK(analysis::clipProblem(&tracks, 7, 4.0, "Pick one.") == "Pick one.");
    CHECK(!analysis::findAudioClip(tracks.project(), 7).clip && analysis::clipLabel(tracks, 7).empty());
    CHECK(analysis::songMovedText(0.0001).empty());
    CHECK(analysis::songMovedText(0.125) == " The song moved 0.13 s later to sit on the bars."
          || analysis::songMovedText(0.125) == " The song moved 0.12 s later to sit on the bars.");
    CHECK(analysis::songMovedText(-1.5) == " The song moved 1.50 s earlier to sit on the bars.");
    CHECK(analysis::barLineSample(1000, 0.5, 48000.0) == 25000);
    analysis::ProgressSteps steps;
    CHECK(steps.due(0.0) && !steps.due(0.005) && steps.due(0.02) && steps.due(1.0));
}
