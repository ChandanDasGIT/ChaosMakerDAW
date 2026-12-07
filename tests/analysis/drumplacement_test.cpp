#include "testkit.h"

#include "common/session/project.h"
#include "topBar/toolsMenu/drumAnalyzer/drumplacement.h"

namespace {

analysis::DrumAnalysis twoBars()
{
    analysis::DrumAnalysis a;
    auto& p = a.pattern;
    p.bars = 2;
    p.gridQuarters = 0.25;
    for (int i = 0; i < 8; ++i) {
        MidiNote n;
        n.note = i % 2 ? analysis::SnareKey : analysis::KickKey;
        n.startBeat = i;
        n.lengthBeats = 0.25;
        n.velocity = 100;
        p.notes.push_back(n);
    }
    p.kicks = p.snares = 4;
    return a;
}

} // namespace

TEST(drumplacement, preview_summary_targets_and_texts)
{
    CHECK(analysis::previewColumns(nullptr) == 0 && analysis::columnsPerBeat(nullptr) == 4);
    CHECK(analysis::drumSummary(nullptr).numerator == 4 && analysis::drumSummary(nullptr).bars == 0);
    const auto a = twoBars();
    CHECK(analysis::previewColumns(&a) == 32 && analysis::columnsPerBeat(&a) == 4);
    const auto cells = analysis::previewCells(&a);
    CHECK(cells.size() == 8 && cells[0].row == 0 && cells[1].row == 1 && cells[1].column == 4);
    CHECK(analysis::drumTargets(nullptr).size() == 2 && analysis::drumTargets(nullptr)[1].id == analysis::NewElectronicDrumsTarget);
    CHECK(analysis::suggestedGrooveName("  My/Song ") == "My Song groove");
    CHECK(analysis::suggestedGrooveName("") == "Analysed groove");
    CHECK(analysis::suggestedGrooveName(std::string(60, 'x')).size() == drumgroove::MaxNameLength);
}

TEST(drumplacement, the_clip_plan_and_the_groove_say_why_not)
{
    Project project;
    CHECK(analysis::drumClipPlan(nullptr, project, 0, -1).error == "Analyse a clip first.");
    const auto a = twoBars();
    CHECK(analysis::drumClipPlan(&a, project, 0, 42).error == "Choose a drum track.");
    const auto plan = analysis::drumClipPlan(&a, project, 0, analysis::NewDrumsTarget);
    CHECK(plan.error.empty() && plan.newTrackType == "Drums" && plan.notes.size() == 8 && plan.length > 0.0);
    CHECK(analysis::drumClipPlan(&a, project, 0, analysis::NewElectronicDrumsTarget).newTrackType == "Electronic Drums");
    CHECK(analysis::groovePlan(&a, "a/b").error.find("no slashes") != std::string::npos);
    const auto groove = analysis::groovePlan(&a, "Mine");
    CHECK(groove.groove && groove.groove->bars == 2 && groove.groove->name == "Mine");
}
