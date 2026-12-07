#pragma once

#include "instruments/guitar/acoustic/common/acousticsettings.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

#include <memory>
#include <QtQml/qqmlregistration.h>

class TrackListModelWrap;
namespace acousticguitar { class Library; }

// One acoustic guitar track's controls in QML; SteelWrap and NylonWrap name the guitar. Edits
// go to the track through TrackListModelWrap::setAcousticGuitar; the engine follows its
// acousticGuitarChanged signal, and so does this wrapper (a second panel on the same track
// stays in step). It also says whether the guitar is still loading or could not be found.
class AcousticGuitarWrap : public QObject {
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(QObject* trackModel READ trackModel WRITE setTrackModel NOTIFY trackModelChanged)
    Q_PROPERTY(int trackId READ trackId WRITE setTrackId NOTIFY trackIdChanged)
    Q_PROPERTY(bool valid READ valid NOTIFY settingsChanged)            // a track of this guitar

    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY settingsChanged)          // dB
    Q_PROPERTY(double brightness READ brightness WRITE setBrightness NOTIFY settingsChanged)  // 0..1
    Q_PROPERTY(double release READ release WRITE setRelease NOTIFY settingsChanged)       // 0..1
    Q_PROPERTY(double dynamics READ dynamics WRITE setDynamics NOTIFY settingsChanged)    // 0..1
    // Semitones the pitch wheel reaches either way; 0 ignores the wheel.
    Q_PROPERTY(int bendRange READ bendRange WRITE setBendRange NOTIFY settingsChanged)
    Q_PROPERTY(int maxBendRange READ maxBendRange CONSTANT)
    // Let the strings ring: a held sustain pedal; on a Chords track, the chord rings on when
    // autoplay stops.
    Q_PROPERTY(bool sustain READ sustain WRITE setSustain NOTIFY settingsChanged)

    // "" when the guitar is ready (or not asked for yet); otherwise what the user should know.
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool missing READ missing NOTIFY statusChanged)

    Q_PROPERTY(double minVolume READ minVolume CONSTANT)
    Q_PROPERTY(double maxVolume READ maxVolume CONSTANT)

public:
    // `trackType`: the tracks this wrapper edits ("Acoustic Guitar", "Nylon Guitar").
    AcousticGuitarWrap(QString trackType, std::shared_ptr<acousticguitar::Library> library, QObject* parent);

    QObject* trackModel() const;
    void setTrackModel(QObject* model);
    int trackId() const { return m_trackId; }
    void setTrackId(int id);
    bool valid() const;

    double volume() const { return m_s.volumeDb; }
    void setVolume(double v) { edit([v](auto& s) { s.volumeDb = v; }); }
    double brightness() const { return m_s.brightness; }
    void setBrightness(double v) { edit([v](auto& s) { s.brightness = v; }); }
    double release() const { return m_s.release; }
    void setRelease(double v) { edit([v](auto& s) { s.release = v; }); }
    double dynamics() const { return m_s.dynamics; }
    void setDynamics(double v) { edit([v](auto& s) { s.dynamics = v; }); }
    int bendRange() const { return m_s.bendSemitones; }
    void setBendRange(int v) { edit([v](auto& s) { s.bendSemitones = v; }); }
    int maxBendRange() const { return acousticguitar::MaxBendSemitones; }
    bool sustain() const { return m_s.sustain; }
    void setSustain(bool v) { edit([v](auto& s) { s.sustain = v; }); }

    QString status() const { return m_status; }
    bool missing() const { return m_missing; }
    double minVolume() const { return acousticguitar::MinVolumeDb; }
    double maxVolume() const { return acousticguitar::MaxVolumeDb; }

    // "0.39 s": how long a let-go note rings at this release setting.
    Q_INVOKABLE QString releaseText(double release) const;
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
    bool commit(const acousticguitar::Settings& settings);
    void reload();
    void pollStatus();

    const QString m_trackType;
    const std::shared_ptr<acousticguitar::Library> m_library;
    QPointer<TrackListModelWrap> m_trackModel;
    int m_trackId = -1;
    acousticguitar::Settings m_s;
    QString m_status;
    bool m_missing = false;
    QTimer m_statusTimer;
};
