#include "chaosEqWrap.h"

#include "wrapper/common/engine/engineController.h"
#include "wrapper/common/trackListModelWrap.h"
#include "common/trackEffectsPanel/plugins/chaosEq/chaoseqview.h"

#include <algorithm>
#include <cmath>
#include <span>

namespace {

QVariantList toList(std::span<const chaoseq::Choice> choices)
{
    QVariantList list;
    for (const auto& c : choices)
        list.append(QVariantMap{{"id", QString::fromUtf8(c.id.data(), qsizetype(c.id.size()))},
                                {"title", QString::fromUtf8(c.title.data(), qsizetype(c.title.size()))}});
    return list;
}

QString fromView(std::string_view text)
{
    return QString::fromUtf8(text.data(), qsizetype(text.size()));
}

QVariantList toList(const std::vector<double>& values)
{
    QVariantList list;
    list.reserve(qsizetype(values.size()));
    for (double v : values) list.append(v);
    return list;
}

} // namespace

ChaosEqWrap::ChaosEqWrap(QObject* parent)
    : QObject(parent)
{
    m_frequencies.resize(CurvePoints);
    for (int i = 0; i < CurvePoints; ++i) m_frequencies[std::size_t(i)] = chaoseq::curveFrequency(i, CurvePoints);
    m_pollTimer.setInterval(chaoseq::SpectrumFeed::PollMs);
    connect(&m_pollTimer, &QTimer::timeout, this, [this] {
        const double elapsed = m_sincePoll.isValid() ? m_sincePoll.restart() / 1000.0 : 0.0;
        if (!m_sincePoll.isValid()) m_sincePoll.start();
        pollAnalyzer(elapsed);
    });
    updateCurves();
}

ChaosEqWrap::~ChaosEqWrap()
{
    stopListening();
}

QObject* ChaosEqWrap::trackModel() const
{
    return m_trackModel;
}

void ChaosEqWrap::setTrackModel(QObject* model)
{
    auto* tracks = qobject_cast<TrackListModelWrap*>(model);
    if (tracks == m_trackModel) return;
    if (m_trackModel) disconnect(m_trackModel, nullptr, this, nullptr);
    m_trackModel = tracks;
    if (m_trackModel) {
        connect(m_trackModel, &TrackListModelWrap::chaosEqChanged, this, [this](int id) {
            if (id == m_trackId) reload();
        });
        // Loading a project or bringing a track back replaces the settings without chaosEqChanged.
        connect(m_trackModel, &TrackListModelWrap::projectChanged, this, &ChaosEqWrap::reload);
        connect(m_trackModel, &QObject::destroyed, this, &ChaosEqWrap::reload);
    }
    emit trackModelChanged();
    reload();
}

void ChaosEqWrap::setTrackId(int id)
{
    if (id == m_trackId) return;
    stopListening();
    m_trackId = id;
    m_feed.clear();
    m_spectrum.clear();
    emit trackIdChanged();
    emit spectrumChanged();
    reload();
    updateAnalyzerTimer();
}

void ChaosEqWrap::setEngine(QObject* engine)
{
    if (engine == m_engine) return;
    stopListening();
    m_engine = engine;
    emit engineChanged();
    updateAnalyzerTimer();
}

void ChaosEqWrap::setAnalyzerEnabled(bool enabled)
{
    if (enabled == m_analyzerEnabled) return;
    m_analyzerEnabled = enabled;
    if (!enabled) {
        stopListening();
        m_feed.clear();
        m_spectrum.clear();
        emit spectrumChanged();
    }
    emit analyzerEnabledChanged();
    updateAnalyzerTimer();
}

bool ChaosEqWrap::validTrack() const
{
    return m_trackModel && m_trackModel->chaosEq(m_trackId) != nullptr;
}

double ChaosEqWrap::sampleRate() const
{
    return chaoseq::displayRate(m_trackModel ? m_trackModel->project().tempo().sampleRate() : 0.0);
}

