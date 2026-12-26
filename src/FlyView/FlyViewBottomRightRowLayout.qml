import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FlyView
import QGroundControl.TitanTelemetry

RowLayout {
    id: _root

    property var backdrops: []  // Titan: what is behind the row, blurred under the telemetry panel

    // Titan: the fork's telemetry panel in place of upstream's TelemetryValuesBar
    TelemetryPanel {
        Layout.alignment:   Qt.AlignBottom
        extraWidth:         instrumentPanel.extraValuesWidth
        backdrops:          _root.backdrops
    }

    FlyViewInstrumentPanel {
        id:                 instrumentPanel
        Layout.alignment:   Qt.AlignBottom
        visible:            QGroundControl.corePlugin.options.flyView.showInstrumentPanel && _showSingleVehicleUI
    }
}
