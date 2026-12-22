#include "testkit.h"
#include "wrapper/common/trackEffectsPanel/plugins/mixEffectWrap.h"
#include "wrapper/common/trackListModelWrap.h"

#include <QPointF>
#include <QVariantMap>

#include <cmath>

namespace {
QVariant role(TrackListModelWrap& tracks, int row, int role) { return tracks.data(tracks.index(row), role); }
}

TEST(qtvolumeenvelope, points_are_edited_in_beats_and_undo_as_one_step_per_drag)
{
    TrackListModelWrap tracks;
    const int track = tracks.addAudioTrack();
    const double unity = tracks.envelopeUnityLevel();
    CHECK(role(tracks, 0, TrackListModelWrap::EnvelopePointsRole).toList().isEmpty());

    int changes = 0;
    QObject::connect(&tracks, &QAbstractItemModel::dataChanged, [&] { ++changes; });
    CHECK(tracks.addEnvelopePoint(track, 2.0, unity) == 0);
    CHECK(tracks.addEnvelopePoint(track, 4.0, 0.5) == 1);
    CHECK(tracks.addEnvelopePoint(track, -1.0, 0.5) == -1);
    CHECK(changes == 2);
    const auto& points = tracks.project().findTrack(track)->volumeEnvelope.points();
    CHECK(points.size() == 2 && points[0].position == 48000 && points[1].position == 96000);   // 120 BPM, 48 kHz

    auto list = role(tracks, 0, TrackListModelWrap::EnvelopePointsRole).toList();
    CHECK(list.size() == 2);
    CHECK_NEAR(list[1].toMap()["beat"].toDouble(), 4.0, 1e-9);
    CHECK_NEAR(list[1].toMap()["level"].toDouble(), 0.5, 1e-9);

    // One drag (first step plus continued steps) is one undo step; it cannot pass a neighbour.
    CHECK(tracks.moveEnvelopePoint(track, 1, 3.0, 0.4));
    CHECK(tracks.moveEnvelopePoint(track, 1, 1.0, 0.3, true));
    CHECK(points[1].position == 48001);
    CHECK(tracks.undo());
    CHECK(points[1].position == 96000 && points[1].level == 0.5);
    CHECK(tracks.redo());
    CHECK(tracks.undo());

    // A drag past the start stops at 0.
    CHECK(tracks.moveEnvelopePoint(track, 0, -3.0, unity));
    CHECK(points[0].position == 0);
    CHECK(tracks.undo());

    CHECK(tracks.removeEnvelopePoint(track, 0));
    CHECK(points.size() == 1);
    CHECK(tracks.undo());
    CHECK(points.size() == 2);

    // Bypass is undoable and reaches the engine snapshot.
    CHECK(tracks.playbackSnapshot()->tracks[0].envelope.active());
    CHECK(tracks.setEnvelopeBypassed(track, true));
    CHECK(role(tracks, 0, TrackListModelWrap::EnvelopeBypassedRole).toBool());
    CHECK(!tracks.playbackSnapshot()->tracks[0].envelope.active());
    CHECK(tracks.undo());
    CHECK(!role(tracks, 0, TrackListModelWrap::EnvelopeBypassedRole).toBool());

    // The readout of the fader-shaped scale.
    CHECK(tracks.envelopeDbText(0.0) == "-inf dB");
    CHECK(tracks.envelopeDbText(unity) == "0.0 dB");
    CHECK(tracks.envelopeDbText(1.0) == "+6.0 dB");
}

