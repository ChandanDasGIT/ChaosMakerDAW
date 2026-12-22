#include "engineController.h"
#include "common/audiodevice/devicechoice.h"
#include "common/engine/enginerules.h"
#include "common/engine/instrumentsync.h"

#include "common/core/version.h"
#include "common/audiodevice/jackaudiodevice.h"
#include "common/engine/audioengine.h"
#include "common/engine/enginecommands.h"
#include "common/engine/enginesnapshot.h"
#include "topBar/appSettings/appsettings.h"
#include "wrapper/instruments/guitar/electric/electricWrap.h"
#include "instruments/guitar/electric/guitarsuite.h"
#include "instruments/common/instrumentfactory.h"
#include "instruments/drums/acoustic/drumkit.h"
#include "instruments/drums/electronic/electrodrums.h"
#include "instruments/harmonium/harmonium.h"
#include "instruments/synth/synth.h"
#include "instruments/guitar/bass/bassguitar.h"
#include "instruments/guitar/acoustic/nylon/nylonguitar.h"
#include "instruments/guitar/acoustic/steel/steelguitar.h"
#include "instruments/strings/strings.h"
#include "instruments/piano/piano.h"
#include "instruments/chords/chordsinstrument.h"
#include "common/persistence/projectdocument.h"
#include "common/persistence/effectchainjson.h"
#include "common/trackEffectsPanel/effectchain.h"
#include "common/processor/trackinput.h"

#include "trackList/trackmeter.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJSEngine>
#include <QProcess>
#include <QQmlEngine>
#include <algorithm>
#include <limits>
#include <cmath>
#include <memory>
#include <QSettings>
#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QUuid>
#include <QScopedValueRollback>

namespace {

// A new instrument for a track type, prepared before anything can run it.
void prepareInstrument(SnapshotBuilder::TrackEffects& fx, const std::string& type, double rate, int frames)
{
    auto instrument = createInstrument(type);
    if (instrument) instrument->prepare(rate, frames);
    fx.instrument = std::move(instrument);
    fx.instrumentType = type;
}

QString qtext(std::string_view v) { return QString::fromUtf8(v.data(), qsizetype(v.size())); }
QString qtext(const std::string& v) { return QString::fromStdString(v); }

std::vector<std::string> stdList(const QStringList& list)
{
    std::vector<std::string> out;
    for (const auto& item : list) out.push_back(item.toStdString());
    return out;
}

} // namespace

EngineController::EngineController(QObject* parent)
    : EngineController(std::make_unique<JackAudioDevice>(), true, parent) {}

EngineController::EngineController(std::unique_ptr<AudioDevice> device, bool discoverSystemDevices, QObject* parent)
    : AudioEngineWrap(std::move(device), parent)
{
    m_status = qtext(devicechoice::NotStarted);
    if (m_engine && m_engine->start(128)) {
        m_audioReady = true;
        for (const std::string& port : m_engine->inputNames())
            m_inputPorts.push_back(QString::fromStdString(port));
        for (const std::string& port : m_engine->outputNames())
            m_outputPorts.push_back(QString::fromStdString(port));
        if (m_inputPorts.isEmpty()) {
            setStatus(qtext(devicechoice::NoInputPorts));
        } else {
            selectInput(devicechoice::preferredInput(stdList(m_inputPorts)));
        }
        // The device connects a MIDI keyboard by itself (skipping the silent "Midi Through").
        if (discoverSystemDevices) discoverInputDevices();
    } else {
        setStatus(qtext(devicechoice::audioUnavailable(m_engine->lastError())));
    }
    if (discoverSystemDevices) discoverOutputDevices();
    else if (m_audioReady && !m_outputPorts.isEmpty())
        m_outputConnected = m_engine->connectOutput(m_outputPorts.first().toStdString(), m_outputPorts.value(1).toStdString());

    connect(this, &EngineController::transportChanged, this, [this] {
        if (m_project) m_project->setPlayhead(m_engine->position());
    });
    m_guitarSuite = new GuitarSuiteModel(this);
    connect(m_guitarSuite, &GuitarSuiteModel::inputTrimDbChanged, this, [this] {
        if (!m_project) m_engine->setInputTrimDb(m_guitarSuite->inputTrimDb());
    });
    connect(&m_meterTimer, &QTimer::timeout, this, [this] {
        const auto levels = m_engine->takeMonitorLevels();
        auto update = [this](const QString& key, float peak) {
            m_monitorLevels[key] = enginerules::meterDb(peak, m_monitorLevels.value(key, enginerules::MeterFloorDb).toDouble());
        };
        update(QStringLiteral("rawDb"), levels.raw);
        update(QStringLiteral("preFxDb"), levels.preFx);
        update(QStringLiteral("leftDb"), levels.left);
        update(QStringLiteral("rightDb"), levels.right);
        m_monitorLevels[QStringLiteral("rawClip")] = levels.rawClip;
        m_monitorLevels[QStringLiteral("preFxClip")] = levels.preFxClip;
        m_monitorLevels[QStringLiteral("leftClip")] = levels.leftClip;
        m_monitorLevels[QStringLiteral("rightClip")] = levels.rightClip;
        emit monitorLevelsChanged();
        QVariantMap trackLevels;
        for (const auto& [id,fx] : m_trackEffects) {
            const QString key=QString::number(id);
            const auto previous=m_trackLevels.value(key).toMap();
            QVariantMap levels;
            for(int c=0;c<2;++c) for(int output=0;output<2;++output) {
                auto& meter=output ? fx.meters->output[c] : fx.meters->input[c];
                const QString channel=(output ? QStringLiteral("output") : QStringLiteral("input"))+(c==0 ? "Left" : "Right");
                levels[channel+"Db"]=enginerules::meterDb(meter.takePeak(),previous.value(channel+"Db",enginerules::MeterFloorDb).toDouble());
                levels[channel+"Clip"]=meter.clipped();
            }
            for(const auto& tap : {std::pair<const char*,PeakMeter*>{"raw",&fx.meters->raw}, {"preFx",&fx.meters->preFx}}) {
                const QString name=QString::fromLatin1(tap.first);
                levels[name+"Db"]=enginerules::meterDb(tap.second->takePeak(),previous.value(name+"Db",enginerules::MeterFloorDb).toDouble());
                levels[name+"Clip"]=tap.second->clipped();
            }
            levels["leftDb"]=levels["outputLeftDb"]; levels["rightDb"]=levels["outputRightDb"];
            levels["leftClip"]=levels["outputLeftClip"]; levels["rightClip"]=levels["outputRightClip"];
            // The track card's meter (its output, or its input while armed or monitoring).
            if (const auto* track = m_project ? m_project->project().findTrack(id) : nullptr) {
                const QString from = qtext(trackmeter::source(*track));
                levels["meterLeftDb"]=levels[from+"LeftDb"]; levels["meterRightDb"]=levels[from+"RightDb"];
                levels["meterLeftClip"]=levels[from+"LeftClip"]; levels["meterRightClip"]=levels[from+"RightClip"];
            }
            trackLevels[key]=levels;
        }
        m_trackLevels=trackLevels;
        emit trackLevelsChanged();
        refreshAudioInfo();
    });
    m_meterTimer.start(50);
    const double rate = enginerules::deviceRate(m_engine->sampleRate());
    const int frames = enginerules::configuredFrames(m_engine->latency().captureFrames);
    m_guitarSuite->configure(rate, frames);
    m_guitarSuite->setPublisher([this](std::shared_ptr<GuitarSuite> chain) {
        queueGuitarSuite(std::move(chain));
    });
    connect(&m_snapshotTimer, &QTimer::timeout, this, [this] {
        if (!m_engine) return;
        m_engine->collectGarbage();
        pollTransport();
    });
    m_snapshotTimer.start(20);
    m_engine->post({EngineCommand::Type::SetStopAtEnd, stopPlaybackAtEnd() ? 1 : 0});
    m_sessionTimer.setSingleShot(true);
    m_sessionTimer.setInterval(1500);
    connect(&m_sessionTimer, &QTimer::timeout, this, &EngineController::saveSession);
    watchEffects(m_guitarSuite);
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, &EngineController::shutdownSession);
}

EngineController::~EngineController()
{
    m_engine->stop();
    m_recordingController.shutdown(nullptr, nullptr);
}

double EngineController::mixEffectReductionDb(int trackId, const QString& type) const
{
    const auto it = m_trackEffects.find(trackId);
    if (it == m_trackEffects.end()) return 0.0;
    return it->second.reductionDb(type.toStdString());
}

std::shared_ptr<MixEffect> EngineController::mixEffectProcessor(int trackId, const QString& type, bool playback) const
{
    const auto it = m_trackEffects.find(trackId);
    if (it == m_trackEffects.end()) return nullptr;
    const auto& set = playback ? it->second.playbackMixEffects : it->second.mixEffects;
    const auto effect = set.find(type.toStdString());
    return effect == set.end() ? nullptr : effect->second;
}

std::array<std::shared_ptr<ChaosEq>, 2> EngineController::chaosEqProcessors(int trackId) const
{
    const auto it = m_trackEffects.find(trackId);
    if (it == m_trackEffects.end()) return {};
    return {it->second.chaosEq, it->second.playbackChaosEq};
}

