#include "mixEffectWrap.h"
#include "wrapper/common/trackListModelWrap.h"
#include "common/trackEffectsPanel/plugins/mixFx/mixfxspec.h"

#include <QMetaObject>
#include <algorithm>
#include <cmath>

namespace {
QString text(std::string_view s) { return QString::fromUtf8(s.data(), qsizetype(s.size())); }
}

MixEffectWrap::MixEffectWrap(QObject* parent) : QObject(parent)
{
    m_meterTimer.setInterval(33);
    connect(&m_meterTimer, &QTimer::timeout, this, &MixEffectWrap::pollMeter);
}

QObject* MixEffectWrap::trackModel() const { return m_model; }

void MixEffectWrap::setTrackModel(QObject* model)
{
    auto* tracks = qobject_cast<TrackListModelWrap*>(model);
    if (tracks == m_model) return;
    if (m_changeConnection) disconnect(m_changeConnection);
    if (m_projectConnection) disconnect(m_projectConnection);
    m_model = tracks;
    if (m_model) {
        m_changeConnection = connect(m_model, &TrackListModelWrap::mixEffectChanged, this, [this](int id, const QString& type) {
            if (id == m_trackId && type == m_type) emit valuesChanged();
        });
        // Tracks added, removed, renamed or moved change what it can listen to.
        m_projectConnection = connect(m_model, &TrackListModelWrap::projectChanged, this, &MixEffectWrap::keysChanged);
    }
    emit keysChanged();
    emit trackModelChanged();
    emit valuesChanged();
}

void MixEffectWrap::setTrackId(int id)
{
    if (id == m_trackId) return;
    m_trackId = id;
    m_reductionDb = 0.0;
    emit trackIdChanged();
    emit keysChanged();
    emit valuesChanged();
    emit reductionChanged();
}

void MixEffectWrap::setEffectType(const QString& type)
{
    if (type == m_type) return;
    m_type = type;
    emit effectTypeChanged();
    emit keysChanged();
    emit valuesChanged();
}

void MixEffectWrap::setEngine(QObject* engine)
{
    if (engine == m_engine) return;
    m_engine = engine;
    emit engineChanged();
}

void MixEffectWrap::setMetering(bool on)
{
    if (on == m_metering) return;
    m_metering = on;
    if (on && hasMeter()) m_meterTimer.start();
    else {
        m_meterTimer.stop();
        m_reductionDb = 0.0;
        emit reductionChanged();
    }
    emit meteringChanged();
}

QString MixEffectWrap::title() const
{
    const auto* spec = mixfx::find(m_type.toStdString());
    return spec ? text(spec->title) : QString();
}

QVariantList MixEffectWrap::cards() const
{
    QVariantList result;
    const auto* spec = mixfx::find(m_type.toStdString());
    if (!spec) return result;
    for (const auto& card : mixfx::cards(*spec)) {
        QVariantList controls;
        for (const auto* c : card.controls) {
            QStringList choices;
            for (const auto& choice : c->choices) choices << text(choice);
            controls.append(QVariantMap{{"id", text(c->id)}, {"name", text(c->name)}, {"kind", text(mixfx::kindName(c->kind))},
                                        {"min", c->min}, {"max", c->max}, {"default", c->def}, {"unit", text(c->unit)},
                                        {"choices", choices}});
        }
        result.append(QVariantMap{{"title", text(card.title)}, {"controls", controls}});
    }
    return result;
}

bool MixEffectWrap::hasMeter() const
{
    const auto* spec = mixfx::find(m_type.toStdString());
    return spec && spec->meter;   // the ones that turn the track down
}

QVariantMap MixEffectWrap::values() const
{
    QVariantMap result;
    if (!m_model) return result;
    const auto settings = m_model->mixEffect(m_trackId, m_type.toStdString());
    if (!settings) return result;
    for (const auto& [id, v] : settings->values) result.insert(QString::fromStdString(id), v);
    return result;
}

bool MixEffectWrap::bypassed() const
{
    if (!m_model) return false;
    const auto settings = m_model->mixEffect(m_trackId, m_type.toStdString());
    return settings && settings->bypassed;
}

void MixEffectWrap::setBypassed(bool bypassed)
{
    if (!m_model) return;
    auto settings = m_model->mixEffect(m_trackId, m_type.toStdString());
    if (settings && mixfx::withBypass(*settings, bypassed)) m_model->setMixEffect(m_trackId, m_type, *settings);
}

QStringList MixEffectWrap::keyNames() const
{
    QStringList names;
    if (m_model)
        for (const auto& choice : m_model->keyChoices(m_trackId, m_type.toStdString())) names << QString::fromStdString(choice.name);
    return names;
}

int MixEffectWrap::keyIndex() const
{
    return m_model ? m_model->keyChoice(m_trackId, m_type.toStdString()) : 0;
}

bool MixEffectWrap::setKey(int index)
{
    if (!m_model) return false;
    const auto choices = m_model->keyChoices(m_trackId, m_type.toStdString());
    const int key = index >= 0 && index < int(choices.size()) ? choices[std::size_t(index)].id : -1;
    return m_model->setMixEffectKey(m_trackId, m_type, key);
}

bool MixEffectWrap::setValue(const QString& id, double value)
{
    const auto* spec = mixfx::find(m_type.toStdString());
    auto settings = m_model && spec ? m_model->mixEffect(m_trackId, m_type.toStdString()) : std::nullopt;
    return settings && mixfx::withValue(*spec, *settings, id.toStdString(), value)
        && m_model->setMixEffect(m_trackId, m_type, *settings);
}

bool MixEffectWrap::resetValue(const QString& id)
{
    const auto* spec = mixfx::find(m_type.toStdString());
    const auto* control = spec ? mixfx::findControl(*spec, id.toStdString()) : nullptr;
    return control && setValue(id, control->def);
}

QString MixEffectWrap::formatValue(const QString& id, double value) const
{
    const auto* spec = mixfx::find(m_type.toStdString());
    const auto* c = spec ? mixfx::findControl(*spec, id.toStdString()) : nullptr;
    return c ? QString::fromStdString(mixfx::valueText(*c, value)) : QString();
}

double MixEffectWrap::step(const QString& id) const
{
    const auto* spec = mixfx::find(m_type.toStdString());
    const auto* c = spec ? mixfx::findControl(*spec, id.toStdString()) : nullptr;
    return c ? mixfx::step(*c) : 0.0;
}

void MixEffectWrap::pollMeter()
{
    double db = 0.0;
    if (m_engine)
        QMetaObject::invokeMethod(m_engine, "mixEffectReductionDb", Q_RETURN_ARG(double, db),
                                  Q_ARG(int, m_trackId), Q_ARG(QString, m_type));
    if (!mixfx::reductionMoved(m_reductionDb, db)) return;
    m_reductionDb = db;
    emit reductionChanged();
}