TEST(qtvolumeenvelope, showing_a_lane_changes_the_row_layout_but_not_the_undo_history)
{
    TrackListModelWrap tracks;
    const int a = tracks.addAudioTrack(), b = tracks.addAudioTrack();
    // Each track has its own height (restMap U9); 106 for both here.
    CHECK(tracks.setTrackHeight(a, 106) && tracks.setTrackHeight(b, 106));
    tracks.setEnvelopeLaneHeight(64);
    CHECK(tracks.layoutHeight() == 212);
    const bool couldUndo = tracks.canUndo();

    int layout = 0;
    QObject::connect(&tracks, &TrackListModelWrap::layoutChanged, [&] { ++layout; });
    CHECK(tracks.toggleEnvelopeShown(a));
    CHECK(role(tracks, 0, TrackListModelWrap::EnvelopeShownRole).toBool());
    CHECK(layout == 1);
    CHECK(tracks.layoutHeight() == 276);
    CHECK(tracks.rowTops()[1].toDouble() == 170);
    CHECK(tracks.rowAtY(150) == 0 && tracks.inEnvelopeLane(150));
    CHECK(tracks.rowAtY(180) == 1 && !tracks.inEnvelopeLane(180));
    CHECK_NEAR(tracks.rowCoordinate(150), 1.0, 1e-12);
    CHECK(tracks.canUndo() == couldUndo);   // view state: no undo step
    // Showing it gave the empty envelope its start point, and the views hear about it.
    const auto start = role(tracks, 0, TrackListModelWrap::EnvelopePointsRole).toList();
    CHECK(start.size() == 1);
    CHECK_NEAR(start[0].toMap()["beat"].toDouble(), 0.0, 1e-12);
    CHECK_NEAR(start[0].toMap()["level"].toDouble(), tracks.envelopeUnityLevel(), 1e-12);

    // Over the clips: no lane of its own.
    CHECK(tracks.setEnvelopeOverClips(a, true));
    CHECK(tracks.layoutHeight() == 212);
    CHECK(tracks.setEnvelopeOverClips(a, false));
    CHECK(tracks.layoutHeight() == 276);

    // The lane goes with its track when rows move.
    CHECK(tracks.moveTrack(a, 1));
    CHECK(tracks.rowTops()[1].toDouble() == 106 && tracks.layoutHeight() == 276);
    CHECK(tracks.trackIdAt(0) == b);

    CHECK(tracks.toggleEnvelopeShown(a));
    CHECK(tracks.layoutHeight() == 212);
    CHECK(tracks.removeTrack(b));
    CHECK(tracks.layoutHeight() == 106);
}

// restMap U9: a track and its envelope lane each have their own height.
TEST(qtvolumeenvelope, each_track_and_its_lane_have_their_own_height)
{
    TrackListModelWrap tracks;
    const int a = tracks.addAudioTrack(), b = tracks.addAudioTrack();
    CHECK(tracks.layoutHeight() == 128);                     // two tracks at the default 64
    CHECK(tracks.minTrackHeight() == 64 && tracks.maxTrackHeight() == 400);
    CHECK(tracks.minEnvelopeHeight() == 40 && tracks.maxEnvelopeHeight() == 400);
    const bool couldUndo = tracks.canUndo();

    int layout = 0;
    QObject::connect(&tracks, &TrackListModelWrap::layoutChanged, [&] { ++layout; });
    CHECK(tracks.setTrackHeight(a, 150));
    CHECK(layout == 1);
    CHECK(role(tracks, 0, TrackListModelWrap::TrackHeightRole).toDouble() == 150);
    CHECK(tracks.trackHeights()[0].toDouble() == 150 && tracks.trackHeights()[1].toDouble() == 64);
    CHECK(tracks.rowTops()[1].toDouble() == 150 && tracks.layoutHeight() == 214);
    CHECK(tracks.rowAtY(149) == 0 && tracks.rowAtY(150) == 1);
    CHECK(tracks.setTrackHeight(a, 10));                       // never below the default
    CHECK(tracks.trackHeights()[0].toDouble() == 64);

    // The lane: shown under b, at b's own lane height.
    CHECK(tracks.toggleEnvelopeShown(b));
    CHECK(tracks.layoutHeight() == 64 + 64 + 64);
    CHECK(tracks.setTrackEnvelopeHeight(b, 120));
    CHECK(role(tracks, 1, TrackListModelWrap::EnvelopeHeightRole).toDouble() == 120);
    CHECK(tracks.envelopeHeights()[1].toDouble() == 120);
    CHECK(tracks.layoutHeight() == 64 + 64 + 120);
    CHECK(tracks.inEnvelopeLane(64 + 64 + 119) && !tracks.inEnvelopeLane(64 + 63));
    // The heights go with the track when rows move.
    CHECK(tracks.moveTrack(b, 0));
    CHECK(tracks.envelopeHeights()[0].toDouble() == 120 && tracks.rowTops()[1].toDouble() == 64 + 120);
    CHECK(!tracks.setTrackHeight(a + b + 100, 100));          // no such track
    CHECK(tracks.canUndo() == couldUndo);                      // view state: no undo step
}