std::shared_ptr<Processor> EngineController::trackInstrument(int trackId) const
{
    const auto it = m_trackEffects.find(trackId);
    return it == m_trackEffects.end() ? nullptr : it->second.instrument;
}

EngineController* EngineController::instance()
{
    static auto* controller = new EngineController(QCoreApplication::instance());
    return controller;
}

QObject* EngineController::guitarSuite() const
{
    return m_guitarSuite;
}

void EngineController::queueGuitarSuite(std::shared_ptr<GuitarSuite> chain)
{
    if (m_project) return;
    m_engine->publishMonitor(SnapshotBuilder::buildMasterChainSnapshot(std::move(chain)));
}

void EngineController::watchEffects(GuitarSuiteModel* model)
{
    const auto changed = [this] { if (!m_restoring) { m_sessionTimer.start(); setProjectDirty(true); } };
    connect(model, &QAbstractItemModel::dataChanged, this, changed);
    connect(model, &GuitarSuiteModel::countChanged, this, changed);
    connect(model, &GuitarSuiteModel::inputTrimDbChanged, this, changed);
    connect(model, &GuitarSuiteModel::lastErrorChanged, this, [this, model] {
        if (!model->lastError().isEmpty()) setTransportMessage(model->lastError());
    });
    connect(model, &GuitarSuiteModel::busyChanged, this, [this, model] {
        // Async preset loaders commit after emitting busyChanged.
        QTimer::singleShot(0, model, [this] {
            if (!m_restoringPreset || effectsBusy()) return;
            m_restoringPreset = false;
            bool failed = !m_guitarSuite->lastError().isEmpty();
            for (const auto& [id, fx] : m_trackEffects) failed |= !fx.model->lastError().isEmpty();
            m_sessionSaveBlocked = failed;
            if (!failed) m_sessionTimer.start();
        });
    });
}

bool EngineController::effectsBusy() const
{
    if (m_guitarSuite->busy()) return true;
    for (const auto& [id, fx] : m_trackEffects) if (fx.model->busy()) return true;
    return false;
}

QObject* EngineController::trackEffects(int trackId)
{
    // A track, the master (G9) or a clip's effects (R2).
    if (!m_project || !m_project->project().effects(trackId)) return nullptr;
    const auto existing=m_trackEffects.find(trackId);
    if(existing!=m_trackEffects.end())return existing->second.model;
    bindTrackEffects(trackId,new GuitarSuiteModel(this));
    // A track coming back (undo of its removal) gets its pedalboard back.
    if (const auto kept = m_removedTrackEffects.find(trackId); kept != m_removedTrackEffects.end()) {
        m_trackEffects.at(trackId).model->restoreSessionData(std::string_view(kept->second));
        m_removedTrackEffects.erase(kept);
    }
    return m_trackEffects.at(trackId).model;
}

void EngineController::bindTrackEffects(int trackId, GuitarSuiteModel* model)
{
    QScopedValueRollback<bool> binding(m_bindingEffects,true);
    auto& fx=m_trackEffects[trackId];
    fx.model=model;
    fx.input = std::make_shared<TrackInput>();
    fx.playbackInput = std::make_shared<TrackInput>();
    const double rate = enginerules::deviceRate(m_engine->sampleRate());
    const int frames = enginerules::bufferFrames(m_engine->latency().captureFrames);
    fx.input->setTrimDb(fx.model->inputTrimDb());
    fx.input->prepare(rate, frames);
    fx.playbackInput->setTrimDb(fx.model->inputTrimDb()); fx.playbackInput->prepare(rate,frames);
    // The EQ effect; it runs only when on the track's effect list (bands set by syncTrackEq).
    fx.eq = std::make_shared<TenBandEq>(); fx.eq->prepare(rate, frames);
    fx.playbackEq = std::make_shared<TenBandEq>(); fx.playbackEq->prepare(rate, frames);
    fx.chaosEq = std::make_shared<ChaosEq>(); fx.chaosEq->prepare(rate, frames);
    fx.playbackChaosEq = std::make_shared<ChaosEq>(); fx.playbackChaosEq->prepare(rate, frames);
    fx.model->configure(rate, frames);
    if (m_project) {
        const auto* track = m_project->project().findTrack(trackId);
        if (track && track->kind == TrackKind::Instrument && !fx.instrument)
            prepareInstrument(fx, track->type, rate, frames);
    }
    connect(fx.model, &GuitarSuiteModel::inputTrimDbChanged, this, [this, trackId] {
        auto& fx = m_trackEffects.at(trackId);
        fx.input->setTrimDb(fx.model->inputTrimDb());
        fx.playbackInput->setTrimDb(fx.model->inputTrimDb());
    });
    watchEffects(fx.model);
    fx.model->setPublisher([this, trackId](std::shared_ptr<GuitarSuite> chain) {
        m_trackEffects.at(trackId).chain = std::move(chain);
        if(m_project && !m_restoring && !m_bindingEffects) { syncTrackEffects(); publishPlayback(); }
        if (!m_restoring) { m_sessionTimer.start(); setProjectDirty(true); }
    });
    fx.model->setPlaybackPublisher([this,trackId](std::shared_ptr<GuitarSuite> chain) {
        m_trackEffects.at(trackId).playbackChain=std::move(chain);
        if(!m_restoring && !m_bindingEffects)publishPlayback();
    });
    QQmlEngine::setObjectOwnership(fx.model, QQmlEngine::CppOwnership);
}

void EngineController::clearTrackEffects()
{
    m_monitoredTrack = -1;
    emit monitoredTrackChanged();
    for (auto& [id, fx] : m_trackEffects) delete fx.model;
    m_trackEffects.clear();
    m_removedTrackEffects.clear();
    m_trackLevels.clear(); emit trackLevelsChanged();
    m_engine->publishMonitor(SnapshotBuilder::buildEmptySnapshot());
}

void EngineController::syncTrackEffects()
{
    if (!m_project) return;
    const double rate = enginerules::deviceRate(m_engine ? m_engine->sampleRate() : 0.0);
    const int frames = enginerules::bufferFrames(m_engine ? m_engine->latency().captureFrames : 0);
    for (const auto& track : m_project->project().tracks()) {
        trackEffects(track->id);
        // Only a new instrument is prepared: an existing one may be playing on the audio thread.
        if (track->kind == TrackKind::Instrument) {
            auto& fx = m_trackEffects[track->id];
            if (enginerules::needsNewInstrument(fx.instrument != nullptr, fx.instrumentType, track->type))
                prepareInstrument(fx, track->type, rate, frames);
        }
        // Mixing plugins (restMap G7) are made when they first go on the chain.
        std::vector<std::string> types;
        for (const auto& slot : track->effects) types.push_back(slot.type);
        SnapshotBuilder::ensureMixEffects(m_trackEffects[track->id], types, rate, frames);
    }
    {   // The master track's effects (G9), made like a track's.
        const auto& master = m_project->project().master();
        trackEffects(master.id);
        std::vector<std::string> types;
        for (const auto& slot : master.effects) types.push_back(slot.type);
        SnapshotBuilder::ensureMixEffects(m_trackEffects[master.id], types, rate, frames);
    }
    // Clip effects (restMap R2): processors only for clips that have effects.
    for (const auto& track : m_project->project().tracks())
        for (const auto& clip : track->audioClips) {
            if (!clip.fx.hasEffects()) continue;
            const int id = Project::clipEffectsId(clip.id);
            trackEffects(id);
            std::vector<std::string> types;
            for (const auto& slot : clip.fx.effects) types.push_back(slot.type);
            SnapshotBuilder::ensureMixEffects(m_trackEffects[id], types, rate, frames);
        }
    SnapshotBuilder::syncTrackEq(m_project->project(), [this](int id) {
        auto it = m_trackEffects.find(id);
        return it != m_trackEffects.end() ? &it->second : nullptr;
    });
    for (auto it = m_trackEffects.begin(); it != m_trackEffects.end();) {
        if (!m_project->project().effects(it->first)) {   // gone: a track, or a clip with effects
            if (it->second.model) m_removedTrackEffects[it->first] = it->second.model->sessionDataStd();
            delete it->second.model;
            it = m_trackEffects.erase(it);
        } else ++it;
    }

    std::vector<std::string> ports;
    ports.reserve(m_inputPorts.size());
    for (const auto& p : m_inputPorts) ports.push_back(p.toStdString());

    auto result = SnapshotBuilder::syncRouting(
        m_project->project(),
        [this](int id) {
            auto it = m_trackEffects.find(id);
            return it != m_trackEffects.end() ? &it->second : nullptr;
        },
        m_selectedInput.toStdString(),
        ports,
        m_engine->inputChannelCapacity(),
        [this](const std::string& src) { return m_engine->connectInputChannel(src); },
        [this]() { return m_engine->lastError(); });

    m_trackRoutingError = QString::fromStdString(result.error);
    m_monitoredTrack = result.monitoredTrack;
    if (result.cleanMonitorEnabled != m_monitorEnabled) {
        setCleanMonitorEnabled(result.cleanMonitorEnabled);
    }
    emit monitoredTrackChanged();
    if (!m_trackRoutingError.isEmpty()) setStatus(m_trackRoutingError);
}

