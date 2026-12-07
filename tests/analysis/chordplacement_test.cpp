#include "testkit.h"

#include "common/session/project.h"
#include "topBar/toolsMenu/chordAnalyzer/chordplacement.h"

namespace {

analysis::ChordAnalysis song()
{
    analysis::ChordAnalysis a;
    a.hasBeat = true;
    a.bpm = 92.04;
    for (int i = 0; i < 10; ++i) {
        analysis::ChordSpan s;
        s.fromSeconds = i * 2.0;
        s.toSeconds = i * 2.0 + 2.0;
        s.root = i;
        s.name = std::string(1, char('A' + i % 7)) + (i >= 7 ? "m" : "");
        a.chords.push_back(s);
    }
    return a;
}

} // namespace

TEST(chordplacement, strips_clip_texts_and_chart)
{
    Project project;
    CHECK(analysis::chordTargetProblem(nullptr, project, -1) == "Analyse a clip first.");
    const auto a = song();
    CHECK(analysis::chordTargetProblem(&a, project, 5) == "Choose a Chords track.");
    CHECK(analysis::chordTargetProblem(&a, project, -1).empty());
    CHECK(analysis::newChordsTrackType(-1) == "Chords" && analysis::newChordsTrackType(3).empty());
    const auto strips = analysis::chordStrips(a, {});
    CHECK(!strips.chords[7].empty());
    const auto plan = analysis::chordClipPlan(a, strips, project, 0);
    CHECK(!plan.notes.empty() && plan.length > 0.0);
    CHECK(analysis::chordsPlacedText(a, false, false, false, "") == "The chords are on the track's strips. 2 less played chords did not fit.");
    CHECK(analysis::chordsPlacedText(a, true, true, false, "").find("not while recording") != std::string::npos);
    const auto chart = analysis::chartText(&a);
    CHECK(chart.rfind("Key: ", 0) == 0 && chart.find("92 BPM   4/4") != std::string::npos && chart.find("\n0:15 ") != std::string::npos);
    CHECK(analysis::chartText(nullptr).empty() && analysis::chordTargets(nullptr).size() == 1);
}
