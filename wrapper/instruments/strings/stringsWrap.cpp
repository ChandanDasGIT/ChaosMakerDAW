#include "stringsWrap.h"
#include "instruments/strings/stringslibrary.h"
#include "wrapper/common/trackListModelWrap.h"

namespace {

QString seconds(double value)
{
    return QString::number(value, 'f', value < 1.0 ? 2 : 1) + QStringLiteral(" s");
}

} // namespace

StringsWrap::StringsWrap(QObject* parent)
    : QObject(parent), m_library(strings::Library::shared())
{
    // The strings load in the background (and again when a new articulation is needed): look
    // again every quarter second while the page is open.
    m_statusTimer.setInterval(250);
    connect(&m_statusTimer, &QTimer::timeout, this, &StringsWrap::pollStatus);
    m_statusTimer.start();
    pollStatus();
}

QObject* StringsWrap::trackModel() const
{
    return m_trackModel;
}

void StringsWrap::setTrackModel(QObject* model)
{
    auto* tracks = qobject_cast<TrackListModelWrap*>(model);
    if (tracks == m_trackModel) return;
    if (m_trackModel) disconnect(m_trackModel, nullptr, this, nullptr);
    m_trackModel = tracks;
    if (m_trackModel) {
        connect(m_trackModel, &TrackListModelWrap::stringsChanged, this, [this](int id) {
            if (id == m_trackId) reload();
        });
        // Loading a project or bringing a track back replaces the settings without a signal.
        connect(m_trackModel, &TrackListModelWrap::projectChanged, this, &StringsWrap::reload);
        connect(m_trackModel, &QObject::destroyed, this, &StringsWrap::reload);
    }
    emit trackModelChanged();
    reload();
}

void StringsWrap::setTrackId(int id)
{
    if (id == m_trackId) return;
    m_trackId = id;
    emit trackIdChanged();
    reload();
}

bool StringsWrap::valid() const
{
    return m_trackModel && m_trackModel->strings(m_trackId);
}

void StringsWrap::reload()
{
    const auto* stored = valid() ? m_trackModel->strings(m_trackId) : nullptr;
    m_s = stored ? *stored : strings::Settings{};
    emit settingsChanged();
}

bool StringsWrap::commit(const strings::Settings& settings)
{
    // setStrings sanitises and emits stringsChanged (reloading every panel on the track). Reload
    // here too: a value clamped back to what was stored emits nothing, but the control that sent
    // it must still snap back.
    const bool ok = m_trackModel->setStrings(m_trackId, settings);
    reload();
    return ok;
}

QVariantList StringsWrap::sections() const
{
    QVariantList list;
    for (const auto& section : m_s.sections)
        list.append(QVariantMap{{QStringLiteral("on"), section.on}, {QStringLiteral("level"), section.levelDb}});
    return list;
}

bool StringsWrap::sectionOn(int section) const
{
    return section >= 0 && section < strings::SectionCount && m_s.sections[std::size_t(section)].on;
}

double StringsWrap::sectionLevel(int section) const
{
    return section >= 0 && section < strings::SectionCount ? m_s.sections[std::size_t(section)].levelDb : 0.0;
}

bool StringsWrap::setSectionOn(int section, bool on)
{
    if (section < 0 || section >= strings::SectionCount) return false;
    return edit([section, on](auto& s) { s.sections[std::size_t(section)].on = on; });
}

bool StringsWrap::setSectionLevel(int section, double levelDb)
{
    if (section < 0 || section >= strings::SectionCount) return false;
    return edit([section, levelDb](auto& s) { s.sections[std::size_t(section)].levelDb = levelDb; });
}

bool StringsWrap::resetToDefaults()
{
    return valid() && commit(strings::Settings{});
}

QString StringsWrap::releaseText(double release) const
{
    return seconds(strings::releaseSeconds(release));
}

QString StringsWrap::attackText(double attack) const
{
    const double value = strings::attackSeconds(attack);
    return value < 0.005 ? QStringLiteral("As recorded") : seconds(value);
}

void StringsWrap::pollStatus()
{
    if (!m_library) return;
    const auto state = m_library->state();
    using State = strings::Library::State;
    const QString status = state == State::Loading || state == State::Missing
                         ? QString::fromStdString(m_library->message()) : QString();
    const bool missing = state == State::Missing;
    if (status == m_status && missing == m_missing) return;
    m_status = status;
    m_missing = missing;
    emit statusChanged();
}
