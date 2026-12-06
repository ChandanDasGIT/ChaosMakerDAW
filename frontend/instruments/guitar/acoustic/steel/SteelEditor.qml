import QtQuick

// The steel-string acoustic guitar's page in the track's FX panel.
AcousticGuitarPage {
    id: root
    property var trackModel
    property int trackId: -1
    property string trackName: ""
    title: "Steel-string guitar"
    subtitle: "Acoustic guitar, every note on its own string, three strengths"
    namePrefix: "steelGuitar"
    bridge: SteelWrap {
        objectName: "steelGuitarBridge"
        trackModel: root.trackModel ?? null
        trackId: root.trackId
    }
}
