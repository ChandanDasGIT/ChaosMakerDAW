#include "denoiseWrap.h"
#include "common/trackEffectsPanel/plugins/denoise.h"
#include "wrapper/common/engine/engineController.h"
#include "wrapper/common/trackListModelWrap.h"

#include <algorithm>
#include <cmath>

namespace {
const QString DenoiseType = QStringLiteral("denoise");

QVariantList toList(const std::vector<double>& values)
{
    QVariantList list;
    list.reserve(qsizetype(values.size()));
    for (const double v : values) list.append(v);
    return list;
}
}

DenoiseWrap::DenoiseWrap(QObject* parent) : QObject(parent)
{
    m_frequencies = denoiseview::frequencies();
    m_timer.setInterval(denoiseview::PollMs);
    connect(&m_timer, &QTimer::timeout, this, [this] { pollAnalyzer(m_timer.interval() / 1000.0); });
}

DenoiseWrap::~DenoiseWrap() { listen(false); }

QObject* DenoiseWrap::trackModel() const { return m_model; }

void DenoiseWrap::setTrackModel(QObject* model)
{
    auto* tracks = qobject_cast<TrackListModelWrap*>(model);
    if (tracks == m_model) return;
    if (m_changeConnection) disconnect(m_changeConnection);
    m_model = tracks;
    if (m_model)
        m_changeConnection = connect(m_model, &TrackListModelWrap::mixEffectChanged, this, [this](int id, const QString& type) {
            if (id == m_effectsId && type == DenoiseType) emit profileChanged();
        });
    emit trackModelChanged();
    emit profileChanged();
}

void DenoiseWrap::setEffectsId(int id)
{
    if (id == m_effectsId) return;
    listen(false);
    m_effectsId = id;
    clearSpectra();
    if (!m_message.isEmpty()) { m_message.clear(); emit messageChanged(); }
    if (m_analyzerEnabled) listen(true);
    emit effectsIdChanged();
    emit profileChanged();
}

void DenoiseWrap::setEngine(QObject* engine)
{
    if (engine == m_engine) return;
    listen(false);
    m_engine = engine;
    if (m_analyzerEnabled) listen(true);
    emit engineChanged();
}

void DenoiseWrap::setAnalyzerEnabled(bool on)
{
    if (on == m_analyzerEnabled) return;
    m_analyzerEnabled = on;
    listen(on);
    if (on) m_timer.start();
    else { m_timer.stop(); clearSpectra(); }
    emit analyzerEnabledChanged();
}

QVariantList DenoiseWrap::frequencies() const { return toList(m_frequencies); }

QVariantList DenoiseWrap::profile() const
{
    if (!m_model) return {};
    const auto settings = m_model->mixEffect(m_effectsId, mixfx::Denoise);
    if (!settings || settings->profile.empty()) return {};
    return toList(Denoise::curveDb(settings->profile, m_frequencies, sampleRate()));
}

bool DenoiseWrap::hasProfile() const
{
    if (!m_model) return false;
    const auto settings = m_model->mixEffect(m_effectsId, mixfx::Denoise);
    return settings && !settings->profile.empty();
}

bool DenoiseWrap::learn(double startBeat, double endBeat)
{
    if (!m_model) return false;
    m_message = m_model->learnNoise(m_effectsId, startBeat, endBeat);
    emit messageChanged();
    emit profileChanged();
    return m_message.isEmpty();
}

bool DenoiseWrap::forget()
{
    if (!m_model || !m_model->forgetNoise(m_effectsId)) return false;
    emit profileChanged();
    return true;
}

double DenoiseWrap::sampleRate() const
{
    return denoiseview::displayRate(m_model ? m_model->domain().project().tempo().sampleRate() : 0.0);
}

std::vector<std::shared_ptr<Denoise>> DenoiseWrap::processors() const
{
    std::vector<std::shared_ptr<Denoise>> result;
    auto* engine = qobject_cast<EngineController*>(m_engine);
    if (!engine) return result;
    for (const bool playback : {false, true})
        if (auto denoise = std::dynamic_pointer_cast<Denoise>(engine->mixEffectProcessor(m_effectsId, DenoiseType, playback)))
            result.push_back(std::move(denoise));
    return result;
}

void DenoiseWrap::listen(bool on)
{
    for (const auto& weak : m_listening)
        if (const auto processor = weak.lock()) processor->setAnalyzerListening(false);
    m_listening.clear();
    if (!on) return;
    for (const auto& processor : processors()) {
        processor->setAnalyzerListening(true);
        m_listening.push_back(processor);
    }
}

void DenoiseWrap::clearSpectra()
{
    m_in = {};
    m_out = {};
    const bool had = !m_input.isEmpty() || !m_output.isEmpty();
    m_input.clear();
    m_output.clear();
    if (had) emit spectrumChanged();
}

void DenoiseWrap::pollAnalyzer(double elapsedSeconds)
{
    // The engine replaces processors when the chain or the device changes: follow it.
    const auto current = processors();
    bool same = current.size() == m_listening.size();
    for (std::size_t i = 0; same && i < current.size(); ++i) same = m_listening[i].lock() == current[i];
    if (!same) listen(true);

    m_in.take(current, false);
    m_out.take(current, true);
    const auto input = toList(m_in.update(m_frequencies, sampleRate(), elapsedSeconds));
    const auto output = toList(m_out.update(m_frequencies, sampleRate(), elapsedSeconds));
    if (input == m_input && output == m_output) return;
    m_input = input;
    m_output = output;
    emit spectrumChanged();
}
