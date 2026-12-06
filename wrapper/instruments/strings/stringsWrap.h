#pragma once

#include "instruments/strings/stringssettings.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QVariantList>

#include <memory>
#include <QtQml/qqmlregistration.h>

class TrackListModelWrap;
namespace strings { class Library; }

// One Strings track's controls in QML. Edits go to the track through
// TrackListModelWrap::setStrings; the engine follows its stringsChanged signal, and so does this
// wrapper (a second panel on the same track stays in step). It also says whether the strings
// are still loading or could not be found.
class StringsWrap : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QObject* trackModel READ trackModel WRITE setTrackModel NOTIFY trackModelChanged)
    Q_PROPERTY(int trackId READ trackId WRITE setTrackId NOTIFY trackIdChanged)
    Q_PROPERTY(bool valid READ valid NOTIFY settingsChanged)            // a Strings track

    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY settingsChanged)          // dB
    Q_PROPERTY(double brightness READ brightness WRITE setBrightness NOTIFY settingsChanged)  // 0..1
    Q_PROPERTY(double attack READ attack WRITE setAttack NOTIFY settingsChanged)          // 0..1
    Q_PROPERTY(double release READ release WRITE setRelease NOTIFY settingsChanged)       // 0..1
    Q_PROPERTY(double dynamics READ dynamics WRITE setDynamics NOTIFY settingsChanged)    // 0..1
    // 0 sustain, 1 spiccato, 2 pizzicato, 3 tremolo
    Q_PROPERTY(int articulation READ articulation WRITE setArticulation NOTIFY settingsChanged)
    Q_PROPERTY(bool modWheel READ modWheel WRITE setModWheel NOTIFY settingsChanged)
    Q_PROPERTY(bool keyswitches READ keyswitches WRITE setKeyswitches NOTIFY settingsChanged)
    // Sustain: let-go held notes die away over sustainTime seconds; a new key cuts them short.
    Q_PROPERTY(bool sustain READ sustain WRITE setSustain NOTIFY settingsChanged)
    Q_PROPERTY(double sustainTime READ sustainTime WRITE setSustainTime NOTIFY settingsChanged)
    Q_PROPERTY(double minSustainTime READ minSustainTime CONSTANT)
    Q_PROPERTY(double maxSustainTime READ maxSustainTime CONSTANT)
    // Semitones the pitch wheel reaches either way; 0 ignores the wheel.
    Q_PROPERTY(int bendRange READ bendRange WRITE setBendRange NOTIFY settingsChanged)
    Q_PROPERTY(int maxBendRange READ maxBendRange CONSTANT)
    // One {on, level} per section, in sectionOn()'s order.
    Q_PROPERTY(QVariantList sections READ sections NOTIFY settingsChanged)

    // "" when the strings are ready (or not asked for yet); otherwise what the user should know.
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool missing READ missing NOTIFY statusChanged)

    Q_PROPERTY(double minVolume READ minVolume CONSTANT)
    Q_PROPERTY(double maxVolume READ maxVolume CONSTANT)
    Q_PROPERTY(double minSectionLevel READ minSectionLevel CONSTANT)
    Q_PROPERTY(double maxSectionLevel READ maxSectionLevel CONSTANT)

public:
    explicit StringsWrap(QObject* parent = nullptr);

    QObject* trackModel() const;
    void setTrackModel(QObject* model);
    int trackId() const { return m_trackId; }
    void setTrackId(int id);
    bool valid() const;

    double volume() const { return m_s.volumeDb; }
    void setVolume(double v) { edit([v](auto& s) { s.volumeDb = v; }); }
    double brightness() const { return m_s.brightness; }
    void setBrightness(double v) { edit([v](auto& s) { s.brightness = v; }); }
    double attack() const { return m_s.attack; }
    void setAttack(double v) { edit([v](auto& s) { s.attack = v; }); }
    double release() const { return m_s.release; }
    void setRelease(double v) { edit([v](auto& s) { s.release = v; }); }
    double dynamics() const { return m_s.dynamics; }
    void setDynamics(double v) { edit([v](auto& s) { s.dynamics = v; }); }
    int articulation() const { return m_s.articulation; }
    void setArticulation(int v) { edit([v](auto& s) { s.articulation = v; }); }
    bool modWheel() const { return m_s.modWheel; }
    void setModWheel(bool v) { edit([v](auto& s) { s.modWheel = v; }); }
    bool keyswitches() const { return m_s.keyswitches; }
    void setKeyswitches(bool v) { edit([v](auto& s) { s.keyswitches = v; }); }
    bool sustain() const { return m_s.sustain; }
    void setSustain(bool v) { edit([v](auto& s) { s.sustain = v; }); }
    double sustainTime() const { return m_s.sustainSeconds; }
    void setSustainTime(double v) { edit([v](auto& s) { s.sustainSeconds = v; }); }
    double minSustainTime() const { return strings::MinSustainSeconds; }
    double maxSustainTime() const { return strings::MaxSustainSeconds; }
    int bendRange() const { return m_s.bendSemitones; }
    void setBendRange(int v) { edit([v](auto& s) { s.bendSemitones = v; }); }
    int maxBendRange() const { return strings::MaxBendSemitones; }

    // Sections by index: 0 violins, 1 violas, 2 cellos, 3 basses, 4 solo violin.
    QVariantList sections() const;
    Q_INVOKABLE bool sectionOn(int section) const;
    Q_INVOKABLE double sectionLevel(int section) const;
    Q_INVOKABLE bool setSectionOn(int section, bool on);
    Q_INVOKABLE bool setSectionLevel(int section, double levelDb);

    QString status() const { return m_status; }
    bool missing() const { return m_missing; }
    double minVolume() const { return strings::MinVolumeDb; }
    double maxVolume() const { return strings::MaxVolumeDb; }
    double minSectionLevel() const { return strings::MinSectionDb; }
    double maxSectionLevel() const { return strings::MaxSectionDb; }

    // "0.39 s": the seconds a setting gives.
    Q_INVOKABLE QString releaseText(double release) const;
    Q_INVOKABLE QString attackText(double attack) const;
    Q_INVOKABLE bool resetToDefaults();

signals:
    void trackModelChanged();
    void trackIdChanged();
    void settingsChanged();
    void statusChanged();

private:
    template <typename Change>
    bool edit(Change change)
    {
        if (!valid()) return false;
        auto next = m_s;
        change(next);
        return commit(next);
    }
    bool commit(const strings::Settings& settings);
    void reload();
    void pollStatus();

    const std::shared_ptr<strings::Library> m_library;
    QPointer<TrackListModelWrap> m_trackModel;
    int m_trackId = -1;
    strings::Settings m_s;
    QString m_status;
    bool m_missing = false;
    QTimer m_statusTimer;
};