TEST(qtvolumeenvelope, envelope_beats_follow_a_tempo_change)
{
    TrackListModelWrap tracks;
    const int track = tracks.addAudioTrack();
    CHECK(tracks.addEnvelopePoint(track, 4.0, 0.5) == 0);
    tracks.setTempo(60.0, 4, 4);
    const auto list = tracks.data(tracks.index(0), TrackListModelWrap::EnvelopePointsRole).toList();
    CHECK_NEAR(list[0].toMap()["beat"].toDouble(), 2.0, 1e-9);   // same sample, half the tempo
    CHECK(tracks.project().findTrack(track)->volumeEnvelope.points()[0].position == 96000);
}

TEST(qtvolumeenvelope, curve_shapes_are_chosen_by_id_and_the_drawn_curve_is_the_played_one)
{
    TrackListModelWrap tracks;
    const int track = tracks.addAudioTrack();
    const auto shapes = tracks.envelopeShapes();
    CHECK(shapes.size() == 5);
    QStringList ids, names;
    for (const auto& s : shapes) { ids << s.toMap()["id"].toString(); names << s.toMap()["name"].toString(); }
    CHECK(ids == QStringList({"linear", "smooth", "fastStart", "fastEnd", "hold"}));
    CHECK(names == QStringList({"Linear", "Smooth", "Fast start", "Fast end", "Hold"}));

    CHECK(tracks.addEnvelopePoint(track, 0.0, 0.2) == 0);
    CHECK(tracks.addEnvelopePoint(track, 4.0, 0.9) == 1);
    CHECK(tracks.data(tracks.index(0), TrackListModelWrap::EnvelopePointsRole).toList()[0].toMap()["shape"].toString() == "linear");
    CHECK(tracks.setEnvelopePointShape(track, 0, "hold"));
    CHECK(!tracks.setEnvelopePointShape(track, 0, "bezier"));
    CHECK(!tracks.setEnvelopePointShape(track, 9, "smooth"));
    CHECK(tracks.data(tracks.index(0), TrackListModelWrap::EnvelopePointsRole).toList()[0].toMap()["shape"].toString() == "hold");

    // Hold: flat until the next point, then the jump, exactly at the point.
    CHECK_NEAR(tracks.envelopeLevelAt(track, 3.99), 0.2, 1e-12);
    CHECK_NEAR(tracks.envelopeLevelAt(track, 4.0), 0.9, 1e-12);
    const auto curve = tracks.envelopeCurve(track, 0.0, 8.0, 16);
    CHECK(curve.size() >= 17);
    double last = -1;
    bool jump = false;
    for (int i = 0; i < curve.size(); ++i) {
        const QPointF p = curve[i].toPointF();
        CHECK(p.x() >= last);
        last = p.x();
        CHECK_NEAR(p.y(), tracks.envelopeLevelAt(track, p.x()), 1e-9);
        if (i > 0 && std::abs(p.x() - curve[i - 1].toPointF().x()) < 1e-3 && p.y() - curve[i - 1].toPointF().y() > 0.6) jump = true;
    }
    CHECK(jump);   // the sample just before the point and the point itself: a vertical step

    CHECK(tracks.setEnvelopePointShape(track, 0, "smooth"));
    const double quarter = tracks.envelopeLevelAt(track, 1.0);
    CHECK(quarter < 0.2 + 0.7 * 0.25);   // eases out of the first point
    CHECK(tracks.undo());
    CHECK(tracks.data(tracks.index(0), TrackListModelWrap::EnvelopePointsRole).toList()[0].toMap()["shape"].toString() == "hold");
    CHECK(tracks.envelopeCurve(track, 2.0, 1.0, 4).isEmpty());
    CHECK(tracks.envelopeCurve(-5, 0.0, 1.0, 4).isEmpty());
}

