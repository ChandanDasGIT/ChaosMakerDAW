#pragma once

#include "common/trackEffectsPanel/plugins/chaosEq/chaoseqcurve.h"
#include "common/trackEffectsPanel/plugins/chaosEq/chaoseqview.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <vector>

class TrackListModelWrap;

// Chaos EQ (plan 6.2) in QML: one track's bands, the display curves and the live spectrum.
// Band edits go to the track through TrackListModelWrap::setChaosEq; the engine follows its
// chaosEqChanged signal. Display maths (frequency <-> x) belongs to the QML view.
class ChaosEqWrap : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QObject* trackModel READ trackModel WRITE setTrackModel NOTIFY trackModelChanged)
    Q_PROPERTY(int trackId READ trackId WRITE setTrackId NOTIFY trackIdChanged)
    // The EngineController, for the analyzer feed. Without it the spectrum stays empty.
    Q_PROPERTY(QObject* engine READ engine WRITE setEngine NOTIFY engineChanged)
    // Poll the analyzer about 30 times a second while true (the panel is visible).
    Q_PROPERTY(bool analyzerEnabled READ analyzerEnabled WRITE setAnalyzerEnabled NOTIFY analyzerEnabledChanged)

    // Bands in use: [{slot, shape, slope, frequency, gain, q, placement, bypass, solo,
    //                 usesGain, usesSlope, dynamic, dynamicActive, usesDynamics, threshold,
    //                 ratio, attack, release}], in slot order.
    Q_PROPERTY(QVariantList bands READ bands NOTIFY settingsChanged)
    Q_PROPERTY(int bandCount READ bandCount NOTIFY settingsChanged)
    Q_PROPERTY(bool canAddBand READ canAddBand NOTIFY settingsChanged)
    Q_PROPERTY(double outputGain READ outputGain WRITE setOutputGain NOTIFY settingsChanged)
    Q_PROPERTY(bool autoGain READ autoGain WRITE setAutoGain NOTIFY settingsChanged)
    Q_PROPERTY(double autoGainAmount READ autoGainAmount NOTIFY settingsChanged)
    Q_PROPERTY(bool linearPhase READ linearPhase WRITE setLinearPhase NOTIFY settingsChanged)
    Q_PROPERTY(QString linearPhaseHint READ linearPhaseHint NOTIFY trackModelChanged)
    // Display: frequencies (Hz, log spaced 20 Hz - 20 kHz), the summed curve (dB) and each
    // band's own curve ({slot: [dB...]}), all at those frequencies.
    Q_PROPERTY(QVariantList curveFrequencies READ curveFrequencies CONSTANT)
    Q_PROPERTY(QVariantList totalCurve READ totalCurve NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap bandCurves READ bandCurves NOTIFY settingsChanged)
    // Live spectrum (dBFS) at curveFrequencies; empty when there is nothing to show.
    Q_PROPERTY(QVariantList spectrum READ spectrum NOTIFY spectrumChanged)

    // Choices and limits for the controls.
    Q_PROPERTY(QVariantList shapes READ shapes CONSTANT)          // [{id, title}]
    Q_PROPERTY(QVariantList placements READ placements CONSTANT)  // [{id, title}]
    Q_PROPERTY(QVariantList slopes READ slopes CONSTANT)          // [6, 12, 24, 48]
    Q_PROPERTY(int maxBands READ maxBands CONSTANT)
    Q_PROPERTY(double minFrequency READ minFrequency CONSTANT)
    Q_PROPERTY(double maxFrequency READ maxFrequency CONSTANT)
    Q_PROPERTY(double minGain READ minGain CONSTANT)
    Q_PROPERTY(double maxGain READ maxGain CONSTANT)
    Q_PROPERTY(double minQ READ minQ CONSTANT)
    Q_PROPERTY(double maxQ READ maxQ CONSTANT)
    Q_PROPERTY(double minOutputGain READ minOutputGain CONSTANT)
    Q_PROPERTY(double maxOutputGain READ maxOutputGain CONSTANT)
    Q_PROPERTY(double minThreshold READ minThreshold CONSTANT)
    Q_PROPERTY(double maxThreshold READ maxThreshold CONSTANT)
    Q_PROPERTY(double minRatio READ minRatio CONSTANT)
    Q_PROPERTY(double maxRatio READ maxRatio CONSTANT)
    Q_PROPERTY(double minAttack READ minAttack CONSTANT)
    Q_PROPERTY(double maxAttack READ maxAttack CONSTANT)
    Q_PROPERTY(double minRelease READ minRelease CONSTANT)
    Q_PROPERTY(double maxRelease READ maxRelease CONSTANT)