EngineController* EngineController::create(QQmlEngine*, QJSEngine*)
{
    auto* controller = instance();
    QQmlEngine::setObjectOwnership(controller, QQmlEngine::CppOwnership);   // QML must not delete it
    return controller;
}

QString EngineController::version() const
{
    return QString::fromUtf8(engineVersion());
}

int EngineController::selectedBufferSize() const
{
    return m_engine ? m_engine->latency().captureFrames : 0;
}

void EngineController::setCleanMonitorEnabled(bool enabled)
{
    if (!m_engine || !m_audioReady)
        return;
    EngineCommand command;
    command.type = EngineCommand::Type::SetCleanMonitor;
    command.a = enabled ? 1 : 0;
    if (m_engine->post(command)) {
        m_monitorEnabled = enabled;
        emit monitoredTrackChanged();
        updateAudioStatus();
    }
}

bool EngineController::selectInput(int index)
{
    if (takeBusy()) return false;
    if (!m_engine || !m_audioReady || index < 0 || index >= m_inputPorts.size())
        return false;
    const QString source = m_inputPorts[index];
    m_selectedInput = source;
    m_selectedInputIndex = index;
    emit audioRoutingChanged();
    if(m_project) {
        syncTrackEffects(); publishPlayback();
        if(!monitoredTracks().empty()) { m_connectionError.clear(); updateAudioStatus(); return true; }
    }
    if (m_monitorInputOverride.isEmpty()) {
        m_inputConnected = m_engine->connectInput(source.toStdString());
        if (!m_inputConnected) {
            m_connectionError = qtext(devicechoice::inputFailed(m_engine->lastError()));
            setStatus(m_connectionError);
            return false;
        }
        m_activeInput = source;
    }
    m_connectionError.clear();
    updateAudioStatus();
    return true;
}

bool EngineController::setOutputDevice(int index)
{
    if (index < 0 || index >= m_outputDeviceNames.size())
        return false;
    const QString sinkName = m_outputDeviceNames[index];
    auto* process = new QProcess(this);
    connect(process, &QProcess::finished, this,
            [this, process, index](int exitCode, QProcess::ExitStatus) {
        const QString error = QString::fromLocal8Bit(process->readAllStandardError()).trimmed();
        if (exitCode != 0) {
            m_connectionError = qtext(devicechoice::outputChangeFailed(error.toStdString()));
            setStatus(m_connectionError);
            process->deleteLater();
            return;
        }
        m_connectionError.clear();
        if (m_audioReady)
            connectOutputDevicePorts(m_outputDevices.value(index));
        m_selectedOutputIndex = index;
        emit outputDeviceChanged();
        updateAudioStatus();
        process->deleteLater();
    });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError) {
        if (process->error() == QProcess::FailedToStart) {
            m_connectionError = qtext(devicechoice::PactlMissingForChange);
            setStatus(m_connectionError);
            process->deleteLater();
        }
    });
    process->start(QStringLiteral("pactl"), {QStringLiteral("set-default-sink"), sinkName});
    return true;
}

bool EngineController::setBufferSize(int frames)
{
    if (!m_engine || !m_audioReady || !bufferSizes().contains(QString::number(frames)))
        return false;
    if (!m_engine->setBufferSize(frames)) {
        m_connectionError = QString::fromStdString(enginerules::bufferNotChanged(frames));
        setStatus(m_connectionError);
        return false;
    }
    m_connectionError.clear();
    if (m_guitarSuite) m_guitarSuite->configure(m_engine->sampleRate(), frames);
    for (auto& [id, fx] : m_trackEffects) {
        // Replace input state rather than preparing a processor the audio thread may own.
        auto input = std::make_shared<TrackInput>();
        input->setTrimDb(fx.model->inputTrimDb());
        input->prepare(m_engine->sampleRate(), frames);
        fx.input = std::move(input);
        fx.playbackInput=std::make_shared<TrackInput>();
        fx.playbackInput->setTrimDb(fx.model->inputTrimDb()); fx.playbackInput->prepare(m_engine->sampleRate(),frames);
        fx.eq=std::make_shared<TenBandEq>(); fx.eq->prepare(m_engine->sampleRate(),frames);
        fx.playbackEq=std::make_shared<TenBandEq>(); fx.playbackEq->prepare(m_engine->sampleRate(),frames);
        fx.chaosEq=std::make_shared<ChaosEq>(); fx.chaosEq->prepare(m_engine->sampleRate(),frames);
        fx.playbackChaosEq=std::make_shared<ChaosEq>(); fx.playbackChaosEq->prepare(m_engine->sampleRate(),frames);
        SnapshotBuilder::remakeMixEffects(fx, m_engine->sampleRate(), frames);   // fresh: the old ones may be playing
        fx.model->configure(m_engine->sampleRate(), frames);
        if (fx.instrument && m_project) {
            if (const auto* track = m_project->project().findTrack(id))
                prepareInstrument(fx, track->type, m_engine->sampleRate(), frames);
        }
    }
    syncTrackEffects();
    publishPlayback();                                     // put the new processors on the audio thread
    emit bufferSizeChanged();
    updateAudioStatus();
    return true;
}

void EngineController::setCleanMonitorGain(double gain)
{
    if (!m_engine || !m_audioReady || !std::isfinite(gain))
        return;
    EngineCommand command;
    command.type = EngineCommand::Type::SetCleanMonitorGain;
    command.value = static_cast<float>(enginerules::gain(gain));
    m_engine->post(command);
}

void EngineController::setCleanMonitorEqBands(const QVariantList& bands)
{
    if (!m_engine || !m_audioReady)
        return;
    for (int band = 0; band < 10 && band < bands.size(); ++band)
        m_engine->setMonitorEqBand(band, static_cast<float>(bands[band].toDouble()));
}

QString EngineController::inputPortForDevice(int index) const
{
    return index >= 0 && index < m_inputDevicePorts.size() ? m_inputDevicePorts[index] : QString{};
}

void EngineController::discoverOutputDevices()
{
    auto* process = new QProcess(this);
    connect(process, &QProcess::finished, this,
            [this, process](int exitCode, QProcess::ExitStatus) {
        const QByteArray json = process->readAllStandardOutput();
        const QString error = QString::fromLocal8Bit(process->readAllStandardError()).trimmed();
        process->deleteLater();
        if (exitCode != 0) {
            setStatus(qtext(devicechoice::listOutputsFailed(error.toStdString())));
            return;
        }
        const auto sinks = devicechoice::parseSinks(json.toStdString());
        QStringList names;
        QStringList descriptions;
        for (const auto& sink : sinks) { names.push_back(qtext(sink.name)); descriptions.push_back(qtext(sink.description)); }
        m_outputDeviceNames = names;
        const bool namesChanged = m_outputDevices != descriptions;
        m_outputDevices = descriptions;
        if (namesChanged)
            emit outputDevicesChanged();
        if (m_outputDeviceNames.isEmpty()) {
            setStatus(qtext(devicechoice::NoOutputDevices));
            return;
        }

        auto* defaultProcess = new QProcess(this);
        connect(defaultProcess, &QProcess::finished, this,
                [this, defaultProcess, sinks](int, QProcess::ExitStatus) {
            const QString defaultName = QString::fromLocal8Bit(defaultProcess->readAllStandardOutput()).trimmed();
            defaultProcess->deleteLater();
            setOutputDevice(devicechoice::defaultSink(sinks, defaultName.toStdString()));
        });
        defaultProcess->start(QStringLiteral("pactl"), {QStringLiteral("get-default-sink")});
    });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError) {
        if (process->error() == QProcess::FailedToStart) {
            setStatus(qtext(devicechoice::PactlMissing));
            process->deleteLater();
        }
    });
    process->start(QStringLiteral("pactl"), {QStringLiteral("-f"), QStringLiteral("json"),
                                                QStringLiteral("list"), QStringLiteral("sinks")});
}

void EngineController::discoverInputDevices()
{
    auto* process = new QProcess(this);
    connect(process, &QProcess::finished, this,
            [this, process](int exitCode, QProcess::ExitStatus) {
        const QByteArray json = process->readAllStandardOutput();
        process->deleteLater();
        if (exitCode != 0)
            return;

        QStringList devices;
        QStringList ports;
        for (const auto& device : devicechoice::inputDevices(json.toStdString(), stdList(m_inputPorts))) {
            devices.push_back(qtext(device.description));
            ports.push_back(qtext(device.port));
        }
        if (devices != m_inputDevices || ports != m_inputDevicePorts) {
            m_inputDevices = devices;
            m_inputDevicePorts = ports;
            emit inputDevicesChanged();
        }
    });
    process->start(QStringLiteral("pactl"), {QStringLiteral("-f"), QStringLiteral("json"),
                                                QStringLiteral("list"), QStringLiteral("sources")});
}

