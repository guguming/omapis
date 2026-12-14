import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: root

    required property bool active
    required property color canvasColor
    required property color dividerColor
    required property color mutedColor

    property real zoom: 1.0
    property bool showInfo: false

    signal paneActivated()
    signal toastRequested(string message)

    readonly property bool hasPaper: backend.currentPaperIndex >= 0
    readonly property bool hasPdf: hasPaper && Boolean(backend.currentPaper.hasPdf)
    readonly property bool showingPdf: hasPdf && !showInfo && backend.pdfErrorCode === ""

    color: root.canvasColor

    function zoomIn() {
        zoom = Math.min(2.5, Math.round((zoom + 0.15) * 100) / 100)
    }

    function zoomOut() {
        zoom = Math.max(0.5, Math.round((zoom - 0.15) * 100) / 100)
    }

    function resetZoom() {
        zoom = 1.0
    }

    function scrollBy(pixels) {
        if (root.showingPdf) {
            const maxY = Math.max(0, pdfList.contentHeight - pdfList.height)
            pdfList.contentY = Math.max(0, Math.min(maxY, pdfList.contentY + pixels))
        } else {
            const maxInfoY = Math.max(0, infoFlick.contentHeight - infoFlick.height)
            infoFlick.contentY = Math.max(0, Math.min(maxInfoY, infoFlick.contentY + pixels))
        }
    }

    function scrollPage(direction) {
        scrollBy(direction * Math.max(200, root.height * 0.82))
    }

    Connections {
        target: backend
        function onPdfChanged() {
            pdfList.contentY = 0
        }
        function onSelectionChanged() {
            infoFlick.contentY = 0
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Top toolbar
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 38
            color: theme.background

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 10
                spacing: 6

                Label {
                    Layout.fillWidth: true
                    font.pixelSize: 12
                    color: root.active ? theme.accent : root.mutedColor
                    elide: Text.ElideRight
                    text: {
                        if (!root.hasPaper)
                            return qsTr("Preview")
                        if (root.showingPdf && backend.pdfPageCount > 0) {
                            const curPage = Math.max(1, Math.min(backend.pdfPageCount, pdfList.currentVisiblePage + 1))
                            return qsTr("Page %1 of %2").arg(curPage).arg(backend.pdfPageCount)
                        }
                        if (root.showingPdf && backend.pdfLoading)
                            return qsTr("Loading PDF…")
                        return qsTr("Details")
                    }
                }

                // Zoom controls (only while showing PDF)
                RowLayout {
                    visible: root.showingPdf && backend.pdfPageCount > 0
                    spacing: 2

                    Rectangle {
                        Layout.preferredWidth: 24
                        Layout.preferredHeight: 24
                        radius: Math.min(4, theme.radius)
                        color: zOutHover.hovered ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08) : "transparent"
                        HoverHandler { id: zOutHover }
                        Label { anchors.centerIn: parent; text: "−"; font.pixelSize: 13; color: theme.foreground }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.zoomOut() }
                    }

                    Rectangle {
                        Layout.preferredWidth: 44
                        Layout.preferredHeight: 24
                        radius: Math.min(4, theme.radius)
                        color: zResetHover.hovered ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08) : "transparent"
                        HoverHandler { id: zResetHover }
                        Label {
                            anchors.centerIn: parent
                            text: Math.round(root.zoom * 100) + "%"
                            font.pixelSize: 11
                            color: root.mutedColor
                        }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.resetZoom() }
                    }

                    Rectangle {
                        Layout.preferredWidth: 24
                        Layout.preferredHeight: 24
                        radius: Math.min(4, theme.radius)
                        color: zInHover.hovered ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08) : "transparent"
                        HoverHandler { id: zInHover }
                        Label { anchors.centerIn: parent; text: "+"; font.pixelSize: 13; color: theme.foreground }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.zoomIn() }
                    }
                }

                // Info / PDF toggle button
                Rectangle {
                    visible: root.hasPdf
                    Layout.preferredWidth: infoToggleLbl.implicitWidth + 14
                    Layout.preferredHeight: 24
                    radius: Math.min(4, theme.radius)
                    color: root.showInfo
                        ? theme.accent
                        : (infoHover.hovered ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08) : "transparent")
                    border.width: root.showInfo ? 0 : 1
                    border.color: root.dividerColor
                    HoverHandler { id: infoHover }

                    Label {
                        id: infoToggleLbl
                        anchors.centerIn: parent
                        text: root.showInfo ? qsTr("PDF") : qsTr("Info")
                        font.pixelSize: 11
                        color: root.showInfo ? theme.accentForeground : theme.foreground
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.showInfo = !root.showInfo
                    }
                }

                // External open button (Sioyek / system PDF viewer)
                Rectangle {
                    visible: root.hasPdf
                    Layout.preferredWidth: openLbl.implicitWidth + 14
                    Layout.preferredHeight: 24
                    radius: Math.min(4, theme.radius)
                    color: openHover.hovered
                        ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.10)
                        : "transparent"
                    border.width: 1
                    border.color: root.dividerColor
                    HoverHandler { id: openHover }

                    Label {
                        id: openLbl
                        anchors.centerIn: parent
                        text: qsTr("Open")
                        font.pixelSize: 11
                        color: theme.foreground
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: backend.openExternalPdf()
                    }
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: root.dividerColor
            }
        }

        // Main preview canvas
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            // Embedded PDF view
            ListView {
                id: pdfList
                objectName: "pdfView"
                anchors.fill: parent
                visible: root.showingPdf && backend.pdfPageCount > 0
                clip: true
                spacing: 12
                topMargin: 14
                bottomMargin: 18
                cacheBuffer: 1400
                model: backend.pdfPageCount
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                readonly property int currentVisiblePage: {
                    var idx = indexAt(width / 2, contentY + height * 0.25)
                    return idx >= 0 ? idx : 0
                }

                // Base width fits the viewport with comfortable margin, scaled by zoom.
                readonly property real pageWidth: Math.max(240, (width - 32) * root.zoom)
                // Quantize requested render width to 64px buckets so resizing avoids re-rendering every pixel.
                readonly property int renderWidth: Math.max(
                    256,
                    Math.round((pageWidth * Screen.devicePixelRatio) / 64) * 64
                )

                delegate: Item {
                    id: pageDelegate
                    required property int index

                    readonly property real ratio: (index >= 0 && index < backend.pdfPageRatios.length)
                        ? backend.pdfPageRatios[index]
                        : 1.414
                    readonly property real sheetWidth: pdfList.pageWidth
                    readonly property real sheetHeight: Math.round(sheetWidth * ratio)

                    width: pdfList.width
                    height: sheetHeight

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: pageDelegate.sheetWidth
                        height: pageDelegate.sheetHeight
                        color: "#ffffff"
                        border.width: 1
                        border.color: root.dividerColor

                        Image {
                            anchors.fill: parent
                            asynchronous: true
                            cache: false
                            smooth: true
                            mipmap: true
                            fillMode: Image.Stretch
                            source: backend.pdfRevision > 0
                                ? ("image://pdf/" + backend.pdfRevision + "/" + pageDelegate.index + "/" + pdfList.renderWidth)
                                : ""
                        }

                        Label {
                            anchors.centerIn: parent
                            visible: parent.children[0].status === Image.Loading
                            text: String(pageDelegate.index + 1)
                            font.pixelSize: 18
                            color: "#999999"
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.LeftButton
                        onPressed: function(mouse) {
                            root.paneActivated()
                            mouse.accepted = false
                        }
                    }
                }
            }

            // Loading indicator while Poppler opens the PDF header
            Label {
                anchors.centerIn: parent
                visible: root.showingPdf && backend.pdfLoading
                text: qsTr("Loading PDF…")
                font.pixelSize: 13
                color: root.mutedColor
            }

            // Metadata & Abstract card (when no PDF, PDF missing/error, or Info toggled)
            Flickable {
                id: infoFlick
                objectName: "detailsView"
                anchors.fill: parent
                visible: root.hasPaper && !root.showingPdf
                clip: true
                contentWidth: width
                contentHeight: detailsColumn.implicitHeight + 48
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                ColumnLayout {
                    id: detailsColumn
                    x: 24
                    y: 22
                    width: Math.max(200, infoFlick.width - 48)
                    spacing: 14

                    // Notice banner if PDF file is missing or failed to open
                    Rectangle {
                        visible: !root.hasPdf || backend.pdfErrorCode !== ""
                        Layout.fillWidth: true
                        Layout.preferredHeight: noticeLabel.implicitHeight + 14
                        radius: Math.min(4, theme.radius)
                        color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.05)
                        border.width: 1
                        border.color: root.dividerColor

                        Label {
                            id: noticeLabel
                            anchors.fill: parent
                            anchors.margins: 7
                            font.pixelSize: 12
                            color: root.mutedColor
                            wrapMode: Text.Wrap
                            text: backend.pdfErrorCode === "missing"
                                ? qsTr("PDF file not found on disk")
                                : (backend.pdfErrorCode === "open_failed" || backend.pdfErrorCode === "locked"
                                    ? qsTr("Could not render this PDF")
                                    : qsTr("No PDF attached to this entry"))
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: backend.currentPaper.title || ""
                        font.pixelSize: 18
                        font.weight: Font.DemiBold
                        color: theme.foreground
                        wrapMode: Text.Wrap
                    }

                    Label {
                        Layout.fillWidth: true
                        visible: Boolean(backend.currentPaper.author)
                        text: backend.currentPaper.author || ""
                        font.pixelSize: 13
                        color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.80)
                        wrapMode: Text.Wrap
                    }

                    // Key metadata grid
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 16
                        rowSpacing: 6

                        Label {
                            visible: Boolean(backend.currentPaper.year)
                            text: qsTr("Year")
                            font.pixelSize: 12
                            color: root.mutedColor
                        }
                        Label {
                            visible: Boolean(backend.currentPaper.year)
                            Layout.fillWidth: true
                            text: backend.currentPaper.year || ""
                            font.pixelSize: 12
                            color: theme.foreground
                        }

                        Label {
                            visible: Boolean(backend.currentPaper.venue)
                            text: qsTr("Venue")
                            font.pixelSize: 12
                            color: root.mutedColor
                        }
                        Label {
                            visible: Boolean(backend.currentPaper.venue)
                            Layout.fillWidth: true
                            text: backend.currentPaper.journal || backend.currentPaper.university || backend.currentPaper.venue || ""
                            font.pixelSize: 12
                            color: theme.foreground
                            wrapMode: Text.Wrap
                        }

                        Label {
                            visible: Boolean(backend.currentPaper.doi)
                            text: "DOI"
                            font.pixelSize: 12
                            color: root.mutedColor
                        }
                        Label {
                            visible: Boolean(backend.currentPaper.doi)
                            Layout.fillWidth: true
                            text: backend.currentPaper.doi || ""
                            font.pixelSize: 12
                            color: theme.accent
                            wrapMode: Text.WrapAnywhere
                        }

                        Label {
                            visible: Boolean(backend.currentPaper.ref)
                            text: qsTr("Citekey")
                            font.pixelSize: 12
                            color: root.mutedColor
                        }
                        Label {
                            visible: Boolean(backend.currentPaper.ref)
                            Layout.fillWidth: true
                            text: backend.currentPaper.ref || ""
                            font.pixelSize: 12
                            color: theme.foreground
                            wrapMode: Text.WrapAnywhere
                        }
                    }

                    // Quick actions
                    Flow {
                        Layout.fillWidth: true
                        spacing: 8

                        Button {
                            id: copyRefBtn
                            visible: Boolean(backend.currentPaper.ref)
                            text: qsTr("Copy citekey")
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: {
                                backend.copyToClipboard(backend.currentPaper.ref)
                                root.toastRequested(qsTr("Copied citekey"))
                            }
                        }

                        Button {
                            visible: Boolean(backend.currentPaper.doi)
                            text: qsTr("Copy DOI")
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: {
                                backend.copyToClipboard(backend.currentPaper.doi)
                                root.toastRequested(qsTr("Copied DOI"))
                            }
                        }

                        Button {
                            visible: Boolean(backend.currentPaper.docFolder)
                            text: qsTr("Open folder")
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.openPaperFolder()
                        }
                    }

                    // Tags
                    Flow {
                        Layout.fillWidth: true
                        visible: Boolean(backend.currentPaper.tags && backend.currentPaper.tags.length > 0)
                        spacing: 6

                        Repeater {
                            model: backend.currentPaper.tags || []
                            delegate: Rectangle {
                                required property string modelData
                                width: tagLabel.implicitWidth + 14
                                height: 22
                                radius: Math.min(4, theme.radius)
                                color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.07)

                                Label {
                                    id: tagLabel
                                    anchors.centerIn: parent
                                    text: modelData
                                    font.pixelSize: 11
                                    color: theme.foreground
                                }
                            }
                        }
                    }

                    // Abstract
                    ColumnLayout {
                        Layout.fillWidth: true
                        visible: Boolean(backend.currentPaper.abstractText)
                        spacing: 6

                        Label {
                            text: qsTr("Abstract")
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            color: root.mutedColor
                        }

                        Label {
                            Layout.fillWidth: true
                            text: backend.currentPaper.abstractText || ""
                            font.pixelSize: 13
                            lineHeight: 1.45
                            color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.88)
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }

            // Empty state when no paper is selected
            Label {
                anchors.centerIn: parent
                visible: !root.hasPaper
                text: qsTr("Select a paper to preview")
                font.pixelSize: 13
                color: root.mutedColor
            }
        }
    }
}
