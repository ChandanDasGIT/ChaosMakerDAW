#include "testkit.h"
#include "wrapper/common/trackListModelWrap.h"

#include <QCoreApplication>

namespace {

void ensureApp()
{
    if (QCoreApplication::instance()) return;
    static int argc = 1; static char name[] = "trackreordertests"; static char* argv[]{name, nullptr};
    static QCoreApplication app(argc, argv);
}

std::vector<double> numbers(const QVariantList& list)
{
    std::vector<double> out;
    for (const auto& v : list) out.push_back(v.toDouble());
    return out;
}

} // namespace

TEST(qttrackreorder, dragged_tracks_move_aside_live_and_the_drop_needs_no_jump)
{
    ensureApp();
    TrackListModelWrap tracks;
    const int a = tracks.addAudioTrack(), b = tracks.addAudioTrack(), c = tracks.addAudioTrack();
    const double h = tracks.trackRowHeight();
    CHECK(numbers(tracks.dragOffsets()) == std::vector<double>(3, 0.0));
    CHECK(tracks.draggedTrackId() == -1 && tracks.draggedRow() == -1);

    int drags = 0;
    QObject::connect(&tracks, &TrackListModelWrap::trackDragChanged, &tracks, [&drags] { ++drags; });
    CHECK(tracks.beginTrackDrag(a, 10.0));
    CHECK(tracks.draggedTrackId() == a && tracks.draggedRow() == 0);
    CHECK(tracks.dragTrackTo(2 * h + 20.0));                          // over C: the drop puts A after it
    const auto offsets = numbers(tracks.dragOffsets());
    CHECK(offsets.size() == 3);
    CHECK(offsets[1] == -h && offsets[2] == -h);                       // B and C move up a row
    CHECK(offsets[0] == 2 * h);                                        // A follows the pointer (kept in the list)
    CHECK(drags == 2);

    const auto before = numbers(tracks.rowTops());
    std::vector<double> shown;
    for (int row = 0; row < 3; ++row) shown.push_back(before[std::size_t(row)] + offsets[std::size_t(row)]);
    CHECK(tracks.endTrackDrag());
    CHECK(tracks.trackIdAt(0) == b && tracks.trackIdAt(1) == c && tracks.trackIdAt(2) == a);
    CHECK(numbers(tracks.dragOffsets()) == std::vector<double>(3, 0.0));
    CHECK(tracks.draggedTrackId() == -1);
    const auto after = numbers(tracks.rowTops());
    CHECK(after[0] == shown[1] && after[1] == shown[2] && after[2] == shown[0]);   // every row is where it was drawn

    // A cancelled drag moves nothing.
    CHECK(tracks.beginTrackDrag(b, 5.0));
    CHECK(tracks.dragTrackTo(2 * h + 5.0));
    tracks.cancelTrackDrag();
    CHECK(tracks.trackIdAt(0) == b && tracks.draggedTrackId() == -1);
    CHECK(!tracks.beginTrackDrag(999, 0.0) && tracks.draggedTrackId() == -1);
}

TEST(qttrackreorder, a_dragged_folder_takes_its_tracks_along)
{
    ensureApp();
    TrackListModelWrap tracks;
    const int top = tracks.addAudioTrack();
    const int folder = tracks.addTrackChoice("Folder");
    const int inner = tracks.addAudioTrack();
    CHECK(tracks.moveIntoFolder(inner, folder));
    const double h = tracks.trackRowHeight();
    CHECK(tracks.beginTrackDrag(folder, h + 5.0));
    CHECK(tracks.dragTrackTo(5.0));                                    // over the first track
    const auto offsets = numbers(tracks.dragOffsets());
    CHECK(offsets.size() == 3 && offsets[0] == 2 * h && offsets[1] == -h && offsets[2] == -h);
    CHECK(tracks.endTrackDrag());
    CHECK(tracks.trackIdAt(0) == folder && tracks.trackIdAt(1) == inner && tracks.trackIdAt(2) == top);
}

TEST(qttrackreorder, the_selected_row_follows_the_selected_track_when_rows_move)
{
    ensureApp();
    TrackListModelWrap tracks;
    const int a = tracks.addAudioTrack(), b = tracks.addAudioTrack();
    tracks.addAudioTrack();
    int rows = 0;
    QObject::connect(&tracks, &TrackListModelWrap::selectedRowChanged, &tracks, [&rows] { ++rows; });
    CHECK(tracks.selectTrack(b));
    CHECK(tracks.selectedRow() == 1 && rows >= 1);
    const int seen = rows;
    CHECK(tracks.moveTrack(b, 2));                                     // the selected track moves down
    CHECK(tracks.selectedTrackId() == b && tracks.selectedRow() == 2 && rows == seen + 1);
    CHECK(tracks.moveTrack(a, 2));                                     // another track moves past it
    CHECK(tracks.selectedRow() == 1 && rows == seen + 2);
    CHECK(tracks.selectTrack(-1));
    CHECK(tracks.selectedRow() == -1);
}
