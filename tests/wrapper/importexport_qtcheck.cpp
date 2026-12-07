#include "testkit.h"
#include "wrapper/topBar/projectActions/importExportWrap.h"
#include "wrapper/common/trackListModelWrap.h"
#include "wrapper/common/engine/engineController.h"
#include "wrapper/exportDialogWrap.h"
#include "common/audiodevice/audiodevice.h"
#include "topBar/projectActions/audioimport.h"
#include "common/audiofile/mp3reader.h"
#include "common/audiofile/wavwriter.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>

#include <cmath>

namespace {
void application()
{
    if (QCoreApplication::instance()) return;
    static int argc = 1; static char name[] = "importexporttests"; static char* argv[]{name, nullptr};
    static QCoreApplication app(argc, argv);
}
bool waitFor(ImportExportWrap& job, int ms = 10000)
{
    QEventLoop loop;
    bool done = false;
    QObject::connect(&job, &ImportExportWrap::finished, &loop, [&] { done = true; loop.quit(); });
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    if (job.busy()) loop.exec();
    return done || !job.busy();
}
// A device that never plays: the export renders offline on its own.
class SilentDevice final : public AudioDevice {
public:
    bool open(AudioCallback* c, int frames) override { c->deviceChanged(48000, frames); return true; }
    void close() override {}
    double sampleRate() const override { return 48000; }
    DeviceLatency latency() const override { return {128, 128, 128}; }
    bool setBufferSize(int) override { return true; }
    std::vector<std::string> inputNames() const override { return {}; }
    std::vector<std::string> outputNames() const override { return {"test:left", "test:right"}; }
    bool connectInput(const std::string&) override { return true; }
    int connectInputChannel(const std::string&) override { return 0; }
    bool connectOutput(const std::string&, const std::string&) override { return true; }
    std::string lastError() const override { return {}; }
};
// Settings and app data in a throwaway folder (never the real app's).
void isolate(const QString& path)
{
    QCoreApplication::setOrganizationName("ChaosMakerImportExportTests");
    QCoreApplication::setApplicationName("Tests");
    qputenv("XDG_DATA_HOME", path.toUtf8());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, path);
}
bool waitForExport(ExportDialogWrap& exporter, bool& ok, QString& message, int ms = 20000)
{
    QEventLoop loop;
    bool done = false;
    QObject::connect(&exporter, &ExportDialogWrap::exportFinished, &loop, [&](bool good, const QString& text) {
        done = true; ok = good; message = text; loop.quit();
    });
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    if (exporter.exporting()) loop.exec();
    return done;
}
std::vector<std::vector<float>> tone(int channels, int frames)
{
    std::vector<std::vector<float>> out(static_cast<std::size_t>(channels), std::vector<float>(static_cast<std::size_t>(frames)));
    for (auto& c : out) for (int i = 0; i < frames; ++i) c[std::size_t(i)] = float(0.3 * std::sin(i * 0.05));
    return out;
}
}

TEST(qtimportexport, files_import_in_the_background_as_new_tracks_and_bad_ones_are_named)
{
    application();
    QTemporaryDir dir(QStringLiteral("/tmp/chaosmaker-importexport-XXXXXX"));
    CHECK(dir.isValid());
    audiofile::writeWav((dir.path() + "/Guitar.wav").toStdString(), tone(2, 48000), 48000, audiofile::WavFormat::Int24);
    audiofile::writeWav((dir.path() + "/Vox.wav").toStdString(), tone(1, 24000), 44100, audiofile::WavFormat::Int16);
    { QFile junk(dir.path() + "/junk.wav"); CHECK(junk.open(QIODevice::WriteOnly)); junk.write("not audio at all"); }

    TrackListModelWrap tracks;
    tracks.setSampleRate(48000);
    ImportExportWrap job;
    job.setTrackModel(&tracks);
    job.setMediaFolder(dir.path() + "/media");
    CHECK(job.isImportable(QUrl::fromLocalFile("/x/a.FLAC")) && job.isImportable(QUrl::fromLocalFile("/x/b.mp3")));
    CHECK(!job.isImportable(QUrl::fromLocalFile("/x/c.txt")));
    CHECK(job.importFiles({QUrl::fromLocalFile(dir.path() + "/Guitar.wav"), QUrl::fromLocalFile(dir.path() + "/junk.wav"),
                           QUrl::fromLocalFile(dir.path() + "/Vox.wav")}, 2.0));
    CHECK(job.busy());
    CHECK(!job.importFiles({QUrl::fromLocalFile(dir.path() + "/Vox.wav")}, 0.0));   // one job at a time
    CHECK(waitFor(job));
    CHECK(!job.busy());
    CHECK(tracks.count() == 2);
    CHECK(job.problems().size() == 1 && job.problems()[0].contains("junk.wav"));
    CHECK(job.status().contains("Imported 2"));
    CHECK(QDir(dir.path() + "/media").entryList(QDir::Files).size() == 2);   // kept as takes
    CHECK(tracks.data(tracks.index(0), TrackListModelWrap::NameRole).toString() == "Guitar");
    CHECK(tracks.clips().size() == 2);
    CHECK(tracks.undo());                                                     // one step
    CHECK(tracks.count() == 0);
    CHECK(tracks.redo());
    CHECK(tracks.count() == 2);

    // Onto an existing track.
    const int target = tracks.trackIdAt(0);
    CHECK(job.importFiles({QUrl::fromLocalFile(dir.path() + "/Vox.wav")}, 8.0, target));
    CHECK(waitFor(job));
    CHECK(tracks.count() == 2 && tracks.project().findTrack(target)->audioClips.size() == 2);
}