void ChaosEqWrap::reload()
{
    const auto* stored = m_trackModel ? m_trackModel->chaosEq(m_trackId) : nullptr;
    m_settings = stored ? *stored : chaoseq::Settings{};
    updateCurves();
    emit settingsChanged();
}

bool ChaosEqWrap::commit(const chaoseq::Settings& settings)
{
    if (!validTrack()) return false;
    // setChaosEq emits chaosEqChanged, which reloads this wrapper (and any other on the track).
    return m_trackModel->setChaosEq(m_trackId, settings);
}

void ChaosEqWrap::updateCurves()
{
    m_curve = chaoseq::curve(m_settings, sampleRate(), CurvePoints);
    m_feed.setSampleRate(sampleRate());
}

QVariantList ChaosEqWrap::bands() const
{
    QVariantList list;
    for (int slot = 0; slot < chaoseq::MaxBands; ++slot) {
        const auto& band = m_settings.bands[std::size_t(slot)];
        if (!band.inUse) continue;
        list.append(QVariantMap{
            {"slot", slot},
            {"shape", fromView(chaoseq::shapeName(band.filter.shape))},
            {"slope", eqband::dbPerOctave(band.filter.slope)},
            {"frequency", band.filter.frequencyHz},
            {"gain", band.filter.gainDb},
            {"q", band.filter.q},
            {"placement", fromView(chaoseq::placementName(band.placement))},
            {"bypass", band.bypassed},
            {"solo", band.solo},
            {"usesGain", eqband::usesGain(band.filter.shape)},
            {"usesSlope", eqband::usesSlope(band.filter.shape)},
            {"dynamic", band.dynamics.on},
            {"dynamicActive", chaoseq::dynamicsApply(band)},
            {"usesDynamics", eqband::usesGain(band.filter.shape)},
            {"threshold", band.dynamics.thresholdDb},
            {"ratio", band.dynamics.ratio},
            {"attack", band.dynamics.attackMs},
            {"release", band.dynamics.releaseMs},
        });
    }
    return list;
}

void ChaosEqWrap::setOutputGain(double db)
{
    if (const auto next = chaoseq::withOutputGain(m_settings, db)) commit(*next);
}

void ChaosEqWrap::setAutoGain(bool enabled)
{
    if (const auto next = chaoseq::withAutoGain(m_settings, enabled)) commit(*next);
}

void ChaosEqWrap::setLinearPhase(bool enabled)
{
    if (const auto next = chaoseq::withLinearPhase(m_settings, enabled)) commit(*next);
}

QString ChaosEqWrap::linearPhaseHint() const { return QString::fromStdString(chaoseq::linearPhaseHint(sampleRate())); }

QVariantList ChaosEqWrap::curveFrequencies() const
{
    return toList(m_frequencies);
}

QVariantList ChaosEqWrap::totalCurve() const
{
    return toList(m_curve.totalDb);
}

QVariantMap ChaosEqWrap::bandCurves() const
{
    QVariantMap map;
    for (int slot = 0; slot < chaoseq::MaxBands; ++slot) {
        const auto& values = m_curve.bandDb[std::size_t(slot)];
        if (!values.empty()) map.insert(QString::number(slot), toList(values));
    }
    return map;
}

QVariantList ChaosEqWrap::shapes() const
{
    return toList(chaoseq::shapeChoices());
}

QVariantList ChaosEqWrap::placements() const
{
    return toList(chaoseq::placementChoices());
}

QVariantList ChaosEqWrap::slopes() const
{
    QVariantList list;
    for (int slope : chaoseq::slopeChoices()) list.append(slope);
    return list;
}

int ChaosEqWrap::addBand(double frequencyHz, double gainDb)
{
    const auto added = validTrack() ? chaoseq::withNewBand(m_settings, frequencyHz, gainDb) : std::nullopt;
    return added && commit(added->settings) ? added->slot : -1;
}

bool ChaosEqWrap::removeBand(int slot)
{
    const auto next = chaoseq::withoutBand(m_settings, slot);
    return next && commit(*next);
}

