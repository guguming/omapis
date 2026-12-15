import QtQuick
import QtQuick.Controls

Rectangle {
    id: sheet

    required property int pdfRevision
    required property int pageIndex
    required property int renderWidth
    required property bool renderActive
    required property string loadingLabel
    required property color dividerColor

    readonly property string targetSource: (renderActive && pdfRevision > 0 && renderWidth > 0)
        ? ("image://pdf/" + pdfRevision + "/" + pageIndex + "/" + renderWidth)
        : ""

    property string committedSource: ""
    property int committedRevision: -1
    property int committedPage: -1
    readonly property bool hasCommittedForPage: committedSource !== ""
        && committedRevision === pdfRevision
        && committedPage === pageIndex

    color: "#ffffff"
    border.width: 1
    border.color: sheet.dividerColor

    // Keep the previously rendered resolution stretched underneath while a new
    // width is decoding for the same (revision, pageIndex) to avoid white flashes.
    Image {
        id: prevImg
        anchors.fill: parent
        asynchronous: true
        cache: false
        smooth: true
        mipmap: false
        fillMode: Image.Stretch
        visible: sheet.hasCommittedForPage
        source: sheet.hasCommittedForPage ? sheet.committedSource : ""
    }

    Image {
        id: currImg
        anchors.fill: parent
        asynchronous: true
        cache: false
        smooth: true
        mipmap: false
        fillMode: Image.Stretch
        visible: status === Image.Ready
        source: sheet.targetSource
        onStatusChanged: {
            if (status === Image.Ready && sheet.targetSource !== "") {
                sheet.committedSource = sheet.targetSource
                sheet.committedRevision = sheet.pdfRevision
                sheet.committedPage = sheet.pageIndex
            }
        }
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
        visible: currImg.status === Image.Loading && !(sheet.hasCommittedForPage && prevImg.status === Image.Ready)
        text: sheet.loadingLabel
        font.pixelSize: 18
        color: "#999999"
    }
}