TEST(qtimportexport, the_song_exports_to_wav_and_mp3_in_the_background)
{
    application();
    QTemporaryDir dir(QStringLiteral("/tmp/chaosmaker-export-XXXXXX"));
    CHECK(dir.isValid());
    isolate(dir.path());
    audiofile::writeWav((dir.path() + "/Guitar.wav").toStdString(), tone(2, 48000), 48000, audiofile::WavFormat::Float32);

    EngineController controller(std::make_unique<SilentDevice>(), false);
    TrackListModelWrap tracks;
    tracks.setSampleRate(48000);
    controller.attachProject(&tracks);
    controller.setBpm(120.0);
    ExportDialogWrap exporter(&controller);
    const QUrl wav = QUrl::fromLocalFile(dir.path() + "/out.wav");
    CHECK(exporter.songEndBeats() == 0.0);
    CHECK(!exporter.startExport(wav, 0, 0, "wav24", 320, 0, false, 0));      // nothing to export yet

    ImportExportWrap job;
    job.setTrackModel(&tracks);
    job.setMediaFolder(dir.path() + "/media");
    CHECK(job.importFiles({QUrl::fromLocalFile(dir.path() + "/Guitar.wav")}, 0.0));
    CHECK(waitFor(job));
    CHECK(std::abs(exporter.songEndBeats() - 2.0) < 1e-6);                    // 1 s at 120 bpm

    // The whole song plus a 0.5 s tail, as 24-bit WAV.
    CHECK(!exporter.startExport(wav, 0, 0, "flac", 320, 0, false, 0));        // not a format
    CHECK(exporter.startExport(wav, 0, 0, "wav24", 320, 0.5, false, 0));
    CHECK(exporter.exporting());
    CHECK(!exporter.startExport(wav, 0, 0, "wav24", 320, 0.5, false, 0));     // one at a time
    bool ok = false;
    QString message;
    CHECK(waitForExport(exporter, ok, message));
    CHECK(ok && message.contains("out.wav") && !exporter.exporting());
    const auto rendered = audioimport::read(wav.toLocalFile().toStdString());
    CHECK(rendered->sampleRate == 48000.0 && rendered->frames == 48000 + 24000);
    float peak = 0;
    for (std::size_t i = 0; i < 48000; ++i) peak = std::max(peak, std::abs(rendered->channels[0][i]));
    CHECK(peak > 0.1f);
    CHECK(std::abs(rendered->channels[0][60000]) < 1e-5f);                      // the tail is silent here

    // The same as FLAC 24-bit: offered in the Format list, the same samples as the 24-bit WAV.
    const auto formats = exporter.formats();
    CHECK(formats.size() == 6 && formats[3].toMap()["key"] == "mp3");             // MP3 keeps its place
    CHECK(formats[5].toMap()["key"] == "flac24" && formats[5].toMap()["ext"] == "flac");
    CHECK(exporter.fileFilters("flac16") == QStringList{"FLAC audio (*.flac)"});
    const QUrl flac = QUrl::fromLocalFile(dir.path() + "/out.flac");
    CHECK(exporter.startExport(flac, 0, 0, "flac24", 320, 0.5, false, 0));
    CHECK(waitForExport(exporter, ok, message));
    CHECK(ok && message.contains("out.flac"));
    const auto lossless = audioimport::read(flac.toLocalFile().toStdString());
    CHECK(lossless && lossless->frames == rendered->frames && lossless->channels.size() == rendered->channels.size());
    bool same = lossless && lossless->frames == rendered->frames;
    for (std::size_t c = 0; same && c < rendered->channels.size(); ++c)
        same = lossless->channels[c] == rendered->channels[c];
    CHECK(same);

    // A time selection, normalised to -1 dBFS, as MP3.
    const QUrl mp3 = QUrl::fromLocalFile(dir.path() + "/part.mp3");
    CHECK(exporter.startExport(mp3, 0.5, 1.5, "mp3", 192, 0, true, -1.0));
    CHECK(waitForExport(exporter, ok, message));
    CHECK(ok);
    const auto decoded = audiofile::readMp3(mp3.toLocalFile().toStdString());
    CHECK(decoded.bitrateKbps == 192 && decoded.audio->sampleRate == 48000.0);
    CHECK(decoded.audio->frames == 24000);                                      // beats 0.5 .. 1.5 exactly
    peak = 0;
    for (const auto& c : decoded.audio->channels) for (float v : c) peak = std::max(peak, std::abs(v));
    CHECK(std::abs(peak - std::pow(10.0f, -1.0f / 20.0f)) < 0.03f);

    // Regions: each ticked one to its own file next to the chosen one, "Region 1 of 2" meanwhile.
    CHECK(tracks.addRegion(0, 1) > 0);
    const int second = tracks.addRegion(1, 2);
    CHECK(second > 0 && tracks.renameMark(second, "Out"));
    CHECK((exporter.rangeNames(false, true) == QStringList{"Whole song", "Regions"}));
    CHECK(exporter.rangeIsRegions(1, false, true) && !exporter.rangeIsRegions(0, false, true));
    CHECK(!exporter.startRangeExport(wav, 1, false, true, 0, 0, {}, "wav24", 320, 0, false, 0));
    CHECK(exporter.rangeMessage(1, false, true) == "Tick at least one region to export.");
    QVariantList ids;
    for (const auto& r : tracks.regions()) ids << r.toMap()["id"];
    CHECK(exporter.startRangeExport(wav, 1, false, true, 0, 0, ids, "wav24", 320, 0, false, 0));
    CHECK(exporter.exportStatus() == "Region 1 of 2");
    CHECK(waitForExport(exporter, ok, message));
    CHECK(ok && message == "Exported 2 regions." && exporter.exportStatus().isEmpty());
    const auto first = audioimport::read((dir.path() + "/out - Region 1.wav").toStdString());
    const auto last = audioimport::read((dir.path() + "/out - Out.wav").toStdString());
    CHECK(first && first->frames == 24000 && last && last->frames == 24000);
    peak = 0;
    for (float v : last->channels[0]) peak = std::max(peak, std::abs(v));
    CHECK(peak > 0.1f);                                                          // the second half of the take
    // The whole song through the same call still writes one file.
    CHECK(exporter.startRangeExport(QUrl::fromLocalFile(dir.path() + "/all.wav"), 0, false, true, 0, 0, ids, "wav16", 320, 0, false, 0));
    CHECK(waitForExport(exporter, ok, message));
    CHECK(ok && message.contains("all.wav"));

    // Stems: one file per track with clips, named after it; normalise is not offered for them.
    CHECK(!exporter.normaliseApplies(true) && exporter.normaliseApplies(false));
    CHECK(exporter.startRangeExport(QUrl::fromLocalFile(dir.path() + "/parts.flac"), 0, false, true, 0, 0, ids, "flac16", 320, 0, true, 0, true));
    CHECK(waitForExport(exporter, ok, message));
    CHECK(ok && message == "Exported 1 stem.");
    const auto stem = audioimport::read((dir.path() + "/parts - Guitar.flac").toStdString());
    CHECK(stem && stem->frames == 48000);

    // Cancel: no file is reported as written.
    CHECK(exporter.startExport(QUrl::fromLocalFile(dir.path() + "/cancel.wav"), 0, 0, "wav16", 320, 10.0, false, 0));
    exporter.cancelExport();
    CHECK(waitForExport(exporter, ok, message));
    CHECK(!ok && message.contains("cancelled"));
    controller.shutdownSession();
}
