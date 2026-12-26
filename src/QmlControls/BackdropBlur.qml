import QtQuick
import QtQuick.Effects

/// Titan: frosted glass under a translucent Fly View widget, as behind the toolbar: what is behind the widget, blurred,
/// within its rounded corners. Place it under the widget's background, the same size.
Item {
    id: root

    /// What can be behind the widget, topmost first: the first shown under the middle of this one is blurred
    property var  backdrops: []
    property real radius:    0

    // Every position and size the area depends on is read here, so that it follows the widget, the backdrop and every
    // item between them as they move
    readonly property Item _backdrop: {
        _readGeometry()
        for (const candidate of backdrops) {
            if (!candidate || !candidate.visible || candidate.opacity <= 0) {
                continue
            }
            const center = mapToItem(candidate, width / 2, height / 2)
            if (center.x >= 0 && center.y >= 0 && center.x < candidate.width && center.y < candidate.height) {
                return candidate
            }
        }
        return null
    }
    readonly property rect _area: {
        _readGeometry()
        return _backdrop ? mapToItem(_backdrop, 0, 0, width, height) : Qt.rect(0, 0, 0, 0)
    }

    function _readGeometry() {
        for (let item = root; item; item = item.parent) {
            item.x; item.y; item.width; item.height; item.scale
        }
        for (const candidate of backdrops) {
            if (candidate) {
                candidate.x; candidate.y; candidate.width; candidate.height; candidate.scale; candidate.visible; candidate.opacity
            }
        }
    }

    ShaderEffectSource {
        id:             blurSource
        anchors.fill:   parent
        sourceItem:     root._backdrop
        sourceRect:     root._area
        visible:        false
    }

    Rectangle {
        id:             blurMask
        anchors.fill:   parent
        radius:         root.radius
        antialiasing:   true
        visible:        false
        layer.enabled:  true
    }

    MultiEffect {
        anchors.fill:       parent
        source:             blurSource
        visible:            !!root._backdrop
        autoPaddingEnabled: false
        blurEnabled:        true
        blur:               0.6
        blurMax:            48
        maskEnabled:        true
        maskSource:         blurMask
        maskThresholdMin:   0.5
        maskSpreadAtMin:    1.0
    }
}