void EngineController::connectOutputDevicePorts(const QString& description)
{
    const auto pair = devicechoice::outputPorts(description.toStdString(), stdList(m_outputPorts));
    const QString left = qtext(pair.left), right = qtext(pair.right);
    if (left.isEmpty()) {
        m_outputConnected = false;
        m_connectionError = qtext(devicechoice::NoPlaybackPorts);
        return;
    }
    m_outputConnected = m_engine->connectOutput(left.toStdString(), right.toStdString());
    if (m_outputConnected) {
        m_selectedOutputLeft = left;
        m_selectedOutputRight = right;
    } else {
        m_connectionError = qtext(devicechoice::outputFailed(m_engine->lastError()));
    }
}

bool EngineController::setCleanMonitorInput(const QString& port)
{
    if (takeBusy()) return false;
    if (!m_engine || !m_audioReady)
        return false;
    m_monitorInputOverride = port;
    const QString source = port.isEmpty() ? m_selectedInput : port;
    if (source.isEmpty()) {
        m_inputConnected = false;
        updateAudioStatus();
        return false;
    }
    if (!m_inputPorts.contains(source)) {
        m_inputConnected = false;
        m_connectionError = qtext(devicechoice::trackInputUnavailable(source.toStdString()));
        setStatus(m_connectionError);
        return false;
    }
    m_inputConnected = m_engine->connectInput(source.toStdString());
    if (!m_inputConnected) {
        m_connectionError = qtext(devicechoice::trackInputFailed(m_engine->lastError()));
        setStatus(m_connectionError);
        return false;
    }
    m_activeInput = source;
    m_connectionError.clear();
    updateAudioStatus();
    return true;
}

void EngineController::updateAudioStatus()
{
    if (!m_audioReady)
        return;
    // Rate, buffer and latency are shown by the status strip's own readouts.
    refreshAudioInfo();
    setStatus(qtext(devicechoice::audioStatus({m_monitorEnabled, m_inputConnected, m_outputConnected, m_connectionError.toStdString(),
                                               m_activeInput.toStdString(), m_selectedOutputLeft.toStdString()})));
}

void EngineController::refreshAudioInfo()
{
    const double rate = m_audioReady && m_engine ? m_engine->sampleRate() : 0.0;
    const DeviceLatency latency = m_audioReady && m_engine ? m_engine->latency() : DeviceLatency{};
    const int frames = latency.captureFrames;
    const std::uint64_t xruns = m_engine ? m_engine->xrunCount() : 0;
    if (rate == m_infoRate && frames == m_infoFrames && xruns == m_infoXruns
        && latency.captureFrames == m_infoCapture && latency.playbackFrames == m_infoPlayback
        && latency.roundTripFrames == m_infoRoundTrip) return;
    m_infoRate = rate; m_infoFrames = frames; m_infoXruns = xruns;
    m_infoCapture = latency.captureFrames; m_infoPlayback = latency.playbackFrames;
    m_infoRoundTrip = latency.roundTripFrames;
    emit audioInfoChanged();
}

int EngineController::requestedBufferFrames() const
{
    return m_engine ? m_engine->latency().requestedBufferFrames : 0;
}

void EngineController::resetXruns()
{
    if (m_engine) m_engine->resetXruns();
    refreshAudioInfo();
}

void EngineController::setStatus(const QString& status)
{
    if (m_status == status)
        return;
    m_status = status;
    emit statusChanged();
}

void EngineController::setCountInEnabled(bool enabled) {
    if (takeBusy() || enabled==m_countInEnabled) return;
    m_countInEnabled=enabled; emit countInSettingsChanged();
}
// The project's tempo and meter changes over the transport's live BPM, meter and the given rate.
TempoMap EngineController::transportTempo(double rate) const {
    return (m_project ? m_project->project().tempo() : TempoMap{}).withBase(m_bpm, m_numerator, m_denominator, rate);
}
double EngineController::engineRate() const { return enginerules::deviceRate(m_engine->sampleRate()); }
// The count-in clicks in the tempo and meter where recording starts.
TempoMap::Section EngineController::countInSection() const {
    return transportTempo(engineRate()).sectionAt(positionBeats());
}
bool EngineController::countingIn() const { return m_engine->countInSamplesRemaining()>0; }
int EngineController::countInBeatsRemaining() const {
    const auto section=countInSection();
    return enginerules::countInBeats(double(m_engine->countInSamplesRemaining()),section.bpm,section.denominator,engineRate());
}

bool EngineController::postMetronome(bool enabled, double volume) {
    EngineCommand command; command.type=EngineCommand::Type::SetMetronome;
    command.a=enabled; command.value=float(volume);
    if (!m_engine->post(command)) { setTransportMessage(qtext(enginerules::QueueFull)); return false; }
    m_metronomeEnabled=enabled; m_metronomeVolume=volume; emit metronomeChanged(); return true;
}
void EngineController::setMetronomeEnabled(bool enabled) {
    if (enabled!=m_metronomeEnabled) postMetronome(enabled,m_metronomeVolume);
}
void EngineController::setMetronomeVolume(double volume) {
    if (enginerules::validMetronomeVolume(volume) && volume!=m_metronomeVolume)
        postMetronome(m_metronomeEnabled,volume);
}

void EngineController::setBpm(double bpm)
{
    if (countingIn() || !m_engine || !m_engine->setTempoBpm(bpm) || m_bpm == bpm) return;
    m_bpm = bpm;
    if (m_repeating && !takeBusy()) postRepeatLoop();
    if (m_project) m_project->setTempo(bpm, m_numerator, m_denominator);
    emit bpmChanged(); emit transportChanged();
    if (!m_restoring) m_sessionTimer.start();
}

void EngineController::clearMonitorClips()
{
    if (m_engine) m_engine->clearMonitorClips();
}

void EngineController::clearTrackClips(int trackId)
{
    const auto it=m_trackEffects.find(trackId);
    if(it!=m_trackEffects.end())it->second.meters->clearClips();
}

void EngineController::setMasterVolume(double volume)
{
    if (!std::isfinite(volume)) return;
    const double clamped = enginerules::gain(volume);
    if (m_masterVolume == clamped) return;
    m_masterVolume = clamped;
    if (m_engine) m_engine->setMasterVolume(static_cast<float>(clamped));
    if (m_project && m_project->masterVolume() != clamped) {
        m_project->setMasterVolume(clamped);
    }
    emit masterVolumeChanged();
    if (!m_restoring) m_sessionTimer.start();
}

void EngineController::setMasterMuted(bool muted)
{
    if (m_masterMuted == muted) return;
    m_masterMuted = muted;
    if (m_engine) m_engine->setMasterMuted(muted);
    if (m_project && m_project->masterMuted() != muted) {
        m_project->setMasterMuted(muted);
    }
    emit masterMutedChanged();
    if (!m_restoring) m_sessionTimer.start();
}

