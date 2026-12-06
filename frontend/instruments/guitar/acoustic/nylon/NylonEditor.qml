import QtQuick

// The nylon-string classical guitar's page in the track's FX panel.
AcousticGuitarPage {
    id: root
    property var trackModel
    property int trackId: -1
    property string trackName: ""
    title: "Nylon-string guitar"
    subtitle: "Classical guitar: fingerstyle when soft, picked when harder"
    namePrefix: "nylonGuitar"
    bridge: NylonWrap {
        objectName: "nylonGuitarBridge"
        trackModel: root.trackModel ?? null
        trackId: root.trackId
    }
}
