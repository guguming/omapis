import QtQuick
import QtQuick.Controls

Rectangle {
    id: sheet

    required property int pageIndex
    required property string imageSource
    required property string loadingLabel
    required property color dividerColor

    color: "#ffffff"
    border.width: 1
    border.color: sheet.dividerColor

    Image {
        id: pageImg
        anchors.fill: parent
        asynchronous: true
        cache: false
        smooth: true
        mipmap: false
        fillMode: Image.Stretch
        source: sheet.imageSource
    }

    // Search hit highlight rectangles
    Repeater {
        model: backend.pdfSearchHighlights[String(sheet.pageIndex)] || []
        delegate: Rectangle {
            required property var modelData
            readonly property bool isActiveHit: modelData.hitIndex === backend.pdfSearchCurrent
            x: modelData.x * sheet.width
            y: modelData.y * sheet.height
            width: Math.max(6, modelData.w * sheet.width)
            height: Math.max(6, modelData.h * sheet.height)
            radius: 2
            color: isActiveHit ? Qt.rgba(1.0, 0.58, 0.0, 0.45) : Qt.rgba(1.0, 0.85, 0.15, 0.38)
            border.width: isActiveHit ? 1 : 0
            border.color: "#E06C00"
        }
    }

    Label {
        anchors.centerIn: parent
        visible: pageImg.status === Image.Loading
        text: sheet.loadingLabel
        font.pixelSize: 18
        color: "#999999"
    }
}