namespace {
QString sessionPath() {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QLatin1Char('/') + qtext(enginerules::SessionFile);
}
}
bool EngineController::playing() const { return m_engine->playing(); }
bool EngineController::recording() const { return m_engine->recording(); }
double EngineController::positionSeconds() const {
    const double rate = m_engine->sampleRate();
    return double(m_engine->position()) / enginerules::deviceRate(rate);
}
double EngineController::positionBeats() const { return transportTempo(engineRate()).beatAt(m_engine->position()); }
bool EngineController::restoreSessionOnStartup() const {
    return QSettings().value(QStringLiteral("session/restoreOnStartup"), false).toBool();
}
void EngineController::setRestoreSessionOnStartup(bool enabled) {
    QSettings settings; settings.setValue(QStringLiteral("session/restoreOnStartup"), enabled); settings.sync();
    if (settings.status() != QSettings::NoError) { setTransportMessage(qtext(enginerules::StartupNotSaved)); return; }
    emit restoreSessionOnStartupChanged();
    if (enabled) saveSession();
}
bool EngineController::stopPlaybackAtEnd() const {
    return QSettings().value(QString::fromLatin1(AppSettings::KeyStopPlaybackAtEnd), true).toBool();
}
void EngineController::setStopPlaybackAtEnd(bool enabled) {
    if (enabled == stopPlaybackAtEnd()) return;
    if (!m_engine->post({EngineCommand::Type::SetStopAtEnd, enabled ? 1 : 0})) {
        setTransportMessage(qtext(enginerules::QueueFull)); return;
    }
    QSettings settings; settings.setValue(QString::fromLatin1(AppSettings::KeyStopPlaybackAtEnd), enabled); settings.sync();
    if (settings.status() != QSettings::NoError) setTransportMessage(qtext(enginerules::StopAtEndNotSaved));
    emit stopPlaybackAtEndChanged();
}
bool EngineController::recordingLatencyCompensation() const {
    return QSettings().value(QString::fromLatin1(AppSettings::KeyRecordingLatencyCompensation), true).toBool();
}
void EngineController::setRecordingLatencyCompensation(bool enabled) {
    if (enabled == recordingLatencyCompensation()) return;
    QSettings settings; settings.setValue(QString::fromLatin1(AppSettings::KeyRecordingLatencyCompensation), enabled); settings.sync();
    if (settings.status() != QSettings::NoError) setTransportMessage(qtext(enginerules::LatencyNotSaved));
    emit recordingLatencyChanged();
}
double EngineController::recordingExtraOffsetMs() const {
    const double ms = QSettings().value(QString::fromLatin1(AppSettings::KeyRecordingExtraOffsetMs), 0.0).toDouble();
    return enginerules::recordingOffsetMs(ms);
}
void EngineController::setRecordingExtraOffsetMs(double ms) {
    if (!std::isfinite(ms)) return;
    ms = enginerules::recordingOffsetMs(ms);
    if (ms == recordingExtraOffsetMs()) return;
    QSettings settings; settings.setValue(QString::fromLatin1(AppSettings::KeyRecordingExtraOffsetMs), ms); settings.sync();
    if (settings.status() != QSettings::NoError) setTransportMessage(qtext(enginerules::OffsetNotSaved));
    emit recordingLatencyChanged();
}
double EngineController::reportedRoundTripMs() const {
    const double rate = m_engine ? m_engine->sampleRate() : 0.0;
    return m_audioReady && rate > 0 ? m_engine->latency().roundTripFrames * 1000.0 / rate : 0.0;
}
void EngineController::setTransportMessage(const QString& message) {
    // Sent even when it repeats: the status strip shows it again over a newer device status.
    m_transportMessage = message; emit transportMessageChanged();
}
void EngineController::attachProject(TrackListModelWrap* model) {
    if (!model || m_project == model) return;
    if (m_project) disconnect(m_project, nullptr, this, nullptr);
    clearTrackEffects();
    m_restoringPreset = false;
    m_sessionSaveBlocked = false;
    m_project = model;
    m_repeatStartBeat=0; m_repeatEndBeat=0;
    model->setSampleRate(enginerules::deviceRate(m_engine->sampleRate()));
    m_restoring = true;
    if (restoreSessionOnStartup()) {
        const QString path = sessionPath();
        if (QFile::exists(path)) {
            persistence::ProjectFileContent content;
            std::string error;
            const double rate = enginerules::deviceRate(m_engine->sampleRate());
            if (!persistence::ProjectDocument::loadFromFile(path.toStdString(), content, error, rate)) {
                m_sessionSaveBlocked = true;
                setTransportMessage(qtext(enginerules::sessionNotLoaded(error)));
            } else {
                model->replaceDocument(std::move(content.project), std::move(content.audio), std::move(content.mediaPaths));
                m_numerator = model->project().tempo().numerator(); m_denominator = model->project().tempo().denominator();
                setBpm(model->project().tempo().bpm()); emit meterChanged();
                setTransportMessage(QString::fromStdString(content.warning));
                m_sessionSaveBlocked = false;
                int row = 0;
                for (const auto& track : model->project().tracks()) {
                    auto* fx = qobject_cast<GuitarSuiteModel*>(trackEffects(track->id));
                    const auto& state = content.trackEffectsJson[row];
                    // Empty: the document dropped this pedalboard (no GuitarSuite on the track).
                    if (!state.empty() && !fx->restoreSessionData(state)) {
                        m_sessionSaveBlocked = true;
                        setTransportMessage(qtext(enginerules::pedalsNotRestored(fx->lastError().toStdString())));
                    }
                    ++row;
                }
                if (effectsBusy()) {
                    m_restoringPreset = !m_sessionSaveBlocked;
                    m_sessionSaveBlocked = true;
                }
            }
        }
    }
    m_restoring = false;
    setMasterVolume(model->masterVolume());
    setMasterMuted(model->masterMuted());
    connect(model, &TrackListModelWrap::masterVolumeChanged, this, [this] {
        if (m_project) setMasterVolume(m_project->masterVolume());
    });
    connect(model, &TrackListModelWrap::masterMutedChanged, this, [this] {
        if (m_project) setMasterMuted(m_project->masterMuted());
    });
    connect(model, &TrackListModelWrap::projectChanged, this, &EngineController::refreshProject);
    // Chaos EQ edits: copy the settings into the track's processors; no playback rebuild.
    connect(model, &TrackListModelWrap::chaosEqChanged, this, [this](int trackId) {
        if (!m_project) return;
        const auto* settings = m_project->chaosEq(trackId);
        const auto it = m_trackEffects.find(trackId);
        if (!settings || it == m_trackEffects.end()) return;
        if (it->second.chaosEq) it->second.chaosEq->setSettings(*settings);
        if (it->second.playbackChaosEq) it->second.playbackChaosEq->setSettings(*settings);
        if (!m_restoring) { m_sessionTimer.start(); setProjectDirty(true); }
    });
    // Mixing plugin edits (restMap G7): into the track's processors; no playback rebuild.
    connect(model, &TrackListModelWrap::mixEffectChanged, this, [this](int trackId, const QString& type) {
        if (!m_project) return;
        const auto settings = m_project->domain().mixEffect(trackId, type.toStdString());
        const auto it = m_trackEffects.find(trackId);
        if (!settings || it == m_trackEffects.end()) return;
        for (auto* set : {&it->second.mixEffects, &it->second.playbackMixEffects})
            if (const auto effect = set->find(type.toStdString()); effect != set->end() && effect->second)
                effect->second->apply(*settings);
        if (!m_restoring) { m_sessionTimer.start(); setProjectDirty(true); }
    });
    // Harmonium edits: straight into the track's instrument; no playback rebuild.
    connect(model, &TrackListModelWrap::harmoniumChanged, this, [this](int trackId) {
        if (!m_project) return;
        const auto* settings = m_project->harmonium(trackId);
        const auto it = m_trackEffects.find(trackId);
        if (!settings || it == m_trackEffects.end()) return;
        instrumentsync::apply(it->second.instrument.get(), *settings);
        if (!m_restoring) { m_sessionTimer.start(); setProjectDirty(true); }
    });
    // Drum kit edits: the kit rebuilds its zones in the background; no playback rebuild.
    connect(model, &TrackListModelWrap::drumKitChanged, this, [this](int trackId) {
        if (!m_project) return;
        const auto* settings = m_project->drumKit(trackId);
        const auto it = m_trackEffects.find(trackId);
        if (!settings || it == m_trackEffects.end()) return;
        instrumentsync::apply(it->second.instrument.get(), *settings);
        if (!m_restoring) { m_sessionTimer.start(); setProjectDirty(true); }
    });
    // Piano edits: the piano rebuilds its zones in the background; no playback rebuild.
    connect(model, &TrackListModelWrap::pianoChanged, this, [this](int trackId) {
        if (!m_project) return;
        const auto* settings = m_project->piano(trackId);
        const auto it = m_trackEffects.find(trackId);
        if (!settings || it == m_trackEffects.end()) return;
        instrumentsync::apply(it->second.instrument.get(), *settings);
        if (!m_restoring) { m_sessionTimer.start(); setProjectDirty(true); }
    });
    // Chords edits (strips, autoplay, volume, bass with chords): straight into the track's
    // player; no playback rebuild.
    connect(model, &TrackListModelWrap::chordsChanged, this, [this](int trackId) {
        if (!m_project) return;
        const auto* settings = m_project->chords(trackId);
        const auto it = m_trackEffects.find(trackId);
        if (!settings || it == m_trackEffects.end()) return;
        instrumentsync::apply(it->second.instrument.get(), *settings);
        if (!m_restoring) { m_sessionTimer.start(); setProjectDirty(true); }
    });
    // Synth edits: straight into the track's synth (atomic parameters); no playback rebuild.
    connect(model, &TrackListModelWrap::synthChanged, this, [this](int trackId) {
        if (!m_project) return;
        const auto* settings = m_project->synth(trackId);
        const auto it = m_trackEffects.find(trackId);
        if (!settings || it == m_trackEffects.end()) return;
        instrumentsync::apply(it->second.instrument.get(), *settings);
        if (!m_restoring) { m_sessionTimer.start(); setProjectDirty(true); }
    });
    // Bass edits: straight into the track's bass (atomic parameters); no playback rebuild.
    connect(model, &TrackListModelWrap::bassChanged, this, [this](int trackId) {
        if (!m_project) return;
        const auto* settings = m_project->bass(trackId);
        const auto it = m_trackEffects.find(trackId);
        if (!settings || it == m_trackEffects.end()) return;
        instrumentsync::apply(it->second.instrument.get(), *settings);
        if (!m_restoring) { m_sessionTimer.start(); setProjectDirty(true); }
    });
    // Acoustic guitar edits: the guitar rebuilds its zones in the background; no playback rebuild.
    connect(model, &TrackListModelWrap::acousticGuitarChanged, this, [this](int trackId) {
        if (!m_project) return;
        const auto* settings = m_project->acousticGuitar(trackId);
        const auto it = m_trackEffects.find(trackId);
        if (!settings || it == m_trackEffects.end()) return;
        if (const auto* track = m_project->project().findTrack(trackId))
            instrumentsync::apply(it->second.instrument.get(), *settings, track->chords.instrument);
        if (!m_restoring) { m_sessionTimer.start(); setProjectDirty(true); }
    });
    // Strings edits: the strings rebuild their zones in the background; no playback rebuild.
    connect(model, &TrackListModelWrap::stringsChanged, this, [this](int trackId) {
        if (!m_project) return;
        const auto* settings = m_project->strings(trackId);
        const auto it = m_trackEffects.find(trackId);
        if (!settings || it == m_trackEffects.end()) return;
        instrumentsync::apply(it->second.instrument.get(), *settings);
        if (!m_restoring) { m_sessionTimer.start(); setProjectDirty(true); }
    });
    // Electronic drum edits: straight into the track's kit (atomic parameters); no rebuild.
    connect(model, &TrackListModelWrap::electroDrumsChanged, this, [this](int trackId) {
        if (!m_project) return;
        const auto* settings = m_project->electroDrums(trackId);
        const auto it = m_trackEffects.find(trackId);
        if (!settings || it == m_trackEffects.end()) return;
        instrumentsync::apply(it->second.instrument.get(), *settings);
        if (!m_restoring) { m_sessionTimer.start(); setProjectDirty(true); }
    });
    refreshProject();
    setProjectDirty(model->count()>0);
}
void EngineController::refreshProject() {
    if (!m_project) return;
    syncTrackEffects();
    publishPlayback();
    if (!m_restoring) { m_sessionTimer.start(); setProjectDirty(true); }
}
std::unique_ptr<EngineSnapshot> EngineController::suspendForOfflineRender()
{
    auto snapshots = suspendForOfflineRenders(1);
    return std::move(snapshots.front());
}

