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
    property var selectionRects: []

    signal selectionPressed(real xNorm, real yNorm)
    signal selectionDragged(real xNorm, real yNorm)
    signal selectionReleased()
    signal selectionDoubleClicked(real xNorm, real yNorm)

    readonly property string targetSource: (renderActive && pdfRevision > 0 && renderWidth > 0)
        ? ("image://pdf/" + pdfRevision + "/" + pageIndex + "/" + renderWidth)
        : ""

    // Ping-pong double buffer: only one slot holds a texture in steady state;
    // when renderWidth changes for the same page, the inactive slot decodes the
    // new resolution while the front slot stays visible on GPU with zero flash,
    // then swaps and releases the old slot immediately on Image.Ready.
    property int frontSlot: 0
    property int frontRevision: -1
    property int frontPage: -1
    property string frontSource: ""
    property string slot0Source: ""
    property string slot1Source: ""

    readonly property bool showingReadyImage: (frontSlot === 0 ? img0.visible : img1.visible)

    function syncTarget() {
        if (targetSource === "") {
            slot0Source = ""
            slot1Source = ""
            frontSource = ""
            frontRevision = -1
            frontPage = -1
            return
        }
        const samePage = (frontRevision === pdfRevision && frontPage === pageIndex && frontSource !== "")
        if (samePage && frontSource === targetSource) {
            if (frontSlot === 0)
                slot1Source = ""
            else
                slot0Source = ""
            return
        }
        if (!samePage) {
            frontSlot = 0
            frontSource = ""
            frontRevision = -1
            frontPage = -1
            slot1Source = ""
            slot0Source = targetSource
            return
        }
        if (frontSlot === 0)
            slot1Source = targetSource
        else
            slot0Source = targetSource
    }

    onTargetSourceChanged: syncTarget()
    Component.onCompleted: syncTarget()

    color: "#ffffff"
    border.width: 1
    border.color: sheet.dividerColor

    Image {
        id: img0
        anchors.fill: parent
        asynchronous: true
        cache: false
        smooth: true
        mipmap: false
        fillMode: Image.Stretch
        visible: sheet.frontSlot === 0 && status === Image.Ready && sheet.slot0Source !== ""
        source: sheet.slot0Source
        onStatusChanged: {
            if (status === Image.Ready && sheet.slot0Source !== "" && sheet.slot0Source === sheet.targetSource) {
                sheet.frontSlot = 0
                sheet.frontSource = sheet.slot0Source
                sheet.frontRevision = sheet.pdfRevision
                sheet.frontPage = sheet.pageIndex
                sheet.slot1Source = ""
            }
        }
    }

    Image {
        id: img1
        anchors.fill: parent
        asynchronous: true
        cache: false
        smooth: true
        mipmap: false
        fillMode: Image.Stretch
        visible: sheet.frontSlot === 1 && status === Image.Ready && sheet.slot1Source !== ""
        source: sheet.slot1Source
        onStatusChanged: {
            if (status === Image.Ready && sheet.slot1Source !== "" && sheet.slot1Source === sheet.targetSource) {
                sheet.frontSlot = 1
                sheet.frontSource = sheet.slot1Source
                sheet.frontRevision = sheet.pdfRevision
                sheet.frontPage = sheet.pageIndex
                sheet.slot0Source = ""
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

    // Selected text highlight rectangles
    Repeater {
        model: sheet.selectionRects || []
        delegate: Rectangle {
            required property var modelData
            x: modelData.x * sheet.width
            y: modelData.y * sheet.height
            width: Math.max(2, modelData.w * sheet.width)
            height: Math.max(2, modelData.h * sheet.height)
            color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.30)
        }
    }

    MouseArea {
        id: selectionArea
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton
        hoverEnabled: true
        preventStealing: true
        cursorShape: Qt.IBeamCursor
        z: 2

        onPressed: function(mouse) {
            sheet.selectionPressed(Math.max(0, Math.min(1, mouse.x / sheet.width)),
                                   Math.max(0, Math.min(1, mouse.y / sheet.height)))
            mouse.accepted = true
        }
        onPositionChanged: function(mouse) {
            if (!pressed)
                return
            sheet.selectionDragged(Math.max(0, Math.min(1, mouse.x / sheet.width)),
                                   Math.max(0, Math.min(1, mouse.y / sheet.height)))
        }
        onReleased: function(mouse) {
            sheet.selectionReleased()
            mouse.accepted = true
        }
        onDoubleClicked: function(mouse) {
            sheet.selectionDoubleClicked(Math.max(0, Math.min(1, mouse.x / sheet.width)),
                                         Math.max(0, Math.min(1, mouse.y / sheet.height)))
            mouse.accepted = true
        }
    }

    Label {
        anchors.centerIn: parent
        visible: sheet.targetSource !== "" && !sheet.showingReadyImage
        text: sheet.loadingLabel
        font.pixelSize: 18
        color: "#999999"
    }
}
