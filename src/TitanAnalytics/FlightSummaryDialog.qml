import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// A flight's summary as the vehicle disarms (TitanAnalytics.flightSummary), as TitanPlanner shows it: each line's
/// label beside its value, and a check box that turns the summaries off (Fly View settings' showFlightSummary)
QGCPopupDialog {
    id: root

    /// [{ label, value }]
    property var lines: []

    buttons: Dialog.Ok

    readonly property var _showSummary: QGroundControl.settingsManager.flyViewSettings.showFlightSummary

    // The grid's cells, row by row: each line's label, then its value
    readonly property var _cells: {
        const cells = []
        for (const line of root.lines) {
            cells.push(line.label, line.value)
        }
        return cells
    }

    ColumnLayout {
        spacing: ScreenTools.defaultFontPixelHeight

        GridLayout {
            columns:        2
            columnSpacing:  ScreenTools.defaultFontPixelWidth * 3
            rowSpacing:     ScreenTools.defaultFontPixelHeight / 3

            Repeater {
                model: root._cells

                QGCLabel {
                    required property int       index
                    required property string    modelData

                    readonly property bool _value: index % 2 === 1

                    text:                   modelData
                    font.bold:              _value
                    opacity:                _value ? 1 : 0.7
                    wrapMode:               Text.WordWrap
                    Layout.alignment:       Qt.AlignTop
                    Layout.maximumWidth:    _value ? ScreenTools.defaultFontPixelWidth * 40 : -1
                }
            }
        }

        QGCCheckBox {
            text:       qsTr("Don't show again")
            checked:    !root._showSummary.rawValue
            onClicked:  root._showSummary.rawValue = !checked
        }
    }
}
