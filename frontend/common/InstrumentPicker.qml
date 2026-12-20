import QtQuick
import QtQuick.Controls

// The instrument picker of "+" (Add track) and of the FX panel's Change instrument: kinds,
// instruments, then a group's kinds (Guitar > Acoustic > Steel / Nylon).
Popup {
    id: addTrackPopup
    parent: Overlay.overlay
    x: (parent.width - width) / 2
    y: (parent.height - height) / 2
    width: 330
    // As tall as its rows need (three kinds, two drum kits), up to the long instrument list.
    height: Math.min(382, 36 + addTrackHeader.height + 10 + addTrackChoices.count * 50 - 10)
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    // The stage it opens on: "kind" (Add track: the kinds, then Instrument) or "instrument"
    // (Change instrument: the instruments straight away).
    property string startStage: "kind"
    property string addTrackStage: startStage           // "kind", "instrument", "variant"
    property var trackModel
    // The rows of a stage, from its owner: listFor(stage, group) (group: the group choice
    // "variant" lists, or null).
    property var listFor: function(stage, group) { return [] }
    // The object names inside, so two pickers in one window stay apart.
    property string namePrefix: "addTrack"
    property string choicePrefix: "trackChoice_"
    // A choice with no kinds under it was picked (the picker closes).
    signal picked(string id)
    property int openCount: 0                             // read the list afresh each time it opens
    onAboutToShow: openCount++
    property var group: null                            // the group choice "variant" lists
    property var outerGroups: []                        // the groups above it (Guitar > Acoustic)
    // "guitar", or "acoustic guitar" one step further in
    readonly property string groupTitle: !group ? ""
        : (outerGroups.length > 0 ? group.name + " " + outerGroups[outerGroups.length - 1].name : group.name).toLowerCase()
    padding: 0
    onClosed: { addTrackStage = startStage; group = null; outerGroups = [] }
    background: Rectangle { radius: Theme.panelRadius; color: Theme.popupBg; border.color: Theme.popupBorder }

    contentItem: Column {
        anchors.fill: parent
        anchors.margins: 18
        spacing: 10

        Row {
            id: addTrackHeader
            width: parent.width
            spacing: 8
            ToolButton {
                objectName: addTrackPopup.namePrefix + "Back"
                visible: addTrackPopup.addTrackStage !== addTrackPopup.startStage
                width: visible ? 26 : 0; height: 26
                text: Icons.back
                Accessible.name: addTrackPopup.outerGroups.length > 0 ? "Back to " + addTrackPopup.outerGroups[addTrackPopup.outerGroups.length - 1].name.toLowerCase()
                               : addTrackPopup.addTrackStage === "variant" ? "Back to instruments" : "Back to track types"
                onClicked: {
                    if (addTrackPopup.addTrackStage === "variant" && addTrackPopup.outerGroups.length > 0) {
                        addTrackPopup.group = addTrackPopup.outerGroups[addTrackPopup.outerGroups.length - 1]
                        addTrackPopup.outerGroups = addTrackPopup.outerGroups.slice(0, -1)
                    } else {
                        addTrackPopup.addTrackStage = addTrackPopup.addTrackStage === "variant" ? "instrument" : "kind"
                    }
                }
                contentItem: Text { text: Icons.back; color: Theme.text; font.pixelSize: 21; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                background: Rectangle { radius: Theme.controlRadius; color: parent.hovered ? Theme.trackList.backHover : "transparent" }
            }
            Column {
                spacing: 3
                Text {
                    objectName: addTrackPopup.namePrefix + "Title"
                    text: addTrackPopup.addTrackStage === "kind" ? "Create a track"
                        : addTrackPopup.addTrackStage === "variant" ? "Choose " + addTrackPopup.groupTitle
                        : "Choose an instrument"
                    color: Theme.text; font.pixelSize: Theme.headingSize; font.bold: true
                }
                Text {
                    text: addTrackPopup.addTrackStage === "kind" ? "Select the kind of track to add."
                        : addTrackPopup.addTrackStage === "variant" ? "Select the kind of " + addTrackPopup.groupTitle + "."
                        : "Select the instrument type."
                    color: Theme.textMuted; font.pixelSize: Theme.smallSize
                }
            }
        }

        ListView {
            id: addTrackChoices
            objectName: addTrackPopup.namePrefix + "Choices"
            width: parent.width
            height: parent.height - addTrackHeader.height - parent.spacing
            clip: true
            spacing: 10
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { id: addTrackScroll; objectName: addTrackPopup.namePrefix + "ScrollBar"; policy: ScrollBar.AlwaysOn }
            model: (addTrackPopup.openCount, addTrackPopup.listFor(addTrackPopup.addTrackStage, addTrackPopup.group))
            delegate: Rectangle {
                required property var modelData
                objectName: addTrackPopup.choicePrefix + modelData.id
                width: ListView.view.width - addTrackScroll.width - 6   // clear of the scrollbar
                height: 40
                radius: Theme.panelRadius
                color: choiceArea.containsMouse ? Theme.trackList.optionHover : Theme.trackList.option
                border.color: choiceArea.containsMouse ? Theme.accent : Theme.trackList.optionBorder
                Item {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    Text {
                        text: modelData.name
                        color: Theme.text
                        font.pixelSize: Theme.bodySize
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Text {
                        // The track's own instrument (Change instrument): ticked, not picked again.
                        text: modelData.current ? Icons.check : Icons.submenu
                        color: modelData.current ? Theme.accent : Theme.textMuted
                        font.pixelSize: 18
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
                MouseArea {
                    id: choiceArea
                    anchors.fill: parent
                    enabled: !modelData.current
                    hoverEnabled: true
                    onClicked: {
                        if (modelData.hasChildren && addTrackPopup.addTrackStage === "kind") {
                            addTrackPopup.addTrackStage = "instrument"
                        } else if (modelData.hasChildren) {
                            // Changing the group rebuilds this list (and this row) at once.
                            const popup = addTrackPopup
                            const choice = modelData
                            if (popup.addTrackStage === "variant")
                                popup.outerGroups = popup.outerGroups.concat([popup.group])
                            popup.group = choice
                            popup.addTrackStage = "variant"
                        } else {
                            const id = modelData.id, popup = addTrackPopup
                            popup.close()
                            popup.picked(id)
                        }
                    }
                }
            }
        }
    }
}