std::vector<std::unique_ptr<EngineSnapshot>> EngineController::suspendForOfflineRenders(int count)
{
    postTransport(int(EngineCommand::Type::Stop));
    syncTrackEffects();
    std::vector<std::unique_ptr<EngineSnapshot>> snapshots;
    for (int i = 0; i < std::max(count, 1); ++i)
        snapshots.push_back(SnapshotBuilder::buildPlaybackSnapshot(
            m_project->project(),
            [this](const std::string& poolId) { return m_project->audioFor(poolId); },
            [this](int id) -> const SnapshotBuilder::TrackEffects* {
                auto it = m_trackEffects.find(id);
                return it != m_trackEffects.end() ? &it->second : nullptr;
            },
            /*multiMonitor=*/true));
    m_engine->suspend();
    return snapshots;
}

void EngineController::resumeAfterOfflineRender(const QString& message)
{
    m_engine->resume();
    setTransportMessage(message);
}

void EngineController::publishPlayback() {
    if (!m_project) return;
    auto snapshot = SnapshotBuilder::buildPlaybackSnapshot(
        m_project->project(),
        [this](const std::string& poolId) { return m_project->audioFor(poolId); },
        [this](int id) -> const SnapshotBuilder::TrackEffects* {
            auto it = m_trackEffects.find(id);
            return it != m_trackEffects.end() ? &it->second : nullptr;
        },
        /*multiMonitor=*/true);
    m_engine->publishPlayback(std::move(snapshot));
}

void EngineController::setMeter(int numerator, int denominator) {
    if (countingIn() || numerator <= 0 || denominator <= 0) return;
    m_numerator = numerator; m_denominator = denominator;
    if (m_project) m_project->setTempo(m_bpm, numerator, denominator);
    emit meterChanged(); m_sessionTimer.start();
}
bool EngineController::postTransport(int type, qint64 a, qint64 b) {
    if (!m_audioReady) { setTransportMessage(qtext(enginerules::NoAudioForTransport)); return false; }
    if (!m_engine->post({static_cast<EngineCommand::Type>(type), a, b})) {
        setTransportMessage(qtext(enginerules::QueueFull)); return false;
    }
    return true;
}
void EngineController::seekBeat(double beat) {
    if (takeBusy() || !std::isfinite(beat) || beat < 0 || !m_project) return;
    const double samples = transportTempo(m_project->project().tempo().sampleRate()).exactSampleAt(beat);
    if (!std::isfinite(samples) || samples > double(INT64_MAX / 4)) return;
    postTransport(int(EngineCommand::Type::Seek), std::llround(samples));
}
std::optional<std::pair<std::int64_t, std::int64_t>> EngineController::rangeSamples(double startBeat, double endBeat) const {
    const auto tempo=transportTempo(engineRate());
    const double a=tempo.exactSampleAt(startBeat),b=tempo.exactSampleAt(endBeat);
    if (!std::isfinite(a) || !std::isfinite(b) || a<0 || b>=double(INT64_MAX/4) || std::llround(b)<=std::llround(a)) return std::nullopt;
    return std::pair{std::llround(a),std::llround(b)};
}
bool EngineController::postRepeatLoop() {
    const auto loop=enginerules::loopRange(m_repeatStartBeat,m_repeatEndBeat,m_project ? m_project->contentEndBeats() : 0.0,
                                           m_project ? m_numerator*4.0/m_denominator : 4.0);
    const auto range=rangeSamples(loop.start,loop.end);
    return range && postTransport(int(EngineCommand::Type::SetLoop),range->first,range->second);
}
// The loop the engine runs (the same samples postRepeatLoop sends) and the punch range.
TrackList::TakeShape EngineController::recordingShape(std::int64_t recordStart) const {
    auto shape=m_takeShape;
    shape.recordStart=recordStart;
    return shape;
}

bool EngineController::setRepeatRange(double startBeat, double endBeat) {
    if (takeBusy() || !enginerules::validSelection(startBeat,endBeat)) return false;
    const double samples=endBeat*60*enginerules::deviceRate(m_engine->sampleRate())/m_bpm;
    if (!std::isfinite(samples) || samples>=double(INT64_MAX/4)) return false;
    const double oldStart=m_repeatStartBeat,oldEnd=m_repeatEndBeat;
    m_repeatStartBeat=startBeat; m_repeatEndBeat=endBeat;
    if (m_repeating && !postRepeatLoop()) {
        m_repeatStartBeat=oldStart; m_repeatEndBeat=oldEnd; return false;
    }
    emit transportChanged();
    return true;
}

void EngineController::transportAction(const QString& name) {
    using Type = EngineCommand::Type;
    using Action = enginerules::Action;
    switch (enginerules::actionNamed(name.toStdString())) {
    case Action::Stop: postTransport(int(Type::Stop)); return;
    case Action::Pause: postTransport(int(Type::Pause)); return;
    case Action::Play: postTransport(int(Type::Play)); return;
    case Action::Rewind:
        seekBeat(0);
        if (!takeBusy()) emit wentToStart();
        return;
    case Action::Forward: {
        const double here = positionBeats();
        seekBeat(here + transportTempo(engineRate()).beatsPerBarAt(here));
        return;
    }
    case Action::Punch:   // restMap G11
        if (takeBusy()) { setTransportMessage(qtext(enginerules::FinishTakePunch)); return; }
        m_punch = !m_punch; emit transportChanged();
        return;
    case Action::Repeat:
        if (takeBusy()) { setTransportMessage(qtext(enginerules::FinishTakeRepeat)); return; }
        if (m_repeating ? postTransport(int(Type::ClearLoop)) : postRepeatLoop()) {
            m_repeating = !m_repeating; emit transportChanged();
        }
        return;
    case Action::Record: break;
    case Action::None: return;
    }
    if (takeBusy()) { postTransport(int(Type::Pause)); return; }
    if (!m_audioReady || !m_inputConnected || !m_outputConnected || !m_project) {
        setTransportMessage(qtext(enginerules::RecordingNeedsIo)); return;
    }
    syncTrackEffects(); publishPlayback();
    if(!m_trackRoutingError.isEmpty()) { setTransportMessage(m_trackRoutingError); return; }
    std::vector<int> tracks;
    std::string eligibilityError;
    if (!RecordingController::validateEligibility(m_project->project(), m_audioReady, m_inputConnected, m_outputConnected, tracks, eligibilityError)) {
        setTransportMessage(QString::fromStdString(eligibilityError));
        return;
    }
    // restMap G11: recording keeps the loop running (each pass a take) and keeps only the time
    // selection when PUNCH is on.
    m_takeShape = {};
    if (m_repeating) {
        const auto beats=enginerules::loopRange(m_repeatStartBeat,m_repeatEndBeat,m_project->contentEndBeats(),m_numerator*4.0/m_denominator);
        if (const auto loop=rangeSamples(beats.start,beats.end)) { m_takeShape.loopStart=loop->first; m_takeShape.loopEnd=loop->second; }
    }
    if (m_punch) {
        const auto range=enginerules::hasSelection(m_repeatStartBeat,m_repeatEndBeat) ? rangeSamples(m_repeatStartBeat,m_repeatEndBeat) : std::nullopt;
        if (!range) { setTransportMessage(qtext(enginerules::PunchNeedsSelection)); return; }
        m_takeShape.punchFrom=range->first; m_takeShape.punchTo=range->second;
    }
    const QString folder=QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)+QLatin1Char('/')+qtext(enginerules::RecordingsFolder);
    if(!QDir().mkpath(folder)) { setTransportMessage(qtext(enginerules::NoRecordingsFolder)); return; }
    try {
        std::string msg;
        const double rate = enginerules::deviceRate(m_engine->sampleRate());
        // restMap G10: fixed for this recording, from what the device reports right now.
        m_recordingController.setLatencyCompensation(RecordingController::compensationSamples(
            recordingLatencyCompensation(), m_engine->latency().roundTripFrames, recordingExtraOffsetMs(), rate));
        bool ok = m_recordingController.startRecording(
            m_project->project(),
            folder.toStdString(),
            rate,
            m_countInEnabled,
            countInSection().bpm,
            countInSection().numerator,
            countInSection().denominator,
            [this](int id) { return m_trackEffects.at(id).inputChannel; },
            [this](const EngineCommand& cmd) { return m_engine->post(cmd); },
            [this](const std::vector<int>& locked) {
                QSet<int> qlocked(locked.begin(), locked.end());
                m_project->lockRecordingTracks(qlocked);
            },
            msg);
        if (!ok) {
            setTransportMessage(QString::fromStdString(msg));
            return;
        }
        m_recordingController.setRecordStartBeat(positionBeats());
        setTransportMessage(QString::fromStdString(msg));
        emit transportChanged();
    } catch(const std::exception& error) { setTransportMessage(QString::fromUtf8(error.what())); }
}
QVariantList EngineController::monitoredTracks() const {
    QVariantList result;
    if(m_monitorEnabled && m_project)for(const auto& track:m_project->project().tracks()) {
        const auto it=m_trackEffects.find(track->id);
        if(track->hasLiveInput() && track->monitorEnabled && it!=m_trackEffects.end() && it->second.inputChannel>=0)result.push_back(track->id);
    }
    return result;
}
QVariantList EngineController::recordingWaveform(int trackId, int bins, double from, double to) const {
    QVariantList result;
    for (const auto& [low, high] : m_recordingController.livePeaks(trackId, enginerules::waveformBins(bins), from, to))
        result.push_back(QVariantList{low, high});
    return result;
}
QVariantList EngineController::recordingTracks() const {
    QVariantList result;
    for (int id : m_recordingController.activeRecordingTrackIds()) {
        result.push_back(id);
    }
    return result;
}
void EngineController::pollTransport() {
    if (m_recordingController.countInMessagePending() && recording()) {
        m_recordingController.clearCountInMessagePending();
        setTransportMessage(qtext(enginerules::recordingTracks(int(m_recordingController.takeCount()))));
    }
    bool done = m_recordingController.poll(
        recording(),
        m_engine->recordingStart(),
        m_project ? m_project->project().tempo() : TempoMap{},
        [this](int id, int64_t start, std::shared_ptr<const AudioData> audio, bool printed) {
            if (m_project) m_project->attachTake(id, start, audio, printed,
                recordingShape(start + m_recordingController.latencyCompensation()));
        },
        [this](int id, int64_t start, int64_t length, std::vector<MidiNote> notes) {
            if (m_project) m_project->attachMidiTake(id, start, length, std::move(notes), recordingShape(start));
        });
    if (done) completeTake();
    emit transportChanged();
}
void EngineController::completeTake() {
    if(!takeBusy())return;
    auto result = m_recordingController.completeTake(
        [this](int id, int64_t start, std::shared_ptr<const AudioData> audio, bool printed) {
            if (m_project) m_project->attachTake(id, start, audio, printed,
                recordingShape(start + m_recordingController.latencyCompensation()));
        },
        [this](int id, int64_t start, int64_t length, std::vector<MidiNote> notes) {
            if (m_project) m_project->attachMidiTake(id, start, length, std::move(notes), recordingShape(start));
        },
        [this]() {
            if (m_project) m_project->lockRecordingTrack(-1);
        });
    setTransportMessage(QString::fromStdString(result.message));
    syncTrackEffects(); publishPlayback(); emit transportChanged(); saveSession();
}

