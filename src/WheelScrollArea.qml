import QtQuick
import "WheelDelta.js" as WheelDelta

MouseArea {
    required property Flickable target
    property real pixelMultiplier: 1.3
    property real notchStep: 180
    property bool allowHorizontal: false

    anchors.fill: target
    acceptedButtons: Qt.NoButton
    hoverEnabled: false
    z: 5

    onWheel: function(wheel) {
        target.cancelFlick()
        const d = WheelDelta.classify(wheel, notchStep, pixelMultiplier)
        const deltaY = d.y
        if (deltaY !== 0) {
            const minY = target.originY - target.topMargin
            const maxY = Math.max(minY, target.originY + target.contentHeight - target.height + target.bottomMargin)
            target.contentY = Math.max(minY, Math.min(maxY, target.contentY - deltaY))
        }
        if (allowHorizontal) {
            const deltaX = d.x
            if (deltaX !== 0 && target.contentWidth > target.width) {
                const minX = target.originX - target.leftMargin
                const maxX = Math.max(minX, target.originX + target.contentWidth - target.width + target.rightMargin)
                target.contentX = Math.max(minX, Math.min(maxX, target.contentX - deltaX))
            }
        }
        wheel.accepted = true
    }
}
