#include "testkit.h"
#include "common/persistence/projectdocument.h"
#include "common/session/markers.h"
#include "common/session/tracklist.h"

#include <nlohmann/json.hpp>

#include <string>

TEST(markers, markers_and_regions_are_named_kept_in_order_and_checked)
{
    markers::List list;
    const auto b = markers::addMarker(list, 8.0);
    const auto a = markers::addMarker(list, 2.0);
    CHECK(a && b && *a != *b);
    CHECK(list.markers[0].id == *a && list.markers[1].id == *b);               // time order
    CHECK(list.markers[0].name == "Marker 2" && list.markers[1].name == "Marker 1");
    for (const double bad : {-1.0, std::nan(""), markers::MaxBeat + 1}) CHECK(!markers::addMarker(list, bad));
    const auto r = markers::addRegion(list, 4.0, 12.0);
    CHECK(r && markers::findRegion(list, *r)->name == "Region 1");
    CHECK(!markers::addRegion(list, 4.0, 4.0) && !markers::addRegion(list, 5.0, 3.0));
    CHECK(markers::move(list, *b, 1.0) && list.markers[0].id == *b);
    CHECK(markers::move(list, *r, 20.0));                                     // keeps its length
    CHECK(markers::findRegion(list, *r)->startBeat == 20.0 && markers::findRegion(list, *r)->endBeat == 28.0);
    CHECK(!markers::move(list, *r, markers::MaxBeat - 1) && !markers::move(list, 999, 1.0));
    CHECK(markers::rename(list, *a, "  Chorus  ") && markers::findMarker(list, *a)->name == "Chorus");
    CHECK(!markers::rename(list, *a, "   ") && markers::findMarker(list, *a)->name == "Chorus");
    CHECK(markers::rename(list, *r, std::string(200, 'x')) && markers::findRegion(list, *r)->name.size() == markers::MaxNameLength);
    CHECK(markers::remove(list, *a) && !markers::remove(list, *a) && list.markers.size() == 1);
    CHECK(markers::remove(list, *r) && list.regions.empty());
    CHECK(!markers::isDrag(2.5) && !markers::isDrag(-2.0) && markers::isDrag(3.0) && markers::isDrag(-40.0));
}

TEST(markers, edits_are_undo_steps_and_files_keep_them)
{
    TrackList tracks;
    tracks.project().tempo().set(120.0, 4, 4, 48000.0);
    const auto m = tracks.addMarker(4.0);
    const auto r = tracks.addRegion(0.0, 8.0);
    CHECK(m && r && tracks.renameMark(*r, "Intro") && tracks.moveMark(*m, 6.0));
    CHECK(tracks.project().historyLabels().back() == "Move marker");
    CHECK(tracks.undo() && tracks.project().markers().markers[0].beat == 4.0);
    CHECK(tracks.redo() && tracks.project().markers().markers[0].beat == 6.0);
    CHECK(!tracks.renameMark(*m, ""));

    persistence::ProjectFileContent loaded;
    std::string error;
    const auto text = persistence::ProjectDocument::serialize(tracks.project(), {}, {});
    CHECK(persistence::ProjectDocument::deserialize(text, loaded, error, 48000.0));
    const auto& marks = loaded.project.markers();
    CHECK(marks.markers.size() == 1 && marks.regions.size() == 1);
    if (marks.markers.empty() || marks.regions.empty()) return;
    CHECK(marks.markers[0].beat == 6.0 && marks.markers[0].name == "Marker 1");
    CHECK(marks.regions[0].name == "Intro" && marks.regions[0].endBeat == 8.0);
    CHECK(marks.markerNumber == 2 && marks.regionNumber == 2);                // the next names go on
    CHECK(!loaded.project.canUndo());

    auto bad = nlohmann::json::parse(text);
    bad["project"]["markers"]["regions"][0]["end"] = -3;
    CHECK(!persistence::ProjectDocument::deserialize(bad.dump(), loaded, error, 48000.0) && error == "Invalid markers.");
    auto old = nlohmann::json::parse(text);
    old["project"].erase("markers");                                          // older files have none
    CHECK(persistence::ProjectDocument::deserialize(old.dump(), loaded, error, 48000.0) && loaded.project.markers().markers.empty());
}
