import QtQuick

// A guitar chord diagram, as a chord chart draws it: the six strings upright (low E on the left),
// the frets across, a dot for each fretted note, a bar for a barre, x / o above the strings not
// played / open, the nut on top at the first fret, else the first fret's number at the left.
// `shape` comes from ChordsWrap.zoneShapes: {marks, rows, nut, fretLabel, barreRow, barreFrom,
// barreTo, tab}.
Item {
    id: diagram
    property var shape
    property color ink: Theme.textMuted

    readonly property int strings: 6
    readonly property int rows: shape ? shape.rows : 4
    readonly property real labelWidth: Math.round(Theme.microSize * 1.9)
    readonly property real markHeight: Math.max(7, Math.round(height * 0.15))
    // The string and fret spacing: as wide as fits beside the label, rows a little taller.
    readonly property real gap: Math.max(3, Math.min((width - labelWidth - 2) / (strings - 1),
                                                     (height - markHeight - 2) / rows / 1.25))
    readonly property real rowHeight: gap * 1.25
    readonly property real gridWidth: gap * (strings - 1)
    readonly property real gridHeight: rowHeight * rows
    // Centred, unless the fret number at the left needs the room.
    readonly property real gridLeft: Math.round(Math.max((width - gridWidth) / 2, labelWidth + 1))
    readonly property real gridTop: Math.round((height - gridHeight - markHeight) / 2 + markHeight)
    readonly property real dot: Math.max(3, Math.round(gap * 0.78))

    function stringX(i) { return gridLeft + i * gap }
    function rowY(r) { return gridTop + (r - 0.5) * rowHeight }

    // The strings.
    Repeater {
        model: diagram.strings
        delegate: Rectangle {
            required property int index
            x: diagram.stringX(index) - width / 2
            y: diagram.gridTop
            width: 1
            height: diagram.gridHeight
            color: diagram.ink
            opacity: 0.8
        }
    }
    // The frets; the top one is the nut, drawn thick, at the first fret.
    Repeater {
        model: diagram.rows + 1
        delegate: Rectangle {
            required property int index
            readonly property bool nut: index === 0 && !!diagram.shape && diagram.shape.nut
            x: diagram.gridLeft
            y: diagram.gridTop + index * diagram.rowHeight - (nut ? height - 1 : height / 2)
            width: diagram.gridWidth + 1
            height: nut ? 3 : 1
            color: diagram.ink
            opacity: nut ? 1 : 0.8
        }
    }
    Text {
        x: diagram.gridLeft - width - 3
        y: diagram.rowY(1) - height / 2
        text: diagram.shape ? diagram.shape.fretLabel : ""
        color: diagram.ink
        font.pixelSize: Theme.microSize
        font.bold: true
    }
    // x and o above the strings.
    Repeater {
        model: diagram.shape ? diagram.shape.marks : []
        delegate: Item {
            required property int index
            required property int modelData
            readonly property real size: Math.max(4, Math.min(diagram.markHeight - 2, diagram.gap * 0.85))
            visible: modelData <= 0
            x: diagram.stringX(index) - size / 2
            y: diagram.gridTop - size - 2
            width: size
            height: size
            Rectangle {
                visible: parent.modelData === 0
                anchors.fill: parent
                radius: width / 2
                color: "transparent"
                border.color: diagram.ink
                border.width: 1
            }
            Repeater {
                model: parent.modelData < 0 ? [45, -45] : []
                delegate: Rectangle {
                    required property int modelData
                    anchors.centerIn: parent
                    width: parent.width * 1.2
                    height: 1.2
                    rotation: modelData
                    color: diagram.ink
                }
            }
        }
    }
    // The barre, then the dots.
    Rectangle {
        visible: !!diagram.shape && diagram.shape.barreRow > 0
        x: diagram.shape ? diagram.stringX(diagram.shape.barreFrom) - diagram.dot / 2 : 0
        y: diagram.shape ? diagram.rowY(diagram.shape.barreRow) - height / 2 : 0
        width: diagram.shape ? (diagram.shape.barreTo - diagram.shape.barreFrom) * diagram.gap + diagram.dot : 0
        height: Math.max(3, Math.round(diagram.dot * 0.8))
        radius: height / 2
        color: diagram.ink
    }
    Repeater {
        model: diagram.shape ? diagram.shape.marks : []
        delegate: Rectangle {
            required property int index
            required property int modelData
            visible: modelData > 0
            x: diagram.stringX(index) - width / 2
            y: diagram.rowY(modelData) - height / 2
            width: diagram.dot
            height: diagram.dot
            radius: diagram.dot / 2
            color: diagram.ink
        }
    }
}