bool ChaosEqWrap::setBand(int slot, const QVariantMap& changes)
{
    chaoseq::BandChange change;
    for (const auto& [key, out] : {std::pair{"frequency", &change.frequency}, std::pair{"gain", &change.gain}, std::pair{"q", &change.q},
                                   std::pair{"threshold", &change.threshold}, std::pair{"ratio", &change.ratio},
                                   std::pair{"attack", &change.attack}, std::pair{"release", &change.release}}) {
        if (!changes.contains(key)) continue;
        bool ok = false;
        const double value = changes.value(key).toDouble(&ok);
        *out = ok ? value : std::nan("");
    }
    if (changes.contains("shape")) change.shape = changes.value("shape").toString().toStdString();
    if (changes.contains("placement")) change.placement = changes.value("placement").toString().toStdString();
    if (changes.contains("slope")) change.slope = changes.value("slope").toInt();
    if (changes.contains("bypass")) change.bypass = changes.value("bypass").toBool();
    if (changes.contains("solo")) change.solo = changes.value("solo").toBool();
    if (changes.contains("dynamic")) change.dynamic = changes.value("dynamic").toBool();
    const auto next = chaoseq::withBandChange(m_settings, slot, change);
    return next && commit(*next);
}

void ChaosEqWrap::removeAllBands()
{
    if (const auto next = chaoseq::withoutBands(m_settings)) commit(*next);
}

QString ChaosEqWrap::formatFrequency(double hz) const { return QString::fromStdString(chaoseq::frequencyText(hz)); }
QString ChaosEqWrap::formatGain(double db) const { return QString::fromStdString(chaoseq::gainText(db)); }
QString ChaosEqWrap::formatQ(double q) const { return QString::fromStdString(chaoseq::qText(q)); }
QString ChaosEqWrap::formatThreshold(double db) const { return QString::fromStdString(chaoseq::thresholdText(db)); }
QString ChaosEqWrap::formatRatio(double ratio) const { return QString::fromStdString(chaoseq::ratioText(ratio)); }
QString ChaosEqWrap::formatTime(double ms) const { return QString::fromStdString(chaoseq::timeText(ms)); }

QString ChaosEqWrap::shapeTitle(const QString& id) const
{
    return fromView(chaoseq::shapeTitle(id.toStdString()));
}

void ChaosEqWrap::updateAnalyzerTimer()
{
    const bool run = m_analyzerEnabled && m_engine && m_trackId >= 0;
    if (run && !m_pollTimer.isActive()) {
        m_sincePoll.invalidate();
        m_pollTimer.start();
    } else if (!run && m_pollTimer.isActive()) {
        m_pollTimer.stop();
    }
}

void ChaosEqWrap::stopListening()
{
    auto* engine = qobject_cast<EngineController*>(m_engine);
    if (!engine || m_trackId < 0) return;
    m_feed.listen(engine->chaosEqProcessors(m_trackId), false);
}

void ChaosEqWrap::pollAnalyzer(double elapsedSeconds)
{
    auto* engine = qobject_cast<EngineController*>(m_engine);
    if (!engine || m_trackId < 0) return;
    if (!m_feed.poll(engine->chaosEqProcessors(m_trackId), m_frequencies, elapsedSeconds, sampleRate())) return;
    m_spectrum = toList(m_feed.levels());
    emit spectrumChanged();
}

QString ChaosEqWrap::describeBand(const QVariantMap& band) const
{
    return QString::fromStdString(chaoseq::bandDescription(
        band.value("slot").toInt(), shapeTitle(band.value("shape").toString()).toStdString(),
        formatFrequency(band.value("frequency").toDouble()).toStdString(), band.value("usesGain").toBool(),
        formatGain(band.value("gain").toDouble()).toStdString(), formatQ(band.value("q").toDouble()).toStdString(),
        band.value("bypass").toBool(), band.value("dynamicActive").toBool()));
}
