import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: root

    required property bool active
    required property bool outlineVisible
    required property color canvasColor
    required property color dividerColor
    required property color mutedColor

    property real zoom: 1.0
    property bool showInfo: false
    property bool singlePageMode: false
    property int currentPage: 0
    property bool pdfSearchOpen: false

    readonly property bool inputFocused: pageInput.activeFocus || pdfSearchInput.activeFocus
    readonly property bool hasPaper: backend.currentPaperIndex >= 0
    readonly property bool hasPdf: hasPaper && Boolean(backend.currentPaper.hasPdf)
    readonly property bool showingPdf: hasPdf && !showInfo && backend.pdfErrorCode === ""

    signal paneActivated()
    signal toggleOutlineRequested()
    signal toastRequested(string message)

    color: root.canvasColor

    function currentPageLabel() {
        if (backend.pdfPageCount <= 0)
            return ""
        const idx = Math.max(0, Math.min(backend.pdfPageCount - 1, root.currentPage))
        if (idx < backend.pdfPageLabels.length && backend.pdfPageLabels[idx] !== "")
            return backend.pdfPageLabels[idx]
        return String(idx + 1)
    }

    function goToPage(pageIndex) {
        if (backend.pdfPageCount <= 0)
            return
        const clamped = Math.max(0, Math.min(backend.pdfPageCount - 1, pageIndex))
        root.currentPage = clamped
        if (!root.singlePageMode)
            pdfList.positionViewAtIndex(clamped, ListView.Beginning)
    }

    function submitPageInput() {
        const target = backend.resolvePageInput(pageInput.text)
        if (target >= 0) {
            root.goToPage(target)
        } else {
            pageInput.text = root.currentPageLabel()
        }
        pageInput.focus = false
    }

    function toggleSinglePageMode() {
        root.singlePageMode = !root.singlePageMode
        if (!root.singlePageMode) {
            Qt.callLater(function() {
                pdfList.positionViewAtIndex(root.currentPage, ListView.Beginning)
            })
        }
    }

    function openPdfSearch() {
        if (!root.showingPdf)
            return
        root.pdfSearchOpen = true
        pdfSearchInput.forceActiveFocus()
        pdfSearchInput.selectAll()
    }

    function closePdfSearch() {
        root.pdfSearchOpen = false
        pdfSearchInput.focus = false
        pdfSearchInput.text = ""
        backend.clearPdfSearch()
    }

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
            if (root.singlePageMode) {
                root.goToPage(root.currentPage + (pixels > 0 ? 1 : -1))
                return
            }
            const maxY = Math.max(0, pdfList.contentHeight - pdfList.height)
            pdfList.contentY = Math.max(0, Math.min(maxY, pdfList.contentY + pixels))
        } else {
            const maxInfoY = Math.max(0, infoFlick.contentHeight - infoFlick.height)
            infoFlick.contentY = Math.max(0, Math.min(maxInfoY, infoFlick.contentY + pixels))
        }
    }

    function scrollPage(direction) {
        if (root.showingPdf && root.singlePageMode) {
            root.goToPage(root.currentPage + direction)
            return
        }
        scrollBy(direction * Math.max(200, root.height * 0.82))
    }

    Connections {
        target: backend
        function onPdfChanged() {
            root.currentPage = 0
            pdfList.contentY = 0
            if (!pageInput.activeFocus)
                pageInput.text = root.currentPageLabel()
        }
        function onSelectionChanged() {
            infoFlick.contentY = 0
            root.pdfSearchOpen = false
            pdfSearchInput.text = ""
        }
        function onPdfSearchHitReady(pageIndex) {
            root.goToPage(pageIndex)
        }
    }

    onCurrentPageChanged: {
        if (!pageInput.activeFocus)
            pageInput.text = root.currentPageLabel()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Slim top toolbar
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 38
            color: theme.background

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                spacing: 6

                // Outline toggle button (shown here when OutlinePane is hidden)
                Rectangle {
                    objectName: "expandOutlineButton"
                    visible: root.hasPdf && !root.outlineVisible
                    Layout.preferredWidth: 26
                    Layout.preferredHeight: 26
                    radius: Math.min(4, theme.radius)
                    color: tocHover.hovered
                        ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                        : "transparent"

                    HoverHandler { id: tocHover }

                    Glyph {
                        anchors.centerIn: parent
                        name: "toc"
                        iconSize: 15
                        color: root.mutedColor
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.toggleOutlineRequested()
                    }
                }

                // Editable logical page control: [ 5 ] / 13
                RowLayout {
                    visible: root.showingPdf && backend.pdfPageCount > 0
                    spacing: 4

                    Rectangle {
                        Layout.preferredWidth: 42
                        Layout.preferredHeight: 24
                        radius: Math.min(4, theme.radius)
                        color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b,
                                       pageInput.activeFocus ? 0.09 : 0.04)
                        border.width: 1
                        border.color: pageInput.activeFocus ? theme.accent : root.dividerColor

                        TextInput {
                            id: pageInput
                            objectName: "pageInput"
                            anchors.fill: parent
                            anchors.leftMargin: 4
                            anchors.rightMargin: 4
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            font.pixelSize: 11
                            color: theme.foreground
                            selectionColor: theme.accent
                            selectedTextColor: theme.accentForeground
                            clip: true
                            text: root.currentPageLabel()
                            onActiveFocusChanged: {
                                if (activeFocus)
                                    selectAll()
                                else
                                    text = root.currentPageLabel()
                            }
                            Keys.onReturnPressed: root.submitPageInput()
                            Keys.onEnterPressed: root.submitPageInput()
                            Keys.onEscapePressed: {
                                text = root.currentPageLabel()
                                focus = false
                            }
                        }
                    }

                    Label {
                        text: "/ " + backend.pdfPageCount
                        font.pixelSize: 11
                        color: root.mutedColor
                    }
                }

                // Fallback title when loading or showing Details / no PDF
                Label {
                    visible: !(root.showingPdf && backend.pdfPageCount > 0)
                    font.pixelSize: 12
                    color: root.active ? theme.accent : root.mutedColor
                    text: !root.hasPaper
                        ? qsTr("Preview")
                        : (root.showingPdf && backend.pdfLoading ? qsTr("Loading PDF…") : qsTr("Details"))
                }

                Item { Layout.fillWidth: true }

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
                        Layout.preferredWidth: 42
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

                // Single-page vs continuous view toggle icon
                Rectangle {
                    objectName: "viewModeButton"
                    visible: root.showingPdf && backend.pdfPageCount > 0
                    Layout.preferredWidth: 26
                    Layout.preferredHeight: 26
                    radius: Math.min(4, theme.radius)
                    color: root.singlePageMode
                        ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.18)
                        : (modeHover.hovered ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08) : "transparent")
                    HoverHandler { id: modeHover }

                    Glyph {
                        anchors.centerIn: parent
                        name: root.singlePageMode ? "view-single" : "view-continuous"
                        iconSize: 15
                        color: root.singlePageMode ? theme.accent : theme.foreground
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.toggleSinglePageMode()
                    }
                }

                // In-PDF search icon button
                Rectangle {
                    objectName: "pdfSearchButton"
                    visible: root.showingPdf && backend.pdfPageCount > 0
                    Layout.preferredWidth: 26
                    Layout.preferredHeight: 26
                    radius: Math.min(4, theme.radius)
                    color: root.pdfSearchOpen
                        ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.18)
                        : (pSearchHover.hovered ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08) : "transparent")
                    HoverHandler { id: pSearchHover }

                    Glyph {
                        anchors.centerIn: parent
                        name: "search"
                        iconSize: 14
                        color: root.pdfSearchOpen ? theme.accent : theme.foreground
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.pdfSearchOpen ? root.closePdfSearch() : root.openPdfSearch()
                    }
                }

                // Info / PDF toggle icon button
                Rectangle {
                    objectName: "infoButton"
                    visible: root.hasPdf
                    Layout.preferredWidth: 26
                    Layout.preferredHeight: 26
                    radius: Math.min(4, theme.radius)
                    color: root.showInfo
                        ? theme.accent
                        : (infoHover.hovered ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08) : "transparent")
                    HoverHandler { id: infoHover }

                    Glyph {
                        anchors.centerIn: parent
                        name: "info"
                        iconSize: 15
                        color: root.showInfo ? theme.accentForeground : theme.foreground
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.showInfo = !root.showInfo
                    }
                }

                // External open menu icon button
                Rectangle {
                    id: externalBtn
                    objectName: "externalMenuButton"
                    visible: root.hasPaper
                    Layout.preferredWidth: 26
                    Layout.preferredHeight: 26
                    radius: Math.min(4, theme.radius)
                    color: externalMenu.opened || extHover.hovered
                        ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.10)
                        : "transparent"
                    HoverHandler { id: extHover }

                    Glyph {
                        anchors.centerIn: parent
                        name: "external"
                        iconSize: 15
                        color: theme.foreground
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: externalMenu.opened ? externalMenu.close() : externalMenu.open()
                    }

                    Popup {
                        id: externalMenu
                        objectName: "externalMenu"
                        y: externalBtn.height + 4
                        x: externalBtn.width - width
                        padding: 6
                        focus: true
                        background: Rectangle {
                            color: theme.background
                            border.width: 1
                            border.color: root.dividerColor
                            radius: Math.min(6, theme.radius)
                        }

                        ColumnLayout {
                            spacing: 2
                            LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
                            LayoutMirroring.childrenInherit: true

                            // 1. Copy relative path
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 175
                                Layout.preferredHeight: 28
                                radius: Math.min(4, theme.radius)
                                color: relHover.hovered
                                    ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                                    : "transparent"
                                HoverHandler { id: relHover }
                                Label {
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.left: parent.left
                                    anchors.leftMargin: 10
                                    text: qsTr("Copy relative path")
                                    font.pixelSize: 12
                                    color: theme.foreground
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        backend.copyToClipboard(backend.currentRelativePath())
                                        root.toastRequested(qsTr("Copied relative path"))
                                        externalMenu.close()
                                    }
                                }
                            }

                            // 2. Copy absolute path
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 28
                                radius: Math.min(4, theme.radius)
                                color: absHover.hovered
                                    ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                                    : "transparent"
                                HoverHandler { id: absHover }
                                Label {
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.left: parent.left
                                    anchors.leftMargin: 10
                                    text: qsTr("Copy absolute path")
                                    font.pixelSize: 12
                                    color: theme.foreground
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        backend.copyToClipboard(backend.currentAbsolutePath())
                                        root.toastRequested(qsTr("Copied absolute path"))
                                        externalMenu.close()
                                    }
                                }
                            }

                            Rectangle {
                                visible: backend.externalApps.length > 0
                                Layout.fillWidth: true
                                Layout.preferredHeight: 1
                                Layout.topMargin: 3
                                Layout.bottomMargin: 3
                                color: root.dividerColor
                            }

                            // 3+. Detected PDF viewers, browsers, and file managers
                            Repeater {
                                model: backend.externalApps
                                delegate: Rectangle {
                                    required property var modelData
                                    readonly property bool canRun: modelData.isFolder || root.hasPdf
                                    visible: canRun
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 28
                                    radius: Math.min(4, theme.radius)
                                    color: appHover.hovered
                                        ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                                        : "transparent"
                                    HoverHandler { id: appHover }
                                    Label {
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.left: parent.left
                                        anchors.leftMargin: 10
                                        text: modelData.isFolder
                                            ? qsTr("Show in %1").arg(modelData.label)
                                            : qsTr("Open in %1").arg(modelData.label)
                                        font.pixelSize: 12
                                        color: theme.foreground
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            backend.openWithApp(modelData.id)
                                            externalMenu.close()
                                        }
                                    }
                                }
                            }
                        }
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

            // Mode 1: Continuous scrollable PDF view
            ListView {
                id: pdfList
                objectName: "pdfView"
                anchors.fill: parent
                visible: root.showingPdf && !root.singlePageMode && backend.pdfPageCount > 0
                clip: true
                spacing: 12
                topMargin: 14
                bottomMargin: 18
                cacheBuffer: 1400
                model: backend.pdfPageCount
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                onContentYChanged: {
                    if (!visible || count === 0)
                        return
                    const idx = indexAt(width / 2, contentY + height * 0.25)
                    if (idx >= 0 && idx !== root.currentPage)
                        root.currentPage = idx
                }

                readonly property real pageWidth: Math.max(240, (width - 32) * root.zoom)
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
                        id: sheetRect
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: pageDelegate.sheetWidth
                        height: pageDelegate.sheetHeight
                        color: "#ffffff"
                        border.width: 1
                        border.color: root.dividerColor

                        Image {
                            id: pageImg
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

                        // Search hit highlight rectangles
                        Repeater {
                            model: backend.pdfSearchHighlights[String(pageDelegate.index)] || []
                            delegate: Rectangle {
                                required property var modelData
                                readonly property bool isActiveHit: modelData.hitIndex === backend.pdfSearchCurrent
                                x: modelData.x * sheetRect.width
                                y: modelData.y * sheetRect.height
                                width: Math.max(6, modelData.w * sheetRect.width)
                                height: Math.max(6, modelData.h * sheetRect.height)
                                radius: 2
                                color: isActiveHit ? Qt.rgba(1.0, 0.58, 0.0, 0.45) : Qt.rgba(1.0, 0.85, 0.15, 0.38)
                                border.width: isActiveHit ? 1 : 0
                                border.color: "#E06C00"
                            }
                        }

                        Label {
                            anchors.centerIn: parent
                            visible: pageImg.status === Image.Loading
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

            // Mode 2: Fast Single-Page PDF view (fits viewport, wheel flips whole pages)
            Flickable {
                id: singlePageFlick
                objectName: "singlePdfView"
                anchors.fill: parent
                visible: root.showingPdf && root.singlePageMode && backend.pdfPageCount > 0
                clip: true
                contentWidth: Math.max(width, singleSheet.width + 28)
                contentHeight: Math.max(height, singleSheet.height + 28)

                readonly property real pageRatio: (root.currentPage >= 0 && root.currentPage < backend.pdfPageRatios.length)
                    ? backend.pdfPageRatios[root.currentPage]
                    : 1.414
                readonly property real fitWidthByW: Math.max(220, width - 28)
                readonly property real fitWidthByH: Math.max(220, (height - 28) / Math.max(0.2, pageRatio))
                readonly property real baseWidth: Math.min(fitWidthByW, fitWidthByH)
                readonly property real sheetWidth: Math.round(baseWidth * root.zoom)
                readonly property real sheetHeight: Math.round(sheetWidth * pageRatio)
                readonly property int renderWidth: Math.max(
                    256,
                    Math.round((sheetWidth * Screen.devicePixelRatio) / 64) * 64
                )

                Rectangle {
                    id: singleSheet
                    x: Math.max(14, Math.round((singlePageFlick.contentWidth - width) / 2))
                    y: Math.max(14, Math.round((singlePageFlick.contentHeight - height) / 2))
                    width: singlePageFlick.sheetWidth
                    height: singlePageFlick.sheetHeight
                    color: "#ffffff"
                    border.width: 1
                    border.color: root.dividerColor

                    Image {
                        id: singleImg
                        anchors.fill: parent
                        asynchronous: true
                        cache: false
                        smooth: true
                        mipmap: true
                        fillMode: Image.Stretch
                        source: (root.showingPdf && root.singlePageMode && backend.pdfRevision > 0 && backend.pdfPageCount > 0)
                            ? ("image://pdf/" + backend.pdfRevision + "/" + root.currentPage + "/" + singlePageFlick.renderWidth)
                            : ""
                    }

                    Repeater {
                        model: backend.pdfSearchHighlights[String(root.currentPage)] || []
                        delegate: Rectangle {
                            required property var modelData
                            readonly property bool isActiveHit: modelData.hitIndex === backend.pdfSearchCurrent
                            x: modelData.x * singleSheet.width
                            y: modelData.y * singleSheet.height
                            width: Math.max(6, modelData.w * singleSheet.width)
                            height: Math.max(6, modelData.h * singleSheet.height)
                            radius: 2
                            color: isActiveHit ? Qt.rgba(1.0, 0.58, 0.0, 0.45) : Qt.rgba(1.0, 0.85, 0.15, 0.38)
                            border.width: isActiveHit ? 1 : 0
                            border.color: "#E06C00"
                        }
                    }

                    Label {
                        anchors.centerIn: parent
                        visible: singleImg.status === Image.Loading
                        text: root.currentPageLabel()
                        font.pixelSize: 18
                        color: "#999999"
                    }
                }

                // In single-page mode at 100% zoom, mouse wheel flips whole pages immediately.
                WheelHandler {
                    enabled: root.singlePageMode && root.zoom <= 1.01
                    onWheel: function(event) {
                        if (event.angleDelta.y < 0)
                            root.goToPage(root.currentPage + 1)
                        else if (event.angleDelta.y > 0)
                            root.goToPage(root.currentPage - 1)
                        event.accepted = true
                    }
                }
            }

            // Floating compact In-PDF Search bar (top-right overlay)
            Rectangle {
                id: pdfSearchBar
                objectName: "pdfSearchBar"
                visible: root.pdfSearchOpen && root.showingPdf
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.topMargin: 10
                anchors.rightMargin: 14
                width: 280
                height: 34
                radius: Math.min(6, theme.radius)
                color: theme.background
                border.width: 1
                border.color: pdfSearchInput.activeFocus ? theme.accent : root.dividerColor
                z: 10

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 6
                    spacing: 4

                    TextInput {
                        id: pdfSearchInput
                        objectName: "pdfSearchInput"
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignVCenter
                        font.pixelSize: 12
                        color: theme.foreground
                        selectionColor: theme.accent
                        selectedTextColor: theme.accentForeground
                        clip: true
                        Keys.onEscapePressed: root.closePdfSearch()
                        Keys.onReturnPressed: function(event) {
                            if (text.trim() !== backend.pdfSearchQuery) {
                                backend.searchPdf(text)
                            } else if (event.modifiers & Qt.ShiftModifier) {
                                backend.prevPdfSearchHit()
                            } else {
                                backend.nextPdfSearchHit()
                            }
                        }

                        Label {
                            anchors.fill: parent
                            verticalAlignment: Text.AlignVCenter
                            visible: pdfSearchInput.text === ""
                            text: qsTr("Find in PDF…")
                            font.pixelSize: 12
                            color: root.mutedColor
                        }
                    }

                    Label {
                        visible: backend.pdfSearchQuery !== "" || backend.pdfSearching
                        font.pixelSize: 11
                        color: root.mutedColor
                        text: backend.pdfSearching
                            ? "…"
                            : (backend.pdfSearchCount > 0
                                ? ((backend.pdfSearchCurrent + 1) + "/" + backend.pdfSearchCount)
                                : "0")
                    }

                    Rectangle {
                        Layout.preferredWidth: 22
                        Layout.preferredHeight: 22
                        radius: Math.min(4, theme.radius)
                        color: prevHover.hovered ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08) : "transparent"
                        HoverHandler { id: prevHover }
                        Glyph { anchors.centerIn: parent; name: "chevron-up"; iconSize: 13; color: root.mutedColor }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.prevPdfSearchHit() }
                    }

                    Rectangle {
                        Layout.preferredWidth: 22
                        Layout.preferredHeight: 22
                        radius: Math.min(4, theme.radius)
                        color: nextHover.hovered ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08) : "transparent"
                        HoverHandler { id: nextHover }
                        Glyph { anchors.centerIn: parent; name: "chevron-down"; iconSize: 13; color: root.mutedColor }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.nextPdfSearchHit() }
                    }

                    Rectangle {
                        Layout.preferredWidth: 22
                        Layout.preferredHeight: 22
                        radius: Math.min(4, theme.radius)
                        color: closeSearchHover.hovered ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08) : "transparent"
                        HoverHandler { id: closeSearchHover }
                        Glyph { anchors.centerIn: parent; name: "close"; iconSize: 12; color: root.mutedColor }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.closePdfSearch() }
                    }
                }
            }

            // Loading indicator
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
                            text: backend.currentPaper.rawVenue || backend.currentPaper.venue || ""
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

                    Flow {
                        Layout.fillWidth: true
                        spacing: 8

                        Button {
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
