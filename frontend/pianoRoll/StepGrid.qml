import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The piano roll's step view: the clip as steps (columns) by keys (rows). A click turns a step
// on or off; the rows, steps and what a click changes come from StepGridWrap.
Item {
    id: root
    property var pianoRoll
    // The note colour for a velocity (the piano roll's own).
    property var fillColour: velocity => Theme.pianoRoll.noteLoud
    readonly property alias grid: steps
    readonly property real cellWidth: 22
    readonly property real rowHeight: 20
    readonly property real labelWidth: 90

    StepGridWrap {
        id: steps
        pianoRoll: root.pianoRoll ?? null
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 28
            color: Theme.pianoRoll.toolStrip
            border.color: Theme.pianoRoll.panelBorder
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                spacing: 6
                Text { text: "STEP"; color: Theme.pianoRoll.label; font.pixelSize: Theme.microSize; font.bold: true; font.letterSpacing: 1 }
                PianoRollComboBox {
                    objectName: "stepGridSize"
                    implicitWidth: 70
                    implicitHeight: 22
                    model: steps.sizeNames
                    currentIndex: steps.sizeIndex
                    onActivated: index => steps.sizeIndex = index
                }
                Text {
                    text: "Click a step to add or remove a note"
                    color: Theme.pianoRoll.textMuted; font.pixelSize: Theme.captionSize
                    Layout.leftMargin: 12
                }
                Item { Layout.fillWidth: true }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // Key names, scrolled with the grid.
            Flickable {
                id: labels
                Layout.preferredWidth: root.labelWidth
                Layout.fillHeight: true
                clip: true
                interactive: false
                contentHeight: steps.rows.length * root.rowHeight
                contentY: cellsView.contentY
                Column {
                    Repeater {
                        model: steps.rows
                        delegate: Rectangle {
                            required property var modelData
                            required property int index
                            objectName: "stepGridRow" + index
                            width: root.labelWidth
                            height: root.rowHeight
                            color: Theme.pianoRoll.panel
                            border.color: Theme.pianoRoll.rowBorder
                            Text {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                verticalAlignment: Text.AlignVCenter
                                text: modelData.name
                                color: Theme.pianoRoll.text
                                font.pixelSize: Theme.captionSize
                                elide: Text.ElideRight
                            }
                        }
                    }
                }
            }

            Flickable {
                id: cellsView
                objectName: "stepGridCells"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                contentWidth: steps.stepCount * root.cellWidth
                contentHeight: steps.rows.length * root.rowHeight
                ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                Canvas {
                    id: lines
                    width: cellsView.contentWidth
                    height: cellsView.contentHeight
                    onPaint: {
                        const ctx = getContext("2d")
                        ctx.reset()
                        ctx.fillStyle = Theme.pianoRoll.background
                        ctx.fillRect(0, 0, width, height)
                        for (let r = 0; r < steps.rows.length; ++r) {
                            ctx.fillStyle = r % 2 === 0 ? Theme.pianoRoll.rowWhiteKey : Theme.pianoRoll.rowBlackKey
                            ctx.fillRect(0, r * root.rowHeight, width, root.rowHeight)
                        }
                        for (let s = 0; s <= steps.stepCount; ++s) {
                            ctx.fillStyle = steps.startsBeat(s) ? Theme.pianoRoll.gridBeat : Theme.pianoRoll.gridSub
                            ctx.fillRect(s * root.cellWidth, 0, 1, height)
                        }
                    }
                    Connections {
                        target: steps
                        function onGridChanged() { lines.requestPaint() }
                    }
                }

                Repeater {
                    model: steps.cells
                    delegate: Rectangle {
                        required property var modelData
                        objectName: "stepGridCell_" + modelData.row + "_" + modelData.step
                        x: modelData.step * root.cellWidth + 2
                        y: modelData.row * root.rowHeight + 2
                        width: root.cellWidth - 3
                        height: root.rowHeight - 4
                        radius: 2
                        color: root.fillColour(modelData.velocity)
                        border.color: Theme.pianoRoll.noteOutline
                    }
                }

                MouseArea {
                    objectName: "stepGridArea"
                    width: cellsView.contentWidth
                    height: cellsView.contentHeight
                    onClicked: mouse => steps.toggle(Math.floor(mouse.y / root.rowHeight), Math.floor(mouse.x / root.cellWidth))
                }
            }
        }
    }
}