public:
    static constexpr int CurvePoints = 256;

    explicit ChaosEqWrap(QObject* parent = nullptr);
    ~ChaosEqWrap() override;

    QObject* trackModel() const;
    void setTrackModel(QObject* model);
    int trackId() const { return m_trackId; }
    void setTrackId(int id);
    QObject* engine() const { return m_engine; }
    void setEngine(QObject* engine);
    bool analyzerEnabled() const { return m_analyzerEnabled; }
    void setAnalyzerEnabled(bool enabled);

    QVariantList bands() const;
    int bandCount() const { return chaoseq::bandsInUse(m_settings); }
    bool canAddBand() const { return validTrack() && chaoseq::firstFreeBand(m_settings) >= 0; }
    double outputGain() const { return m_settings.outputGainDb; }
    void setOutputGain(double db);
    bool autoGain() const { return m_settings.autoGain; }
    void setAutoGain(bool enabled);
    double autoGainAmount() const { return chaoseq::autoGainDb(m_settings); }
    bool linearPhase() const { return m_settings.linearPhase; }
    void setLinearPhase(bool enabled);
    QString linearPhaseHint() const;
    QVariantList curveFrequencies() const;
    QVariantList totalCurve() const;
    QVariantMap bandCurves() const;
    QVariantList spectrum() const { return m_spectrum; }

    QVariantList shapes() const;
    QVariantList placements() const;
    QVariantList slopes() const;
    int maxBands() const { return chaoseq::MaxBands; }
    double minFrequency() const { return eqband::MinFrequencyHz; }
    double maxFrequency() const { return chaoseq::maxFrequency(sampleRate()); }
    double minGain() const { return eqband::MinGainDb; }
    double maxGain() const { return eqband::MaxGainDb; }
    double minQ() const { return eqband::MinQ; }
    double maxQ() const { return eqband::MaxQ; }
    double minOutputGain() const { return chaoseq::MinOutputDb; }
    double maxOutputGain() const { return chaoseq::MaxOutputDb; }
    double minThreshold() const { return chaoseq::MinThresholdDb; }
    double maxThreshold() const { return chaoseq::MaxThresholdDb; }
    double minRatio() const { return chaoseq::MinRatio; }
    double maxRatio() const { return chaoseq::MaxRatio; }
    double minAttack() const { return chaoseq::MinAttackMs; }
    double maxAttack() const { return chaoseq::MaxAttackMs; }
    double minRelease() const { return chaoseq::MinReleaseMs; }
    double maxRelease() const { return chaoseq::MaxReleaseMs; }

    // A new bell band at this point; returns its slot, or -1 (no track, or all 24 in use).
    // A band as the editor lists it (slot, shape, frequency, usesGain, gain, q, bypass).
    Q_INVOKABLE QString describeBand(const QVariantMap& band) const;
    Q_INVOKABLE int addBand(double frequencyHz, double gainDb);
    Q_INVOKABLE bool removeBand(int slot);
    // Changes any of: shape (id), slope (dB/oct), frequency, gain, q, placement (id), bypass,
    // solo, dynamic, threshold, ratio, attack, release. Values are clamped into range; unknown shape/placement ids or slopes refuse the
    // whole change. Solo is exclusive: soloing one band un-solos the others.
    Q_INVOKABLE bool setBand(int slot, const QVariantMap& changes);
    Q_INVOKABLE void removeAllBands();

    Q_INVOKABLE QString formatFrequency(double hz) const;
    Q_INVOKABLE QString formatGain(double db) const;
    Q_INVOKABLE QString formatQ(double q) const;
    Q_INVOKABLE QString formatThreshold(double db) const;
    Q_INVOKABLE QString formatRatio(double ratio) const;
    Q_INVOKABLE QString formatTime(double ms) const;
    Q_INVOKABLE QString shapeTitle(const QString& id) const;

    // Test hook: one analyzer poll with a given elapsed time (the timer calls this with the real one).
    void pollAnalyzer(double elapsedSeconds);

signals:
    void trackModelChanged();
    void trackIdChanged();
    void engineChanged();
    void analyzerEnabledChanged();
    void settingsChanged();
    void spectrumChanged();

private:
    bool validTrack() const;
    double sampleRate() const;
    void reload();
    bool commit(const chaoseq::Settings& settings);
    void updateCurves();
    void updateAnalyzerTimer();
    void stopListening();

    QPointer<TrackListModelWrap> m_trackModel;
    QPointer<QObject> m_engine;
    int m_trackId = -1;
    bool m_analyzerEnabled = false;
    chaoseq::Settings m_settings;
    chaoseq::Curve m_curve;
    QVariantList m_spectrum;
    chaoseq::SpectrumFeed m_feed;
    std::vector<double> m_frequencies;
    QTimer m_pollTimer;
    QElapsedTimer m_sincePoll;
};
