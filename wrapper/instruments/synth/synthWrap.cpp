#include "synthWrap.h"
#include "instruments/common/tempodivision.h"
#include "wrapper/common/trackListModelWrap.h"
#include "instruments/synth/synthvaluetext.h"

#include <QStandardPaths>

#include <cmath>

namespace {

QString text(std::string_view s) { return QString::fromUtf8(s.data(), qsizetype(s.size())); }

} // namespace

SynthWrap::SynthWrap(QObject* parent)
    : QObject(parent)
{
}

SynthWrap::~SynthWrap() = default;

QObject* SynthWrap::trackModel() const { return m_trackModel; }

void SynthWrap::setTrackModel(QObject* model)
{
    auto* tracks = qobject_cast<TrackListModelWrap*>(model);
    if (tracks == m_trackModel) return;
    if (m_trackModel) disconnect(m_trackModel, nullptr, this, nullptr);
    m_trackModel = tracks;
    if (m_trackModel) {
        connect(m_trackModel, &TrackListModelWrap::synthChanged, this, [this](int id) {
            if (id == m_trackId) reload();
        });
        // Loading a project or bringing a track back replaces the settings without a signal.
        connect(m_trackModel, &TrackListModelWrap::projectChanged, this, &SynthWrap::reload);
        connect(m_trackModel, &QObject::destroyed, this, &SynthWrap::reload);
    }
    emit trackModelChanged();
    reload();
}

void SynthWrap::setTrackId(int id)
{
    if (id == m_trackId) return;
    m_trackId = id;
    emit trackIdChanged();
    reload();
}

bool SynthWrap::valid() const
{
    return m_trackModel && m_trackModel->synth(m_trackId) != nullptr;
}

void SynthWrap::reload()
{
    const auto* stored = m_trackModel ? m_trackModel->synth(m_trackId) : nullptr;
    m_s = stored ? *stored : synth::Settings{};
    emit settingsChanged();
    emit currentPresetChanged();
}

bool SynthWrap::commit(const synth::Settings& settings)
{
    // setSynth sanitises and emits synthChanged (reloading every panel on the track). Reload
    // here too: a value clamped back to what was stored changes nothing and emits nothing, but
    // the control that sent it must still snap back.
    const bool ok = m_trackModel->setSynth(m_trackId, settings);
    reload();
    return ok;
}

QVariantMap SynthWrap::values() const
{
    QVariantMap map;
    for (const auto& c : synth::controls()) {
        const double v = c.get(m_s);
        QVariant value;
        switch (c.kind) {
        case synth::ControlKind::Number: value = v; break;
        case synth::ControlKind::Integer: value = int(std::lround(v)); break;
        case synth::ControlKind::Toggle: value = synth::toggleOn(v); break;
        case synth::ControlKind::Choice: value = text(c.choices[std::size_t(std::lround(v))]); break;
        }
        map.insert(text(c.key), value);
    }
    return map;
}

QVariantMap SynthWrap::controls() const
{
    QVariantMap map;
    for (const auto& c : synth::controls()) {
        QVariantMap entry{{"kind", text(synth::kindName(c.kind))}, {"min", c.min}, {"max", c.max}};
        if (c.kind == synth::ControlKind::Choice) {
            QVariantList choices;
            for (const auto id : c.choices)
                choices.append(QVariantMap{{"id", text(id)}, {"title", QString::fromStdString(synth::choiceTitle(c.key, id))}});
            entry.insert("choices", choices);
        }
        map.insert(text(c.key), entry);
    }
    return map;
}

bool SynthWrap::set(const QString& key, const QVariant& value)
{
    if (!valid()) return false;
    const auto k = key.toStdString();
    const auto* control = synth::findControl(k);
    if (!control) return false;
    auto next = m_s;
    if (control->kind == synth::ControlKind::Choice) {
        if (!synth::setChoice(next, k, value.toString().toStdString())) return false;
    } else if (control->kind == synth::ControlKind::Toggle) {
        if (!synth::setControl(next, k, value.toBool() ? 1.0 : 0.0)) return false;
    } else {
        bool ok = false;
        const double v = value.toDouble(&ok);
        if (!ok || !synth::setControl(next, k, v)) return false;
    }
    return commit(next);
}