TEST(qtvolumeenvelope, pan_and_effect_lines_are_offered_shown_edited_and_followed_by_their_controls)
{
    TrackListModelWrap tracks;
    const int track = tracks.addAudioTrack();
    const int effect = tracks.addTrackEffect(track, "limiter");
    CHECK(effect >= 0);
    const auto lanes = [&] { return role(tracks, 0, TrackListModelWrap::ParameterEnvelopesRole).toList(); };
    CHECK(lanes().isEmpty());

    auto menu = tracks.envelopeChoices(track);
    CHECK(menu["track"].toList().size() == 1);
    CHECK(menu["track"].toList()[0].toMap()["key"].toString() == "pan" && !menu["track"].toList()[0].toMap()["shown"].toBool());
    CHECK(menu["effects"].toList().size() == 1);
    const auto controls = menu["effects"].toList()[0].toMap()["choices"].toList();
    QString key;
    for (const auto& c : controls) if (c.toMap()["key"].toString() == "limiter.ceiling") key = "limiter.ceiling";
    CHECK(key == "limiter.ceiling");

    // Shown: a lane under the track with one point where the control stands; no undo step.
    CHECK(tracks.setPan(track, 0.5));
    const int steps = tracks.undoPosition();
    CHECK(tracks.setEnvelopeShown(track, true, "pan"));
    CHECK(tracks.setEnvelopeShown(track, true, key));
    CHECK(tracks.undoPosition() == steps);
    CHECK(lanes().size() == 2);
    CHECK(lanes()[0].toMap()["title"].toString() == "Pan" && lanes()[0].toMap()["lane"].toInt() == 0);
    CHECK(lanes()[1].toMap()["title"].toString() == "Limiter Ceiling" && lanes()[1].toMap()["lane"].toInt() == 1);
    CHECK_NEAR(lanes()[0].toMap()["points"].toList()[0].toMap()["level"].toDouble(), 0.75, 1e-6);
    CHECK(tracks.envelopeDbText(0.75, "pan") == "R50" && tracks.envelopeDbText(0.0, "pan") == "L100");
    CHECK(tracks.parameterLaneTops()[0].toList().size() == 2);
    CHECK(tracks.envelopeChoices(track)["track"].toList()[0].toMap()["shown"].toBool());
    CHECK(tracks.setTrackEnvelopeHeight(track, 100, key));
    CHECK(lanes()[1].toMap()["height"].toDouble() == 100 && lanes()[0].toMap()["height"].toDouble() != 100);
    CHECK(tracks.setEnvelopeOverClips(track, true, "pan"));
    CHECK(lanes()[0].toMap()["lane"].toInt() == -1 && lanes()[1].toMap()["lane"].toInt() == 0);
    CHECK(tracks.setEnvelopeOverClips(track, false, "pan"));

    // The pan line runs from right 50 to full left over 4 beats: the knob reads the line.
    CHECK(tracks.addEnvelopePoint(track, 4.0, 0.0, "pan") == 1);
    CHECK_NEAR(tracks.envelopePans()[QString::number(track)].toDouble(), 0.5, 1e-6);
    int moved = 0, edits = 0;
    QObject::connect(&tracks, &TrackListModelWrap::automationMoved, [&] { ++moved; });
    QObject::connect(&tracks, &TrackListModelWrap::projectChanged, [&] { ++edits; });
    tracks.setPlayhead(48000);   // 2 beats
    CHECK(moved == 1 && edits == 0);
    CHECK_NEAR(tracks.envelopePans()[QString::number(track)].toDouble(), -0.25, 1e-6);
    CHECK(!tracks.setPan(track, 1.0));
    CHECK_NEAR(tracks.project().findTrack(track)->pan, 0.5, 1e-6);
    CHECK(tracks.setEnvelopeBypassed(track, true, "pan"));
    CHECK(tracks.envelopePans().isEmpty() && tracks.setPan(track, 1.0));
    CHECK(tracks.undo());

    // The effect's page: the same for its slider; other sliders stay free.
    MixEffectWrap page;
    page.setTrackModel(&tracks); page.setTrackId(track); page.setEffectType("limiter");
    CHECK(tracks.removeEnvelopePoint(track, 0, key) && tracks.addEnvelopePoint(track, 0.0, 0.0, key) == 0);
    const double low = page.values()["ceiling"].toDouble();
    CHECK(tracks.moveEnvelopePoint(track, 0, 0.0, 1.0, false, key));
    CHECK(page.values()["ceiling"].toDouble() > low);
    CHECK(!page.setValue("ceiling", low));
    CHECK(page.setValue("gain", 3.0) && page.values()["gain"].toDouble() == 3.0);

    // Removing the effect takes its lane; one undo brings both back.
    int effects = 0;
    QObject::connect(&tracks, &QAbstractItemModel::dataChanged, [&](const QModelIndex&, const QModelIndex&, const QList<int>& roles) {
        if (roles.contains(TrackListModelWrap::EffectsRole)) ++effects;
    });
    CHECK(tracks.removeTrackEffect(track, effect));
    CHECK(lanes().size() == 1 && tracks.parameterLaneTops()[0].toList().size() == 1);
    effects = 0;
    CHECK(tracks.undo());
    CHECK(effects == 1 && lanes().size() == 2 && tracks.project().findTrack(track)->effects.size() == 1);
    CHECK(tracks.redo());
    CHECK(effects == 2 && lanes().size() == 1 && tracks.project().findTrack(track)->effects.empty());
}
