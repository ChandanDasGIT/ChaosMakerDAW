#include "appSettingsWrap.h"

#include <QSettings>
#include <QVariant>

AppSettingsWrap::AppSettingsWrap(QObject* parent)
    : QObject(parent)
    , m_settings(m_ownedSettings)
{
    loadFromPlatform();
}

AppSettingsWrap::AppSettingsWrap(AppSettings* backend, QObject* parent)
    : QObject(parent)
    , m_settings(backend ? *backend : m_ownedSettings)
{
    loadFromPlatform();
}

void AppSettingsWrap::loadFromPlatform()
{
    QSettings qs;
    if (qs.contains(QString::fromLatin1(AppSettings::KeyPianoRollPresentation))) {
        m_settings.importValue(AppSettings::KeyPianoRollPresentation,
                               qs.value(QString::fromLatin1(AppSettings::KeyPianoRollPresentation)).toString().toStdString());
    }
    for (const char* key : {AppSettings::KeyTrackListWidth, AppSettings::KeyMixerHeight, AppSettings::KeyPianoRollDockHeight,
                            AppSettings::KeyDefaultRecordMode, AppSettings::KeyChordZoneMapping,
                            AppSettings::KeySnapPlayhead, AppSettings::KeySnapSelection, AppSettings::KeyRippleEditing}) {
        const QString name = QString::fromLatin1(key);
        if (qs.contains(name)) m_settings.importValue(key, qs.value(name).toString().toStdString());
    }
    if (qs.contains(QString::fromLatin1(AppSettings::KeyDefaultProjectDir))) {
        m_settings.importValue(AppSettings::KeyDefaultProjectDir,
                               qs.value(QString::fromLatin1(AppSettings::KeyDefaultProjectDir)).toString().toStdString());
    }
    if (qs.contains(QString::fromLatin1(AppSettings::KeyAutoSaveEnabled))) {
        m_settings.importValue(AppSettings::KeyAutoSaveEnabled,
                               AppSettings::boolText(qs.value(QString::fromLatin1(AppSettings::KeyAutoSaveEnabled)).toBool()));
    }
    if (qs.contains(QString::fromLatin1(AppSettings::KeyAutoSaveInterval))) {
        m_settings.importValue(AppSettings::KeyAutoSaveInterval,
                               qs.value(QString::fromLatin1(AppSettings::KeyAutoSaveInterval)).toString().toStdString());
    }
}

void AppSettingsWrap::saveValue(const QString& key, const QVariant& value)
{
    QSettings qs;
    qs.setValue(key, value);
    qs.sync();
}

// Writes only the keys this wrapper owns, never "session/restoreOnStartup" (EngineController's).
void AppSettingsWrap::saveToPlatform()
{
    QSettings qs;
    qs.setValue(QString::fromLatin1(AppSettings::KeyPianoRollPresentation), QString::fromStdString(m_settings.pianoRollPresentation()));
    qs.setValue(QString::fromLatin1(AppSettings::KeyDefaultProjectDir), QString::fromStdString(m_settings.defaultProjectDirectory()));
    qs.setValue(QString::fromLatin1(AppSettings::KeyAutoSaveEnabled), m_settings.autoSaveEnabled());
    qs.setValue(QString::fromLatin1(AppSettings::KeyAutoSaveInterval), m_settings.autoSaveIntervalSeconds());
    for (const char* key : {AppSettings::KeyTrackListWidth, AppSettings::KeyMixerHeight, AppSettings::KeyPianoRollDockHeight,
                            AppSettings::KeyDefaultRecordMode, AppSettings::KeySnapPlayhead, AppSettings::KeySnapSelection, AppSettings::KeyRippleEditing})
        qs.setValue(QString::fromLatin1(key), QString::fromStdString(m_settings.exportValue(key)));
    qs.sync();
}

QString AppSettingsWrap::pianoRollPresentation() const
{
    return QString::fromStdString(m_settings.pianoRollPresentation());
}

void AppSettingsWrap::setPianoRollPresentation(const QString& presentation)
{
    if (m_settings.pianoRollPresentation() != presentation.toStdString()) {
        m_settings.setPianoRollPresentation(presentation.toStdString());
        saveValue(QString::fromLatin1(AppSettings::KeyPianoRollPresentation), QString::fromStdString(m_settings.pianoRollPresentation()));
        emit pianoRollPresentationChanged();
        emit preferenceSaved(QString::fromLatin1(AppSettings::KeyPianoRollPresentation));
    }
}

void AppSettingsWrap::setDefaultRecordMode(const QString& mode)
{
    if (m_settings.defaultRecordMode() == mode.toStdString()) return;
    m_settings.setDefaultRecordMode(mode.toStdString());          // invalid modes are ignored
    if (m_settings.defaultRecordMode() != mode.toStdString()) return;
    saveValue(QString::fromLatin1(AppSettings::KeyDefaultRecordMode), mode);
    emit defaultRecordModeChanged();
    emit preferenceSaved(QString::fromLatin1(AppSettings::KeyDefaultRecordMode));
}

void AppSettingsWrap::setChordZoneMapping(const QString& mapping)
{
    if (m_settings.chordZoneMapping() == mapping.toStdString()) return;
    m_settings.setChordZoneMapping(mapping.toStdString());       // invalid choices are ignored
    if (m_settings.chordZoneMapping() != mapping.toStdString()) return;
    saveValue(QString::fromLatin1(AppSettings::KeyChordZoneMapping), mapping);
    emit chordZoneMappingChanged();
    emit preferenceSaved(QString::fromLatin1(AppSettings::KeyChordZoneMapping));
}

