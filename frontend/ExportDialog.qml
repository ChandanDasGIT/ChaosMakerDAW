import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Export the song (restMap F2): the range, one file or one per track (stems), the format (WAV,
// FLAC, or MP3 with a bitrate), how long the tail rings on after the end, normalising, and the
// file. While it runs the progress shows and Cancel stops it; live audio is paused meanwhile
// (ExportDialogWrap).
Popup {
    id: root
    objectName: "exportDialog"

    // The timeline's time selection, offered as a range when there is one.
    property bool hasTimeSelection: false
    property real selectionStartBeat: 0
    property real selectionEndBeat: 0
    // The project's regions ({id, name, ...}); with any, "Regions" is offered and each ticked
    // one becomes its own file.
    property var regions: []
    readonly property bool hasRegions: regions.length > 0
    readonly property bool regionsChosen: exporter.rangeIsRegions(rangeBox.currentIndex, hasTimeSelection, hasRegions)

    readonly property var formats: exporter.formats()
    readonly property var mp3Rates: [128, 160, 192, 256, 320]
    readonly property var format: formats[formatBox.currentIndex]
    property url file: ""
    property string message: ""
    property bool lastOk: false

    parent: Overlay.overlay
    x: Math.round((parent.width - width) / 2)
    y: 56
    width: 460
    padding: 14
    modal: true
    closePolicy: exporter.exporting ? Popup.NoAutoClose : Popup.CloseOnEscape
    background: Rectangle { color: Theme.panelBg; border.color: Theme.divider; radius: Theme.panelRadius }

    onAboutToShow: {
        message = ""
        if (file.toString().length === 0) file = exporter.defaultFile(EngineController.projectFile, format.ext)
        rangeBox.currentIndex = exporter.defaultRange(hasTimeSelection)
    }
    onFormatChanged: if (file.toString().length > 0) file = exporter.withExtension(file, format.ext)

    function tickedRegions() {
        const ids = []
        for (let i = 0; i < regionTicks.count; ++i) {
            const tick = regionTicks.itemAt(i)
            if (tick && tick.checked) ids.push(tick.regionId)
        }
        return ids
    }

    function startExport() {
        message = ""
        const started = exporter.startRangeExport(file, rangeBox.currentIndex, hasTimeSelection, hasRegions,
                                                  selectionStartBeat, selectionEndBeat, tickedRegions(),
                                                  format.key,
                                                  mp3Rates[bitrateBox.currentIndex],
                                                  tailSlider.value,
                                                  normaliseBox.currentIndex > 0,
                                                  normaliseBox.currentIndex === 1 ? 0 : -1,
                                                  stemsBox.checked)
        if (!started) {
            lastOk = false
            message = exporter.rangeMessage(rangeBox.currentIndex, hasTimeSelection, hasRegions, stemsBox.checked)
        }
    }

    ExportDialogWrap {
        id: exporter
        objectName: "exportDialogWrap"
        onExportFinished: (ok, text) => {
            root.lastOk = ok
            root.message = text
        }
    }

    FilePicker {
        id: fileDialog
        objectName: "exportFileDialog"
        title: "Export to"
        fileMode: FilePicker.SaveFile
        acceptLabel: "Choose"
        currentFolder: exporter.folder(EngineController.projectFile)
        selectedFile: root.file
        nameFilters: exporter.fileFilters(root.format.key)
        onAccepted: root.file = exporter.withExtension(selectedFile, root.format.ext)
    }

    contentItem: ColumnLayout {
        spacing: 10

        Text {
            text: "Export"
            color: Theme.text
            font.pixelSize: Theme.bodySize
            font.bold: true
        }

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 10
            rowSpacing: 8
            enabled: !exporter.exporting

            Text { text: "Range"; color: Theme.textMuted; font.pixelSize: Theme.smallSize }
            ThemedComboBox {
                id: rangeBox
                objectName: "exportRange"
                Layout.fillWidth: true
                model: exporter.rangeNames(root.hasTimeSelection, root.hasRegions)
            }

            Item { visible: root.regionsChosen; Layout.preferredWidth: 1; Layout.preferredHeight: 1 }
            Flow {
                objectName: "exportRegions"
                Layout.fillWidth: true
                visible: root.regionsChosen
                spacing: 10
                Repeater {
                    id: regionTicks
                    model: root.regions
                    delegate: ThemedCheckBox {
                        required property var modelData
                        readonly property int regionId: modelData.id
                        objectName: "exportRegion" + modelData.id
                        text: modelData.name
                        checked: true
                    }
                }
            }

            Text { text: "Stems"; color: Theme.textMuted; font.pixelSize: Theme.smallSize }
            ThemedCheckBox {
                id: stemsBox
                objectName: "exportStems"
                text: "One file per track"
                checked: false
            }

            Text { text: "Format"; color: Theme.textMuted; font.pixelSize: Theme.smallSize }
            ThemedComboBox {
                id: formatBox
                objectName: "exportFormat"
                Layout.fillWidth: true
                model: root.formats.map(f => f.label)
            }

            Text { text: "Bitrate"; color: Theme.textMuted; font.pixelSize: Theme.smallSize; visible: bitrateBox.visible }
            ThemedComboBox {
                id: bitrateBox
                objectName: "exportBitrate"
                Layout.fillWidth: true
                visible: root.format.key === "mp3"
                model: root.mp3Rates.map(r => r + " kbps")
                currentIndex: root.mp3Rates.length - 1
            }

            Text { text: "Tail"; color: Theme.textMuted; font.pixelSize: Theme.smallSize }
            RowLayout {
                Layout.fillWidth: true
                ThemedSlider {
                    id: tailSlider
                    objectName: "exportTail"
                    Layout.fillWidth: true
                    from: exporter.minTailSeconds; to: exporter.maxTailSeconds; stepSize: exporter.tailStepSeconds
                    value: exporter.defaultTailSeconds
                }
                Text {
                    text: tailSlider.value.toFixed(1) + " s"
                    color: Theme.text
                    font.pixelSize: Theme.smallSize
                    Layout.preferredWidth: 40
                }
            }

            Text { text: "Normalise"; color: Theme.textMuted; font.pixelSize: Theme.smallSize }
            ThemedComboBox {
                id: normaliseBox
                objectName: "exportNormalise"
                Layout.fillWidth: true
                enabled: exporter.normaliseApplies(stemsBox.checked)
                model: ["Off", "Peak to 0 dBFS", "Peak to -1 dBFS"]
            }

            Text { text: "File"; color: Theme.textMuted; font.pixelSize: Theme.smallSize }
            RowLayout {
                Layout.fillWidth: true
                Text {
                    objectName: "exportFileLabel"
                    Layout.fillWidth: true
                    text: exporter.fileLabel(root.file)
                    color: Theme.text
                    font.pixelSize: Theme.smallSize
                    elide: Text.ElideMiddle
                }
                PanelButton {
                    objectName: "exportChooseFile"
                    text: "Choose…"
                    onClicked: fileDialog.open()
                }
            }
        }

        Text {
            objectName: "exportStatus"
            visible: exporter.exporting && text.length > 0
            text: exporter.exportStatus
            color: Theme.textMuted
            font.pixelSize: Theme.smallSize
        }

        ProgressBar {
            objectName: "exportProgress"
            Layout.fillWidth: true
            visible: exporter.exporting
            value: exporter.exportProgress
        }

        Text {
            objectName: "exportMessage"
            Layout.fillWidth: true
            visible: text.length > 0
            text: root.message
            color: root.lastOk ? Theme.text : Theme.textMuted
            font.pixelSize: Theme.smallSize
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            PanelButton {
                objectName: "exportCancel"
                text: "Cancel"
                visible: exporter.exporting
                onClicked: exporter.cancelExport()
            }
            PanelButton {
                objectName: "exportClose"
                text: "Close"
                visible: !exporter.exporting
                onClicked: root.close()
            }
            PanelButton {
                objectName: "exportStart"
                primary: true
                text: "Export"
                visible: !exporter.exporting
                enabled: root.file.toString().length > 0
                onClicked: root.startExport()
            }
        }
    }
}