void EngineController::setProjectDirty(bool dirty) {
    if(m_projectSession.isDirty()==dirty)return;
    m_projectSession.setDirty(dirty); emit projectDirtyChanged();
}
QJsonObject EngineController::projectDocument() {
    std::vector<std::string> effects;
    for(const auto& track:m_project->project().tracks()) {
        auto* fx=qobject_cast<GuitarSuiteModel*>(trackEffects(track->id));
        effects.push_back(fx ? fx->sessionDataStd() : std::string());
    }
    const std::string jsonStr = persistence::ProjectDocument::serialize(
        m_project->project(), m_project->mediaPaths(), effects,
        persistence::ProjectDocument::projectFormat, persistence::ProjectDocument::currentVersion);
    return QJsonDocument::fromJson(QByteArray::fromStdString(jsonStr)).object();
}
bool EngineController::saveProject(const QUrl& file) {
    const QUrl target=file.isEmpty()?projectFile():file;
    if(!m_projectSession.canPerformProjectActions(takeBusy(), projectLoading(), effectsBusy()) || !m_project) {
        setTransportMessage(qtext(enginerules::BusyBeforeSave)); return false;
    }
    if(!target.isLocalFile()) { setTransportMessage(qtext(enginerules::NotLocalProject)); return false; }
    std::vector<std::string> effects;
    for(const auto& track:m_project->project().tracks()) {
        auto* fx=qobject_cast<GuitarSuiteModel*>(trackEffects(track->id));
        effects.push_back(fx ? fx->sessionDataStd() : std::string());
    }
    std::string err, warning;
    const std::string localPath = QFileInfo(target.toLocalFile()).absoluteFilePath().toStdString();
    if(!m_projectSession.saveProjectFile(localPath, m_project->project(), m_project->mediaPaths(), effects, &err, &warning)) {
        setTransportMessage(qtext(enginerules::projectNotSaved(err))); return false;
    }
    emit projectFileChanged(); emit projectDirtyChanged();
    setTransportMessage(qtext(enginerules::projectSaved(warning)));
    return true;
}
void EngineController::cancelProjectLoad() {
    for(auto* model:m_loadingEffects)delete model;
    m_loadingEffects.clear(); m_loadingProject.reset(); emit projectLoadingChanged();
}
bool EngineController::openProject(const QUrl& file) {
    if(!m_project || takeBusy() || projectLoading() || effectsBusy()) { setTransportMessage(qtext(enginerules::BusyBeforeOpen)); return false; }
    if(!file.isLocalFile()) { setTransportMessage(qtext(enginerules::NotLocalProject)); return false; }
    persistence::ProjectFileContent content;
    std::string error;
    const double sampleRate = enginerules::deviceRate(m_engine->sampleRate());
    if(!persistence::ProjectDocument::loadFromFile(file.toLocalFile().toStdString(), content, error, sampleRate)) {
        setTransportMessage(qtext(enginerules::projectNotOpened(error))); return false;
    }
    auto candidate=std::make_unique<TrackListModelWrap>();
    candidate->setSampleRate(sampleRate);
    candidate->replaceDocument(std::move(content.project), std::move(content.audio), std::move(content.mediaPaths));
    m_loadingWarning = QString::fromStdString(content.warning);
    m_loadingProject=std::move(candidate); m_loadingFile=file; emit projectLoadingChanged();
    for(int row=0;row<m_loadingProject->count();++row) {
        auto* fx=new GuitarSuiteModel(this); m_loadingEffects.push_back(fx);
        fx->configure(sampleRate,enginerules::bufferFrames(m_engine->latency().captureFrames));
        connect(fx,&GuitarSuiteModel::busyChanged,this,[this] { QTimer::singleShot(0,this,[this]{finishProjectLoad();}); });
        const auto& state = content.trackEffectsJson[row];
        if(!state.empty() && !fx->restoreSessionData(state)) { // empty: pedalboard dropped by the document
            const auto message=fx->lastError(); cancelProjectLoad(); setTransportMessage(qtext(enginerules::effectsNotLoaded(message.toStdString()))); return false;
        }
    }
    finishProjectLoad(); return true;
}
void EngineController::finishProjectLoad() {
    if(!m_loadingProject)return;
    for(auto* model:m_loadingEffects)if(model->busy())return;
    for(auto* model:m_loadingEffects)if(!model->lastError().isEmpty()) {
        const auto message=model->lastError(); cancelProjectLoad(); setTransportMessage(qtext(enginerules::effectsNotLoaded(message.toStdString()))); return;
    }
    if(!m_project || !m_engine->post({EngineCommand::Type::Stop})) { cancelProjectLoad(); setTransportMessage(qtext(enginerules::NoProjectSwitch)); return; }
    m_restoring=true; clearTrackEffects();
    for(int row=0;row<m_loadingProject->count();++row) {
        auto* fx=m_loadingEffects[row]; disconnect(fx,nullptr,this,nullptr);
        bindTrackEffects(m_loadingProject->trackIdAt(row),fx);
    }
    m_loadingEffects.clear();
    m_project->adoptDocument(*m_loadingProject);
    m_numerator=m_project->project().tempo().numerator(); m_denominator=m_project->project().tempo().denominator();
    setBpm(m_project->project().tempo().bpm()); emit meterChanged();
    m_repeating=false; m_repeatStartBeat=0; m_repeatEndBeat=0; m_engine->post({EngineCommand::Type::ClearLoop});
    m_projectSession.setCurrentFilePath(m_loadingFile.isLocalFile() ? QFileInfo(m_loadingFile.toLocalFile()).absoluteFilePath().toStdString() : "");
    m_loadingProject.reset(); m_sessionSaveBlocked=false;
    m_restoringPreset=false; m_restoring=false; refreshProject(); setProjectDirty(false);
    emit projectFileChanged(); emit projectLoadingChanged();
    setTransportMessage(m_loadingWarning.isEmpty()?qtext(enginerules::ProjectOpened):m_loadingWarning);
    emit transportChanged();
}
bool EngineController::newProject() {
    if(!m_project || takeBusy() || projectLoading() || effectsBusy()) { setTransportMessage(qtext(enginerules::BusyBeforeNew)); return false; }
    m_loadingProject=std::make_unique<TrackListModelWrap>();
    m_loadingProject->setSampleRate(enginerules::deviceRate(m_engine->sampleRate()));
    m_loadingFile=QUrl(); m_loadingWarning.clear(); finishProjectLoad(); return !projectLoading();
}