bool SynthWrap::resetToDefaults()
{
    return valid() && commit(synth::Settings{});
}

// ---------------------------------------------------------------- presets

QString SynthWrap::folder() const
{
    if (!m_folder.isEmpty()) return m_folder;
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QLatin1Char('/') + text(SynthPresetStore::FolderName);
}

void SynthWrap::setFolder(const QString& folder)
{
    if (folder == m_folder) return;
    m_folder = folder;
    m_store.reset();
    emit presetsChanged();
    emit currentPresetChanged();
}

SynthPresetStore& SynthWrap::store() const
{
    if (!m_store) m_store = std::make_unique<SynthPresetStore>(folder().toStdString());
    return *m_store;
}

QVariantList SynthWrap::presets() const
{
    QVariantList list;
    for (const auto& p : store().all())
        list.append(QVariantMap{{"name", QString::fromStdString(p.name)}, {"factory", p.factory}});
    return list;
}

QString SynthWrap::currentPreset() const
{
    if (!valid()) return {};
    if (!m_chosen.isEmpty())
        if (const auto chosen = store().find(m_chosen.toStdString()); chosen && chosen->settings == m_s)
            return QString::fromStdString(chosen->name);
    for (const auto& p : store().all())
        if (p.settings == m_s) return QString::fromStdString(p.name);
    return {};
}

bool SynthWrap::fail(const QString& message)
{
    m_lastError = message;
    emit lastErrorChanged();
    return false;
}

void SynthWrap::succeed()
{
    if (m_lastError.isEmpty()) return;
    m_lastError.clear();
    emit lastErrorChanged();
}

bool SynthWrap::loadPreset(const QString& name)
{
    if (!valid()) return fail(text(SynthPresetStore::PickTrack));
    const auto preset = store().find(name.toStdString());
    if (!preset) return fail(QString::fromStdString(SynthPresetStore::notFound(name.toStdString())));
    succeed();
    m_chosen = QString::fromStdString(preset->name);
    const bool ok = commit(preset->settings);
    emit currentPresetChanged();                       // also when the sound was this already
    return ok;
}

bool SynthWrap::savePreset(const QString& name, bool replace)
{
    if (!valid()) return fail(text(SynthPresetStore::PickTrack));
    std::string error;
    if (!store().save({name.toStdString(), m_s, false}, replace, error)) return fail(QString::fromStdString(error));
    succeed();
    if (const auto saved = store().find(name.trimmed().toStdString())) m_chosen = QString::fromStdString(saved->name);
    emit presetsChanged();
    emit currentPresetChanged();
    return true;
}

bool SynthWrap::renamePreset(const QString& name, const QString& newName)
{
    std::string error;
    if (!store().rename(name.toStdString(), newName.toStdString(), error)) return fail(QString::fromStdString(error));
    succeed();
    if (m_chosen.compare(name, Qt::CaseInsensitive) == 0) m_chosen = newName.trimmed();
    emit presetsChanged();
    emit currentPresetChanged();
    return true;
}

bool SynthWrap::removePreset(const QString& name)
{
    std::string error;
    if (!store().remove(name.toStdString(), error)) return fail(QString::fromStdString(error));
    succeed();
    emit presetsChanged();
    emit currentPresetChanged();
    return true;
}

bool SynthWrap::presetExists(const QString& name) const
{
    return store().find(name.toStdString()).has_value();
}

bool SynthWrap::isFactoryPreset(const QString& name) const
{
    const auto p = store().find(name.toStdString());
    return p && p->factory;
}

void SynthWrap::refreshPresets()
{
    emit presetsChanged();
    emit currentPresetChanged();
}

QString SynthWrap::valueText(const QString& kind, double value) const
{
    return QString::fromStdString(synth::valueText(kind.toStdString(), value));
}
