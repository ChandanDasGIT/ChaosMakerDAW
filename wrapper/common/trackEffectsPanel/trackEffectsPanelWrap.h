#pragma once

#include "common/trackEffectsPanel/trackeffectspanel.h"

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QStringList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class TrackEffectsPanelWrap : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int trackId READ trackId WRITE setTrackId NOTIFY trackChanged)
    Q_PROPERTY(QString trackName READ trackName WRITE setTrackName NOTIFY trackChanged)
    Q_PROPERTY(QString trackType READ trackType WRITE setTrackType NOTIFY trackChanged)
    Q_PROPERTY(bool hasLiveInput READ hasLiveInput WRITE setHasLiveInput NOTIFY trackChanged)
    Q_PROPERTY(bool recordDry READ recordDry WRITE setRecordDry NOTIFY recordDryChanged)
    Q_PROPERTY(bool supportsGuitarSuite READ supportsGuitarSuite NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool supportsHarmonium READ supportsHarmonium NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool supportsDrumKit READ supportsDrumKit NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool supportsElectroDrums READ supportsElectroDrums NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool supportsPiano READ supportsPiano NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool supportsChords READ supportsChords NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool supportsSynth READ supportsSynth NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool supportsBassGuitar READ supportsBassGuitar NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool supportsSteelGuitar READ supportsSteelGuitar NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool supportsNylonGuitar READ supportsNylonGuitar NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool supportsStrings READ supportsStrings NOTIFY capabilitiesChanged)
    Q_PROPERTY(QString selectedEffect READ selectedEffect WRITE setSelectedEffect NOTIFY selectedEffectChanged)
    // The track's chain as the TrackListModelWrap "effects" role gives it ([{id, type, ...}]).
    Q_PROPERTY(QVariantList chain READ chain WRITE setChain NOTIFY capabilitiesChanged)
    Q_PROPERTY(QString recordModeDescription READ recordModeDescription NOTIFY recordDryChanged)

public:
    explicit TrackEffectsPanelWrap(QObject* parent = nullptr);
    ~TrackEffectsPanelWrap() override = default;

    int trackId() const { return m_panel.trackId(); }
    void setTrackId(int id);

    QString trackName() const { return QString::fromStdString(m_panel.trackName()); }
    void setTrackName(const QString& name);

    QString trackType() const { return QString::fromStdString(m_panel.trackType()); }
    void setTrackType(const QString& type);

    bool hasLiveInput() const { return m_panel.hasLiveInput(); }
    void setHasLiveInput(bool live);

    bool recordDry() const { return m_panel.recordDry(); }
    void setRecordDry(bool dry);

    bool supportsGuitarSuite() const { return m_panel.supportsGuitarSuite(); }
    bool supportsHarmonium() const { return m_panel.supportsHarmonium(); }
    bool supportsDrumKit() const { return m_panel.supportsDrumKit(); }
    bool supportsElectroDrums() const { return m_panel.supportsElectroDrums(); }
    bool supportsPiano() const { return m_panel.supportsPiano(); }
    bool supportsChords() const { return m_panel.supportsChords(); }
    bool supportsSynth() const { return m_panel.supportsSynth(); }
    bool supportsBassGuitar() const { return m_panel.supportsBassGuitar(); }
    bool supportsSteelGuitar() const { return m_panel.supportsSteelGuitar(); }
    bool supportsNylonGuitar() const { return m_panel.supportsNylonGuitar(); }
    bool supportsStrings() const { return m_panel.supportsStrings(); }
    QString selectedEffect() const { return QString::fromStdString(m_panel.selectedEffect()); }
    void setSelectedEffect(const QString& key);

    QVariantList chain() const { return m_stagedChain; }
    void setChain(const QVariantList& chain);
    QString recordModeDescription() const;

    // After an FX chain export: "Saved Gate, Chaos EQ."
    Q_INVOKABLE QString chainExportedText(const QStringList& kept) const;
    Q_INVOKABLE void selectEffect(const QString& key);

signals:
    void trackChanged();
    void recordDryChanged();
    void capabilitiesChanged();
    void selectedEffectChanged();

private:
    void updateTrackInfo();

    TrackEffectsPanel m_panel;
    int m_stagedTrackId = -1;
    QString m_stagedTrackName;
    QString m_stagedTrackType;
    bool m_stagedHasLiveInput = true;
    bool m_stagedRecordDry = false;
    QVariantList m_stagedChain;
};