bool EngineController::saveSession() {
    if (!m_projectSession.canSaveSession(takeBusy(), projectLoading(), m_restoring, m_sessionSaveBlocked) || !m_project || !restoreSessionOnStartup()) return false;
    m_projectSession.setSessionFilePath(sessionPath().toStdString());
    std::vector<std::string> effects;
    for (const auto& track : m_project->project().tracks()) {
        auto* fx = qobject_cast<GuitarSuiteModel*>(trackEffects(track->id));
        effects.push_back(fx ? fx->sessionDataStd() : std::string());
    }
    std::string err;
    if (!m_projectSession.saveSession(m_project->project(), m_project->mediaPaths(), effects, &err)) {
        setTransportMessage(qtext(enginerules::SessionNotSaved)); return false;
    }
    return true;
}
void EngineController::shutdownSession() {
    if (m_shutdown) return;
    m_shutdown = true; m_snapshotTimer.stop(); m_sessionTimer.stop(); m_meterTimer.stop();
    m_engine->stop(); // Quiesce JACK before releasing the recorder or its ring.
    if(takeBusy()) {
        m_recordingController.shutdown(
            [this](int id, int64_t start, std::shared_ptr<const AudioData> audio, bool printed) {
                if (m_project) m_project->attachTake(id, start, audio, printed,
                recordingShape(start + m_recordingController.latencyCompensation()));
            },
            [this](int id, int64_t start, int64_t length, std::vector<MidiNote> notes) {
                if (m_project) m_project->attachMidiTake(id, start, length, std::move(notes), recordingShape(start));
            },
            [this]() {
                if (m_project) m_project->lockRecordingTrack(-1);
            });
    }
    saveSession();
}

void EngineController::sendLiveNoteOn(int trackId, int note, int velocity) { postLiveMidi(trackId, enginerules::noteOn(note, velocity)); }
void EngineController::sendLiveNoteOff(int trackId, int note) { postLiveMidi(trackId, enginerules::noteOff(note)); }
void EngineController::sendLiveControl(int trackId, int controller, int value) { postLiveMidi(trackId, enginerules::control(controller, value)); }

void EngineController::postLiveMidi(int trackId, std::optional<std::int64_t> word) {
    if (!m_engine || !word) return;
    EngineCommand cmd;
    cmd.type = EngineCommand::Type::NoteFromUi;
    cmd.a = trackId;
    cmd.b = *word;
    m_engine->post(cmd);
}

QStringList EngineController::midiInputPorts() const {
    QStringList result;
    if (m_engine) {
        for (const auto& port : m_engine->midiInputNames()) {
            result.push_back(QString::fromStdString(port));
        }
    }
    return result;
}

QString EngineController::connectedMidiPort() const {
    return m_engine ? QString::fromStdString(m_engine->connectedMidiInput()) : QString{};
}

void EngineController::refreshMidiInputs() {
    if (!m_engine) return;
    m_engine->refreshMidiInputs();
    emit midiInputPortsChanged();
}

bool EngineController::connectMidiInput(const QString& portName) {
    if (!m_engine) return false;
    const bool ok = m_engine->connectMidiInput(portName.toStdString());
    emit midiInputPortsChanged();
    return ok;
}

// ---------------------------------------------------------------- FX chain files
namespace {

QVariantMap chainResult(bool ok, const QString& error, const std::vector<std::string>& kept = {},
                        const std::vector<std::string>& skipped = {}, const std::string& trackType = {})
{
    QStringList keptList, skippedList;
    for (const auto& t : kept) keptList << QString::fromStdString(t);
    for (const auto& t : skipped) skippedList << QString::fromStdString(t);
    return {{QStringLiteral("ok"), ok}, {QStringLiteral("error"), error}, {QStringLiteral("kept"), keptList},
            {QStringLiteral("skipped"), skippedList}, {QStringLiteral("trackType"), QString::fromStdString(trackType)}};
}

// Reads and checks a chain file; false with `error` set.
bool readChainFile(const QUrl& file, persistence::chainjson::ChainFile& chain, QString& error)
{
    if (!file.isLocalFile()) { error = qtext(enginerules::NotLocalChain); return false; }
    QFile in(file.toLocalFile());
    if (!in.open(QIODevice::ReadOnly)) { error = qtext(enginerules::ChainNotOpened); return false; }
    if (in.size() > qint64(persistence::chainjson::MaxFileSize)) { error = qtext(enginerules::ChainTooLarge); return false; }
    const QByteArray bytes = in.readAll();
    const auto json = nlohmann::json::parse(bytes.constData(), bytes.constData() + bytes.size(), nullptr, false);
    std::string why;
    if (json.is_discarded() || !persistence::chainjson::fromJson(json, chain, why)) {
        error = qtext(enginerules::notAChain(why));
        return false;
    }
    return true;
}

} // namespace

QVariantMap EngineController::previewEffectChain(int trackId, const QUrl& file)
{
    const auto* track = m_project ? m_project->project().findTrack(trackId) : nullptr;
    if (!track) return chainResult(false, qtext(enginerules::PickTrack));
    persistence::chainjson::ChainFile chain;
    QString error;
    if (!readChainFile(file, chain, error)) return chainResult(false, error);
    persistence::chainjson::ImportPlan plan;
    std::string why;
    if (!persistence::chainjson::planImport(*track, chain, plan, why)) return chainResult(false, QString::fromStdString(why));
    return chainResult(true, {}, plan.kept, plan.skipped, chain.trackType);
}

QVariantMap EngineController::importEffectChain(int trackId, const QUrl& file)
{
    const auto* track = m_project ? m_project->project().findTrack(trackId) : nullptr;
    if (!track) return chainResult(false, qtext(enginerules::PickTrack));
    if (m_project->domain().trackLocked(trackId) || takeBusy())
        return chainResult(false, qtext(enginerules::FinishBeforeEffects));
    persistence::chainjson::ChainFile chain;
    QString error;
    if (!readChainFile(file, chain, error)) return chainResult(false, error);
    persistence::chainjson::ImportPlan plan;
    std::string why;
    if (!persistence::chainjson::planImport(*track, chain, plan, why)) return chainResult(false, QString::fromStdString(why));
    auto* pedals = plan.guitarSuite ? qobject_cast<GuitarSuiteModel*>(trackEffects(trackId)) : nullptr;
    if (pedals && pedals->busy()) return chainResult(false, qtext(enginerules::PedalsLoading));

    m_project->importEffectChain(trackId, plan);
    if (pedals && plan.guitarSuite && !pedals->restoreSessionData(QByteArray::fromStdString(plan.guitarSuite->dump())))
        return chainResult(false, qtext(enginerules::PedalsNotImported),
                           plan.kept, plan.skipped, chain.trackType);
    setTransportMessage(qtext(enginerules::ChainImported));
    return chainResult(true, {}, plan.kept, plan.skipped, chain.trackType);
}

QVariantMap EngineController::exportEffectChain(int trackId, const QUrl& file)
{
    const auto* track = m_project ? m_project->project().findTrack(trackId) : nullptr;
    if (!track) return chainResult(false, qtext(enginerules::PickTrack));
    if (!file.isLocalFile()) return chainResult(false, qtext(enginerules::NotLocalExport));
    nlohmann::json pedals = nullptr;
    const bool hasSuite = std::any_of(track->effects.begin(), track->effects.end(),
                                      [](const TrackEffectSlot& s) { return s.type == effectchain::GuitarSuite; });
    if (hasSuite) {
        auto* model = qobject_cast<GuitarSuiteModel*>(trackEffects(trackId));
        if (model && model->busy()) return chainResult(false, qtext(enginerules::PedalsLoading));
        if (model) {
            const std::string data = model->sessionDataStd();
            pedals = nlohmann::json::parse(data, nullptr, false);
            if (pedals.is_discarded() || !pedals.is_object()) pedals = nullptr;
        }
    }
    const auto chain = persistence::chainjson::capture(*track, pedals);
    QSaveFile out(file.toLocalFile());
    const std::string text = persistence::chainjson::toJson(chain).dump(2) + "\n";
    if (!out.open(QIODevice::WriteOnly) || out.write(text.data(), qint64(text.size())) != qint64(text.size()) || !out.commit())
        return chainResult(false, qtext(enginerules::ChainNotWritten));
    std::vector<std::string> titles;
    for (const auto& e : chain.effects) {
        const auto* def = effectchain::find(e.type);
        titles.push_back(def ? std::string(def->title) : e.type);
    }
    setTransportMessage(qtext(enginerules::ChainExported));
    return chainResult(true, {}, titles, {}, chain.trackType);
}