QString AppSettingsWrap::storedChordZoneMapping()
{
    AppSettings settings;
    QSettings qs;
    const QString name = QString::fromLatin1(AppSettings::KeyChordZoneMapping);
    if (qs.contains(name)) settings.importValue(AppSettings::KeyChordZoneMapping, qs.value(name).toString().toStdString());
    return QString::fromStdString(settings.chordZoneMapping());
}

QString AppSettingsWrap::defaultProjectDirectory() const
{
    return QString::fromStdString(m_settings.defaultProjectDirectory());
}

void AppSettingsWrap::setDefaultProjectDirectory(const QString& path)
{
    std::string pathStd = path.toStdString();
    if (m_settings.defaultProjectDirectory() != pathStd) {
        m_settings.setDefaultProjectDirectory(std::move(pathStd));
        saveValue(QString::fromLatin1(AppSettings::KeyDefaultProjectDir), QString::fromStdString(m_settings.defaultProjectDirectory()));
        emit defaultProjectDirectoryChanged();
        emit preferenceSaved(QString::fromLatin1(AppSettings::KeyDefaultProjectDir));
    }
}

void AppSettingsWrap::setSnapPlayhead(bool on)
{
    if (m_settings.snapPlayhead() == on) return;
    m_settings.setSnapPlayhead(on);
    saveValue(QString::fromLatin1(AppSettings::KeySnapPlayhead), QString::fromStdString(m_settings.exportValue(AppSettings::KeySnapPlayhead)));
    emit timelineSnapChanged();
    emit preferenceSaved(QString::fromLatin1(AppSettings::KeySnapPlayhead));
}

void AppSettingsWrap::setRippleEditing(bool on)
{
    if (m_settings.rippleEditing() == on) return;
    m_settings.setRippleEditing(on);
    saveValue(QString::fromLatin1(AppSettings::KeyRippleEditing), QString::fromStdString(m_settings.exportValue(AppSettings::KeyRippleEditing)));
    emit timelineSnapChanged();
    emit preferenceSaved(QString::fromLatin1(AppSettings::KeyRippleEditing));
}

void AppSettingsWrap::setSnapSelection(bool on)
{
    if (m_settings.snapSelection() == on) return;
    m_settings.setSnapSelection(on);
    saveValue(QString::fromLatin1(AppSettings::KeySnapSelection), QString::fromStdString(m_settings.exportValue(AppSettings::KeySnapSelection)));
    emit timelineSnapChanged();
    emit preferenceSaved(QString::fromLatin1(AppSettings::KeySnapSelection));
}

void AppSettingsWrap::setAutoSaveEnabled(bool enabled)
{
    if (m_settings.autoSaveEnabled() != enabled) {
        m_settings.setAutoSaveEnabled(enabled);
        saveValue(QString::fromLatin1(AppSettings::KeyAutoSaveEnabled), m_settings.autoSaveEnabled());
        emit autoSaveChanged();
        emit preferenceSaved(QString::fromLatin1(AppSettings::KeyAutoSaveEnabled));
    }
}

void AppSettingsWrap::setAutoSaveIntervalSeconds(int seconds)
{
    if (m_settings.autoSaveIntervalSeconds() != seconds) {
        if (m_settings.setAutoSaveIntervalSeconds(seconds)) {
            saveValue(QString::fromLatin1(AppSettings::KeyAutoSaveInterval), m_settings.autoSaveIntervalSeconds());
            emit autoSaveChanged();
            emit preferenceSaved(QString::fromLatin1(AppSettings::KeyAutoSaveInterval));
        }
    }
}

void AppSettingsWrap::saveLayoutSize(const char* key, double before, double after)
{
    if (before == after) return;
    saveValue(QString::fromLatin1(key), QString::fromStdString(m_settings.exportValue(key)));
    emit layoutSizesChanged();
    emit preferenceSaved(QString::fromLatin1(key));
}

void AppSettingsWrap::setTrackListWidth(double width)
{
    const double before = m_settings.trackListWidth();
    m_settings.setTrackListWidth(width);
    saveLayoutSize(AppSettings::KeyTrackListWidth, before, m_settings.trackListWidth());
}

void AppSettingsWrap::setMixerHeight(double height)
{
    const double before = m_settings.mixerHeight();
    m_settings.setMixerHeight(height);
    saveLayoutSize(AppSettings::KeyMixerHeight, before, m_settings.mixerHeight());
}

void AppSettingsWrap::setPianoRollDockHeight(double height)
{
    const double before = m_settings.pianoRollDockHeight();
    m_settings.setPianoRollDockHeight(height);
    saveLayoutSize(AppSettings::KeyPianoRollDockHeight, before, m_settings.pianoRollDockHeight());
}

void AppSettingsWrap::sync()
{
    saveToPlatform();
}

void AppSettingsWrap::resetToDefaults()
{
    m_settings.resetToDefaults();
    saveToPlatform();
    emit pianoRollPresentationChanged();
    emit defaultProjectDirectoryChanged();
    emit autoSaveChanged();
    emit layoutSizesChanged();
}
