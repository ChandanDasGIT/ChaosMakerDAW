#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>
#include <QStringList>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include "exportDialog/exportdialog.h"

#include <atomic>
#include <memory>

class EngineController;

// The export dialog (restMap F2): file names, starting and cancelling an export, its progress.
// While it runs, live audio is silent and paused (EngineController::suspendForOfflineRender).
class ExportDialogWrap : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool exporting READ exporting NOTIFY exportChanged)
    Q_PROPERTY(double exportProgress READ exportProgress NOTIFY exportChanged)
    // "Region 2 of 5" while several files are written; "" otherwise.
    Q_PROPERTY(QString exportStatus READ exportStatus NOTIFY exportChanged)
    // The Tail slider (exportdialog::*TailSeconds).
    Q_PROPERTY(double minTailSeconds READ minTailSeconds CONSTANT)
    Q_PROPERTY(double maxTailSeconds READ maxTailSeconds CONSTANT)
    Q_PROPERTY(double tailStepSeconds READ tailStepSeconds CONSTANT)
    Q_PROPERTY(double defaultTailSeconds READ defaultTailSeconds CONSTANT)

public:
    explicit ExportDialogWrap(QObject* parent = nullptr);
    explicit ExportDialogWrap(EngineController* engine, QObject* parent = nullptr);

    bool exporting() const { return m_exporting; }
    double exportProgress() const { return m_exportProgress; }
    QString exportStatus() const { return m_exportStatus; }
    double minTailSeconds() const noexcept { return exportdialog::MinTailSeconds; }
    double maxTailSeconds() const noexcept { return exportdialog::MaxTailSeconds; }
    double tailStepSeconds() const noexcept { return exportdialog::TailStepSeconds; }
    double defaultTailSeconds() const noexcept { return exportdialog::DefaultTailSeconds; }

    // The Format box: {key, label, ext} for each choice, and the file chooser's filter for one.
    Q_INVOKABLE QVariantList formats() const;
    Q_INVOKABLE QStringList fileFilters(const QString& format) const;

    // The Range box: its names, the one offered first, and whether a choice is the regions
    // (the dialog then lists them to tick).
    Q_INVOKABLE QStringList rangeNames(bool hasSelection, bool hasRegions) const;
    Q_INVOKABLE int defaultRange(bool hasSelection) const;
    Q_INVOKABLE bool rangeIsRegions(int index, bool hasSelection, bool hasRegions) const;
    // Exports the Range choice: the whole song or the selection as startExport does, or every
    // ticked region to its own file next to `file`, one after another. False as startExport.
    // stems: one file per track instead of the mix (exportdialog::stemTracks).
    Q_INVOKABLE bool startRangeExport(const QUrl& file, int rangeIndex, bool hasSelection, bool hasRegions,
                                      double selectionStart, double selectionEnd, const QVariantList& regionIds,
                                      const QString& format, int mp3Kbps, double tailSeconds, bool normalise,
                                      double normalisePeakDb, bool stems = false);
    // Why startRangeExport() said no.
    Q_INVOKABLE QString rangeMessage(int rangeIndex, bool hasSelection, bool hasRegions, bool stems = false) const;
    // Whether the Normalise choice is used (not for stems).
    Q_INVOKABLE bool normaliseApplies(bool stems) const;

    // Renders startBeat..endBeat (endBeat <= startBeat: the whole song, from its start to the end
    // of its last clip) plus tailSeconds into `file` on a worker thread; exportFinished follows.
    // format: a formats() key, e.g. "wav16" (dithered), "flac24" or "mp3" (mp3Kbps 128..320). normalise: 0 off,
    // else the peak in dBFS (e.g. -1, 0) as normalisePeakDb with normalise true. False (with
    // exportFinished not sent) while recording, exporting or for an empty song / bad range.
    Q_INVOKABLE bool startExport(const QUrl& file, double startBeat, double endBeat, const QString& format,
                                 int mp3Kbps, double tailSeconds, bool normalise, double normalisePeakDb);
    Q_INVOKABLE void cancelExport();
    // The song's length in beats (to the end of its last clip); 0 when empty.
    Q_INVOKABLE double songEndBeats() const;

    // The file offered first: the project's name and folder (else "Untitled" in Music).
    Q_INVOKABLE QUrl defaultFile(const QUrl& projectFile, const QString& extension) const;
    Q_INVOKABLE QUrl folder(const QUrl& projectFile) const;
    Q_INVOKABLE QUrl withExtension(const QUrl& file, const QString& extension) const;
    Q_INVOKABLE QString fileLabel(const QUrl& file) const;
    // Why startExport() said no, for the whole song (selection false) or a selection.
    Q_INVOKABLE QString cannotStartMessage(bool selection) const;

signals:
    void exportChanged();
    void exportFinished(bool ok, const QString& message);

private:
    EngineController* engine() const;
    bool startJobs(const QUrl& file, exportdialog::Range range, double startBeat, double endBeat,
                   const std::vector<int>& regionIds, const QString& format, int mp3Kbps, double tailSeconds,
                   bool normalise, double normalisePeakDb, bool stems = false);

    QPointer<EngineController> m_engine;
    bool m_exporting = false;
    double m_exportProgress = 0.0;
    QString m_exportStatus;
    std::shared_ptr<std::atomic<bool>> m_cancel;
};
