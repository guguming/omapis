import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import "WheelDelta.js" as WheelDelta

Rectangle {
    id: root
    objectName: "pdfPane"

    required property bool active
    required property bool outlineVisible
    required property color canvasColor
    required property color dividerColor
    required property color mutedColor

    property bool resizingPane: false
    property real zoom: 1.0
    property bool customZoom: false
    property real zoomAnchorWidth: 0
    property bool showInfo: false
    readonly property bool singlePageMode: backend.singlePageMode
    property int currentPage: 0
    property bool pdfSearchOpen: false
    property bool restoringState: false
    property int restoreToken: 0
    property string lastPaperId: ""
    property string lastFilePath: ""
    property int scrollDirection: 1
    property int lastPageForDir: 0

    readonly property bool inputFocused: pageInput.activeFocus || pdfSearchInput.activeFocus
    readonly property bool hasPaper: Boolean(backend.currentPaper && backend.currentPaper.papisId)
    readonly property bool hasPdf: hasPaper && Boolean(backend.currentPaper.hasPdf)
    readonly property var currentFiles: (hasPaper && backend.currentPaper.files) ? backend.currentPaper.files : []
    readonly property bool showingPdf: hasPdf && !showInfo && backend.pdfErrorCode === ""
    readonly property real dpr: (Window.window && Window.window.devicePixelRatio > 0)
        ? Window.window.devicePixelRatio
        : Math.max(1.0, Screen.devicePixelRatio)

    property real singlePageWheelAccum: 0

    // PDF text selection state (normalized page coordinates).
    property int selectionPage: -1
    property var selectionRects: []
    property string selectionText: ""
    property real selectionAnchorX: 0
    property real selectionAnchorY: 0
    property bool selectingPdfText: false
    property bool selectionMoved: false
    property bool pendingSelectionValid: false
    property int pendingSelectionPage: -1
    property real pendingSelectionX: 0
    property real pendingSelectionY: 0
    readonly property bool hasSelection: selectionText.trim() !== "" && selectionPage >= 0

    Timer {
        id: selectionDragTimer
        interval: 16
        repeat: false
        onTriggered: {
            if (root.pendingSelectionValid)
                root.applyPendingPdfSelection()
        }
    }

    signal paneActivated()
    signal toggleOutlineRequested()
    signal toastRequested(string message)

    color: root.canvasColor

    function snapPixel(val) {
        return Math.round(val * root.dpr) / root.dpr
    }

    function clampSnap(val, minVal, maxVal) {
        if (maxVal <= minVal)
            return minVal
        return Math.max(minVal, Math.min(maxVal, snapPixel(val)))
    }

    function currentFitWidth() {
        return root.singlePageMode ? singlePageFlick.fitWidth : pdfList.fitWidth
    }

    function readingStateKey() {
        const papisId = backend.currentPaper.papisId || ""
        if (papisId === "")
            return ""
        const activePath = backend.activeFilePath || ""
        const primaryPdf = backend.currentPaper.pdfPath || ""
        if (activePath !== "" && primaryPdf !== "" && activePath !== primaryPdf) {
            const folder = backend.currentPaper.docFolder || ""
            const prefix = folder !== "" ? (folder.endsWith("/") ? folder : (folder + "/")) : ""
            const rel = (prefix !== "" && activePath.startsWith(prefix))
                ? activePath.slice(prefix.length)
                : activePath
            return papisId + "|" + rel
        }
        return papisId
    }

    function persistReadingState() {
        if (root.restoringState || !root.hasPdf || backend.pdfPageCount <= 0)
            return
        const key = root.readingStateKey()
        if (key !== "")
            backend.savePaperReadingState(key, root.currentPage, root.zoom)
    }

    onResizingPaneChanged: {
        if (!resizingPane) {
            if (pdfList.visible && pdfList.width > 0 && pdfList.renderWidth !== pdfList.desiredRenderWidth) {
                pdfRenderDebounce.stop()
                pdfList.renderWidth = pdfList.desiredRenderWidth
            }
            if (singlePageFlick.visible && singlePageFlick.width > 0 && singlePageFlick.height > 0
                && singlePageFlick.renderWidth !== singlePageFlick.desiredRenderWidth) {
                singleRenderDebounce.stop()
                singlePageFlick.renderWidth = singlePageFlick.desiredRenderWidth
            }
            Qt.callLater(root.prefetchNeighbors)
        }
    }

    function currentPageLabel() {
        if (backend.pdfPageCount <= 0 || backend.pdfRevision <= 0)
            return ""
        const idx = Math.max(0, Math.min(backend.pdfPageCount - 1, root.currentPage))
        const lbl = backend.pdfPageLabel(idx)
        return lbl !== "" ? lbl : String(idx + 1)
    }

    function goToPage(pageIndex, alignBottom) {
        if (backend.pdfPageCount <= 0)
            return
        if (root.restoringState) {
            ++root.restoreToken
            root.restoringState = false
        }
        const clamped = Math.max(0, Math.min(backend.pdfPageCount - 1, pageIndex))
        root.currentPage = clamped
        if (root.singlePageMode) {
            singlePageFlick.cancelFlick()
            if (alignBottom) {
                Qt.callLater(function() {
                    const maxY = Math.max(0, singlePageFlick.contentHeight - singlePageFlick.height)
                    singlePageFlick.contentY = root.clampSnap(maxY, 0, maxY)
                })
            } else {
                singlePageFlick.contentY = 0
            }
        } else {
            pdfList.positionViewAtIndex(clamped, ListView.Beginning)
        }
    }

    function goToSearchHit(pageIndex, yRatio) {
        if (backend.pdfPageCount <= 0)
            return
        const clamped = Math.max(0, Math.min(backend.pdfPageCount - 1, pageIndex))
        const rev = backend.pdfRevision
        root.goToPage(clamped, false)
        if (yRatio === undefined || yRatio < 0)
            return
        Qt.callLater(function() {
            if (rev !== backend.pdfRevision || backend.pdfPageCount <= clamped)
                return
            if (root.singlePageMode) {
                const maxY = Math.max(0, singlePageFlick.contentHeight - singlePageFlick.height)
                if (maxY > 0) {
                    const desired = singleSheet.y + yRatio * singleSheet.height - singlePageFlick.height * 0.35
                    singlePageFlick.contentY = root.clampSnap(desired, 0, maxY)
                }
            } else {
                pdfList.positionViewAtIndex(clamped, ListView.Beginning)
                const pageH = Math.round(pdfList.pageWidth * backend.pdfPageRatio(clamped))
                const offset = yRatio * pageH - pdfList.height * 0.35
                if (offset > 0) {
                    const minY = pdfList.originY - pdfList.topMargin
                    const maxY = Math.max(minY, pdfList.originY + pdfList.contentHeight - pdfList.height + pdfList.bottomMargin)
                    pdfList.contentY = root.clampSnap(pdfList.contentY + offset, minY, maxY)
                }
            }
        })
    }

    function submitPageInput() {
        const target = backend.resolvePageInput(pageInput.text)
        if (target >= 0) {
            root.goToPage(target, false)
        } else {
            pageInput.text = root.currentPageLabel()
        }
        pageInput.focus = false
    }

    function toggleSinglePageMode() {
        backend.setSinglePageMode(!backend.singlePageMode)
        root.singlePageWheelAccum = 0
        if (root.customZoom)
            root.zoomAnchorWidth = root.currentFitWidth()
        root.clearPdfSelection()
        if (root.singlePageMode) {
            singlePageFlick.contentY = 0
        } else {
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

    function applyZoom(targetZoom) {
        const clamped = Math.max(0.5, Math.min(3.0, Math.round(targetZoom * 100) / 100))
        if (Math.abs(clamped - root.zoom) < 0.001)
            return
        const keepContinuousScroll = root.showingPdf && !root.singlePageMode && pdfList.contentHeight > 0
        const centerRatio = keepContinuousScroll
            ? (pdfList.contentY + pdfList.height * 0.5) / pdfList.contentHeight
            : 0
        if (Math.abs(clamped - 1.0) < 0.001) {
            root.customZoom = false
            root.zoomAnchorWidth = 0
        } else if (!root.customZoom) {
            root.zoomAnchorWidth = root.currentFitWidth()
            root.customZoom = true
        }
        root.zoom = clamped
        if (keepContinuousScroll) {
            Qt.callLater(function() {
                if (pdfList.contentHeight > 0) {
                    const minY = pdfList.originY - pdfList.topMargin
                    const maxY = Math.max(minY, pdfList.originY + pdfList.contentHeight - pdfList.height + pdfList.bottomMargin)
                    const desired = centerRatio * pdfList.contentHeight - pdfList.height * 0.5
                    pdfList.contentY = root.clampSnap(desired, minY, maxY)
                }
            })
        }
        root.persistReadingState()
    }

    function zoomIn() {
        applyZoom(root.zoom + 0.15)
    }

    function zoomOut() {
        applyZoom(root.zoom - 0.15)
    }

    function zoomByWheel(delta) {
        if (delta === 0)
            return
        const steps = delta / 120.0
        const factor = Math.pow(1.12, steps)
        applyZoom(root.zoom * factor)
    }

    function resetZoom() {
        pdfList.hCenterOffset = 0
        singlePageFlick.hCenterOffset = 0
        applyZoom(1.0)
    }

    function wheelScrollFlickable(flick, event, notchStep) {
        flick.cancelFlick()
        const d = WheelDelta.classify(event, notchStep, 2.2)
        const deltaY = d.y
        if (deltaY !== 0) {
            const minY = flick.originY - flick.topMargin
            const maxY = Math.max(minY, flick.originY + flick.contentHeight - flick.height + flick.bottomMargin)
            flick.contentY = root.clampSnap(flick.contentY - deltaY, minY, maxY)
        }
        const deltaX = d.x
        if (deltaX !== 0 && flick.contentWidth > flick.width) {
            const minX = flick.originX - flick.leftMargin
            const maxX = Math.max(minX, flick.originX + flick.contentWidth - flick.width + flick.rightMargin)
            flick.contentX = root.clampSnap(flick.contentX - deltaX, minX, maxX)
        }
        event.accepted = true
    }

    function clearPdfSelection() {
        selectionDragTimer.stop()
        root.pendingSelectionValid = false
        root.selectingPdfText = false
        if (root.selectionPage === -1 && root.selectionRects.length === 0 && root.selectionText === "")
            return
        root.selectionPage = -1
        root.selectionRects = []
        root.selectionText = ""
    }

    function beginPdfSelection(pageIndex, xNorm, yNorm) {
        root.paneActivated()
        selectionDragTimer.stop()
        root.pendingSelectionValid = false
        root.selectingPdfText = true
        root.selectionPage = pageIndex
        root.selectionAnchorX = xNorm
        root.selectionAnchorY = yNorm
        root.selectionMoved = false
        root.selectionRects = []
        root.selectionText = ""
    }

    function applyPendingPdfSelection() {
        if (!root.selectingPdfText || !root.pendingSelectionValid || root.pendingSelectionPage !== root.selectionPage) {
            root.pendingSelectionValid = false
            return
        }
        const pageIndex = root.pendingSelectionPage
        const xNorm = root.pendingSelectionX
        const yNorm = root.pendingSelectionY
        root.pendingSelectionValid = false
        const res = backend.pdfSelectionBetween(pageIndex, root.selectionAnchorX, root.selectionAnchorY,
                                                xNorm, yNorm)
        root.selectionText = res.text || ""
        root.selectionRects = res.rects || []
    }

    function updatePdfSelection(pageIndex, xNorm, yNorm) {
        if (!root.selectingPdfText || pageIndex !== root.selectionPage)
            return
        root.selectionMoved = true
        root.pendingSelectionPage = pageIndex
        root.pendingSelectionX = xNorm
        root.pendingSelectionY = yNorm
        root.pendingSelectionValid = true
        // Leading-edge update for responsiveness, then at most one trailing call
        // every 16 ms while the pointer keeps moving.
        if (!selectionDragTimer.running) {
            root.applyPendingPdfSelection()
            selectionDragTimer.start()
        }
    }

    function endPdfSelection() {
        if (!root.selectingPdfText)
            return
        selectionDragTimer.stop()
        if (root.pendingSelectionValid)
            root.applyPendingPdfSelection()
        root.selectingPdfText = false
        if (!root.selectionMoved || root.selectionText.trim() === "") {
            root.selectionPage = -1
            root.selectionRects = []
            root.selectionText = ""
        }
    }

    function selectPdfWordAt(pageIndex, xNorm, yNorm) {
        root.paneActivated()
        selectionDragTimer.stop()
        root.pendingSelectionValid = false
        root.selectingPdfText = false
        const res = backend.pdfWordAt(pageIndex, xNorm, yNorm)
        root.selectionPage = pageIndex
        root.selectionText = res.text || ""
        root.selectionRects = res.rects || []
        if (root.selectionText.trim() === "") {
            root.selectionPage = -1
            root.selectionRects = []
            root.selectionText = ""
        }
    }

    function copyPdfSelection() {
        if (!root.hasSelection)
            return false
        backend.copyPdfSelection(root.selectionText, root.selectionPage)
        root.toastRequested(qsTr("Copied selection with path and page"))
        return true
    }

    function prefetchNeighbors() {
        if (!root.showingPdf || root.resizingPane || backend.pdfRevision <= 0 || backend.pdfPageCount <= 1)
            return
        const rw = root.singlePageMode ? singlePageFlick.renderWidth : pdfList.renderWidth
        if (rw <= 0)
            return
        const dir = root.scrollDirection >= 0 ? 1 : -1
        const order = [root.currentPage + dir, root.currentPage + 2 * dir, root.currentPage - dir]
        for (let i = 0; i < order.length; ++i) {
            const p = order[i]
            if (p >= 0 && p < backend.pdfPageCount)
                backend.prefetchPdfPage(p, rw)
        }
    }

    function scrollBy(pixels) {
        if (root.showingPdf) {
            if (root.singlePageMode) {
                root.goToPage(root.currentPage + (pixels > 0 ? 1 : -1))
                return
            }
            const minY = pdfList.originY - pdfList.topMargin
            const maxY = Math.max(minY, pdfList.originY + pdfList.contentHeight - pdfList.height + pdfList.bottomMargin)
            pdfList.contentY = root.clampSnap(pdfList.contentY + pixels, minY, maxY)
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
            root.clearPdfSelection()
            const token = ++root.restoreToken
            root.singlePageWheelAccum = 0
            root.scrollDirection = 1
            if (backend.pdfPageCount <= 0) {
                root.restoringState = true
                root.currentPage = 0
                root.lastPageForDir = 0
                pdfList.contentY = -pdfList.topMargin
                if (!pageInput.activeFocus)
                    pageInput.text = root.currentPageLabel()
                root.restoringState = false
                return
            }

            root.restoringState = true
            pdfList.hCenterOffset = 0
            singlePageFlick.hCenterOffset = 0
            const stateKey = root.readingStateKey()
            const saved = stateKey !== "" ? backend.paperReadingState(stateKey) : ({})
            const savedPage = (saved && saved.page !== undefined)
                ? Math.max(0, Math.min(backend.pdfPageCount - 1, saved.page))
                : 0
            const savedZoom = (saved && saved.zoom !== undefined)
                ? Math.max(0.5, Math.min(3.0, saved.zoom))
                : 1.0

            if (Math.abs(savedZoom - 1.0) < 0.001) {
                root.customZoom = false
                root.zoomAnchorWidth = 0
                root.zoom = 1.0
            } else {
                root.zoomAnchorWidth = root.currentFitWidth()
                root.customZoom = true
                root.zoom = savedZoom
            }

            root.currentPage = savedPage
            root.lastPageForDir = savedPage
            if (!pageInput.activeFocus)
                pageInput.text = root.currentPageLabel()

            if (root.singlePageMode) {
                singlePageFlick.contentY = 0
                singlePageFlick.applyHorizontalCenter()
                root.restoringState = false
                Qt.callLater(root.prefetchNeighbors)
            } else {
                Qt.callLater(function() {
                    if (token !== root.restoreToken)
                        return
                    if (savedPage > 0 && pdfList.count > savedPage)
                        pdfList.positionViewAtIndex(savedPage, ListView.Beginning)
                    else
                        pdfList.contentY = -pdfList.topMargin
                    pdfList.applyHorizontalCenter()
                    root.restoringState = false
                    root.prefetchNeighbors()
                })
            }
        }
        function onSelectionChanged() {
            const newId = backend.currentPaper.papisId || ""
            const newFile = backend.activeFilePath || ""
            const paperChanged = newId !== root.lastPaperId
            const fileChanged = newFile !== root.lastFilePath
            if (!paperChanged && !fileChanged)
                return
            root.clearPdfSelection()
            if (paperChanged) {
                root.lastPaperId = newId
                infoFlick.contentY = 0
            }
            root.lastFilePath = newFile
            root.pdfSearchOpen = false
            pdfSearchInput.focus = false
            pdfSearchInput.text = ""
        }
        function onPdfSearchHitReady(pageIndex, yRatio) {
            root.goToSearchHit(pageIndex, yRatio)
        }
    }

    onCurrentPageChanged: {
        if (root.currentPage !== root.lastPageForDir) {
            root.scrollDirection = root.currentPage < root.lastPageForDir ? -1 : 1
            root.lastPageForDir = root.currentPage
        }
        if (!pageInput.activeFocus)
            pageInput.text = root.currentPageLabel()
        if (root.singlePageMode && root.selectionPage >= 0 && root.selectionPage !== root.currentPage)
            root.clearPdfSelection()
        root.persistReadingState()
        Qt.callLater(root.prefetchNeighbors)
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

                // Editable logical page control with compact prev/next buttons: ‹ [ 5 ] / 13 ›
                RowLayout {
                    visible: root.showingPdf && backend.pdfPageCount > 0
                    spacing: 3

                    Rectangle {
                        objectName: "prevPageButton"
                        Layout.preferredWidth: 22
                        Layout.preferredHeight: 24
                        radius: Math.min(4, theme.radius)
                        color: prevPageHover.hovered && root.currentPage > 0
                            ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                            : "transparent"
                        HoverHandler { id: prevPageHover }
                        Glyph {
                            anchors.centerIn: parent
                            name: "chevron-left"
                            iconSize: 13
                            color: root.mutedColor
                            opacity: root.currentPage > 0 ? 1.0 : 0.35
                        }
                        MouseArea {
                            anchors.fill: parent
                            enabled: root.currentPage > 0
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.paneActivated()
                                root.goToPage(root.currentPage - 1, false)
                            }
                        }
                    }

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
                                if (activeFocus) {
                                    root.paneActivated()
                                    selectAll()
                                } else {
                                    text = root.currentPageLabel()
                                }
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

                    Rectangle {
                        objectName: "nextPageButton"
                        Layout.preferredWidth: 22
                        Layout.preferredHeight: 24
                        radius: Math.min(4, theme.radius)
                        color: nextPageHover.hovered && root.currentPage + 1 < backend.pdfPageCount
                            ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                            : "transparent"
                        HoverHandler { id: nextPageHover }
                        Glyph {
                            anchors.centerIn: parent
                            name: "chevron-right"
                            iconSize: 13
                            color: root.mutedColor
                            opacity: root.currentPage + 1 < backend.pdfPageCount ? 1.0 : 0.35
                        }
                        MouseArea {
                            anchors.fill: parent
                            enabled: root.currentPage + 1 < backend.pdfPageCount
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.paneActivated()
                                root.goToPage(root.currentPage + 1, false)
                            }
                        }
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
                        onClicked: {
                            root.paneActivated()
                            root.toggleSinglePageMode()
                        }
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

                // Multi-file switcher pill (shown when the paper has multiple attached files)
                Rectangle {
                    id: filesBtn
                    objectName: "filesMenuButton"
                    visible: root.hasPaper && root.currentFiles.length > 1
                    Layout.preferredWidth: filesBtnRow.implicitWidth + 10
                    Layout.preferredHeight: 26
                    radius: Math.min(4, theme.radius)
                    color: filesMenu.opened || filesHover.hovered
                        ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.10)
                        : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.04)
                    border.width: 1
                    border.color: filesMenu.opened ? theme.accent : root.dividerColor
                    HoverHandler { id: filesHover }

                    RowLayout {
                        id: filesBtnRow
                        anchors.centerIn: parent
                        spacing: 4

                        Glyph {
                            name: "file-multi"
                            iconSize: 13
                            color: filesMenu.opened ? theme.accent : theme.foreground
                        }

                        Label {
                            text: String(root.currentFiles.length)
                            font.pixelSize: 11
                            font.weight: Font.Medium
                            color: filesMenu.opened ? theme.accent : root.mutedColor
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: filesMenu.opened ? filesMenu.close() : filesMenu.open()
                    }

                    Popup {
                        id: filesMenu
                        objectName: "filesMenu"
                        y: filesBtn.height + 4
                        x: filesBtn.width - width
                        margins: 6
                        width: Math.min(340, Math.max(230, root.width - 32))
                        padding: 6
                        focus: true
                        background: Rectangle {
                            color: theme.background
                            border.width: 1
                            border.color: root.dividerColor
                            radius: Math.min(6, theme.radius)
                        }

                        ColumnLayout {
                            width: parent.width
                            spacing: 2
                            LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
                            LayoutMirroring.childrenInherit: true

                            Repeater {
                                model: root.currentFiles
                                delegate: Rectangle {
                                    required property var modelData
                                    readonly property bool isActivePdf: modelData.isPdf && modelData.path === backend.activeFilePath
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 30
                                    radius: Math.min(4, theme.radius)
                                    color: isActivePdf
                                        ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.14)
                                        : (fileRowHover.hovered
                                            ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                                            : "transparent")
                                    HoverHandler { id: fileRowHover }

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 8
                                        anchors.rightMargin: 6
                                        spacing: 6

                                        Rectangle {
                                            Layout.preferredWidth: extBadgeLabel.implicitWidth + 8
                                            Layout.preferredHeight: 16
                                            radius: Math.min(3, theme.radius)
                                            color: modelData.isPdf
                                                ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16)
                                                : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.09)

                                            Label {
                                                id: extBadgeLabel
                                                anchors.centerIn: parent
                                                text: (modelData.ext || "file").toUpperCase()
                                                font.pixelSize: 9
                                                font.weight: Font.DemiBold
                                                color: modelData.isPdf ? theme.accent : root.mutedColor
                                            }
                                        }

                                        Label {
                                            Layout.fillWidth: true
                                            text: modelData.name || ""
                                            font.pixelSize: 12
                                            font.weight: isActivePdf ? Font.Medium : Font.Normal
                                            color: isActivePdf ? theme.accent : theme.foreground
                                            elide: Text.ElideMiddle
                                        }

                                        Rectangle {
                                            Layout.preferredWidth: 22
                                            Layout.preferredHeight: 22
                                            radius: Math.min(3, theme.radius)
                                            color: fileExtHover.hovered
                                                ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12)
                                                : "transparent"
                                            HoverHandler { id: fileExtHover }
                                            Glyph {
                                                anchors.centerIn: parent
                                                name: "external"
                                                iconSize: 12
                                                color: root.mutedColor
                                            }
                                            MouseArea {
                                                anchors.fill: parent
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: function(mouse) {
                                                    mouse.accepted = true
                                                    backend.openExternalFile(modelData.path)
                                                    filesMenu.close()
                                                }
                                            }
                                        }
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        anchors.rightMargin: 28
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (modelData.isPdf)
                                                root.showInfo = false
                                            backend.selectPaperFile(modelData.path)
                                            filesMenu.close()
                                        }
                                    }
                                }
                            }
                        }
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
                        margins: 6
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
                cacheBuffer: 900
                model: backend.pdfPageCount
                contentWidth: Math.max(width, pageWidth + 32)
                ScrollBar.vertical: SlimScrollBar {}

                onContentYChanged: {
                    if (!visible || count === 0 || root.restoringState)
                        return
                    const idx = indexAt(contentX + width / 2, contentY + height * 0.25)
                    if (idx >= 0 && idx !== root.currentPage)
                        root.currentPage = idx
                }

                property real hCenterOffset: 0
                property bool adjustingContentX: false

                function applyHorizontalCenter() {
                    if (width <= 0 || contentWidth <= 0)
                        return
                    const minX = originX
                    const maxX = Math.max(minX, originX + contentWidth - width)
                    const centered = originX + (contentWidth - width) / 2
                    adjustingContentX = true
                    contentX = root.clampSnap(centered + hCenterOffset, minX, maxX)
                    adjustingContentX = false
                }

                onContentXChanged: {
                    if (!adjustingContentX && width > 0) {
                        if (contentWidth > width)
                            hCenterOffset = contentX - (originX + (contentWidth - width) / 2)
                        else
                            hCenterOffset = 0
                    }
                }

                onMovementEnded: {
                    contentY = root.snapPixel(contentY)
                    contentX = root.snapPixel(contentX)
                }

                // In wide/fullscreen windows, cap auto-fit width to a comfortable reading
                // proportion so side margins remain stable when resizing the PDF pane.
                readonly property real availW: Math.max(240, width - 32)
                readonly property real comfortMaxW: height > 0
                    ? Math.max(760, Math.round((height - 28) / Math.max(0.2, backend.pdfDefaultPageRatio) * 1.15))
                    : availW
                readonly property real fitWidth: Math.min(availW, comfortMaxW)
                readonly property int pageWidth: {
                    if (!root.customZoom)
                        return Math.max(240, Math.round(fitWidth))
                    const anchor = root.zoomAnchorWidth > 0 ? root.zoomAnchorWidth : fitWidth
                    const target = Math.max(200, Math.round(anchor * root.zoom))
                    return root.zoom <= 1.0 ? Math.min(target, Math.round(availW)) : target
                }
                readonly property int desiredRenderWidth: Math.max(200, Math.round(pageWidth * root.dpr))
                property int renderWidth: 0

                onVisibleChanged: {
                    if (visible && width > 0 && renderWidth !== desiredRenderWidth) {
                        pdfRenderDebounce.stop()
                        renderWidth = desiredRenderWidth
                    }
                    if (visible)
                        applyHorizontalCenter()
                }
                onWidthChanged: {
                    if (visible && width > 0 && renderWidth === 0)
                        renderWidth = desiredRenderWidth
                    applyHorizontalCenter()
                }
                onContentWidthChanged: applyHorizontalCenter()
                onDesiredRenderWidthChanged: {
                    if (!visible || width <= 0)
                        return
                    if (renderWidth === 0) {
                        renderWidth = desiredRenderWidth
                    } else if (desiredRenderWidth !== renderWidth) {
                        if (root.resizingPane)
                            pdfRenderDebounce.stop()
                        else
                            pdfRenderDebounce.restart()
                    }
                }
                onRenderWidthChanged: {
                    if (visible)
                        Qt.callLater(root.prefetchNeighbors)
                }

                Timer {
                    id: pdfRenderDebounce
                    interval: 160
                    onTriggered: {
                        if (pdfList.visible && !root.resizingPane)
                            pdfList.renderWidth = pdfList.desiredRenderWidth
                    }
                }

                delegate: Item {
                    id: pageDelegate
                    required property int index

                    readonly property real ratio: (backend.pdfRevision > 0 && index >= 0 && index < backend.pdfPageCount)
                        ? backend.pdfPageRatio(index)
                        : backend.pdfDefaultPageRatio
                    readonly property int sheetWidth: pdfList.pageWidth
                    readonly property int sheetHeight: Math.round(sheetWidth * ratio)

                    width: Math.max(pdfList.width, sheetWidth + 32)
                    height: sheetHeight

                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.LeftButton
                        onPressed: function(mouse) {
                            root.paneActivated()
                            mouse.accepted = false
                        }
                    }

                    PdfPageSheet {
                        x: Math.round((parent.width - width) / 2)
                        width: pageDelegate.sheetWidth
                        height: pageDelegate.sheetHeight
                        pdfRevision: backend.pdfRevision
                        pageIndex: pageDelegate.index
                        renderWidth: pdfList.renderWidth
                        renderActive: pdfList.visible
                        dividerColor: root.dividerColor
                        loadingLabel: String(pageDelegate.index + 1)
                        selectionRects: root.selectionPage === pageDelegate.index ? root.selectionRects : []
                        onSelectionPressed: function(xNorm, yNorm) {
                            root.beginPdfSelection(pageDelegate.index, xNorm, yNorm)
                        }
                        onSelectionDragged: function(xNorm, yNorm) {
                            root.updatePdfSelection(pageDelegate.index, xNorm, yNorm)
                        }
                        onSelectionReleased: root.endPdfSelection()
                        onSelectionDoubleClicked: function(xNorm, yNorm) {
                            root.selectPdfWordAt(pageDelegate.index, xNorm, yNorm)
                        }
                    }
                }
            }

            // Reliable wheel & Ctrl+wheel overlay for continuous PDF view (bypasses Flickable/WheelHandler quirks on Wayland)
            MouseArea {
                anchors.fill: pdfList
                visible: pdfList.visible
                acceptedButtons: Qt.NoButton
                hoverEnabled: false
                z: 5
                onWheel: function(wheel) {
                    if (wheel.modifiers & Qt.ControlModifier) {
                        root.zoomByWheel(WheelDelta.classify(wheel, 120, 2.2).y)
                        wheel.accepted = true
                        return
                    }
                    root.wheelScrollFlickable(pdfList, wheel, Math.max(240, Math.round(pdfList.height * 0.30)))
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

                property real hCenterOffset: 0
                property bool adjustingContentX: false

                function applyHorizontalCenter() {
                    if (width <= 0 || contentWidth <= 0)
                        return
                    const minX = originX
                    const maxX = Math.max(minX, originX + contentWidth - width)
                    const centered = originX + (contentWidth - width) / 2
                    adjustingContentX = true
                    contentX = root.clampSnap(centered + hCenterOffset, minX, maxX)
                    adjustingContentX = false
                }

                onContentXChanged: {
                    if (!adjustingContentX && width > 0) {
                        if (contentWidth > width)
                            hCenterOffset = contentX - (originX + (contentWidth - width) / 2)
                        else
                            hCenterOffset = 0
                    }
                }

                onMovementEnded: {
                    contentY = root.snapPixel(contentY)
                    contentX = root.snapPixel(contentX)
                }

                readonly property real pageRatio: (backend.pdfRevision > 0 && root.currentPage >= 0 && root.currentPage < backend.pdfPageCount)
                    ? backend.pdfPageRatio(root.currentPage)
                    : backend.pdfDefaultPageRatio
                readonly property real availW: Math.max(220, width - 28)
                readonly property real fitWidthByH: Math.max(220, (height - 28) / Math.max(0.2, pageRatio))
                readonly property real fitWidth: Math.min(availW, fitWidthByH)
                readonly property int sheetWidth: {
                    if (!root.customZoom)
                        return Math.max(200, Math.round(fitWidth))
                    const anchor = root.zoomAnchorWidth > 0 ? root.zoomAnchorWidth : fitWidth
                    const target = Math.max(200, Math.round(anchor * root.zoom))
                    return root.zoom <= 1.0 ? Math.min(target, Math.round(availW)) : target
                }
                readonly property int sheetHeight: Math.round(sheetWidth * pageRatio)
                readonly property int desiredRenderWidth: Math.max(200, Math.round(sheetWidth * root.dpr))
                property int renderWidth: 0

                onVisibleChanged: {
                    if (visible && width > 0 && height > 0 && renderWidth !== desiredRenderWidth) {
                        singleRenderDebounce.stop()
                        renderWidth = desiredRenderWidth
                    }
                    if (visible)
                        applyHorizontalCenter()
                }
                onWidthChanged: {
                    if (visible && width > 0 && height > 0 && renderWidth === 0)
                        renderWidth = desiredRenderWidth
                    applyHorizontalCenter()
                }
                onContentWidthChanged: applyHorizontalCenter()
                onHeightChanged: {
                    if (visible && width > 0 && height > 0 && renderWidth === 0)
                        renderWidth = desiredRenderWidth
                }
                onDesiredRenderWidthChanged: {
                    if (!visible || width <= 0 || height <= 0)
                        return
                    if (renderWidth === 0) {
                        renderWidth = desiredRenderWidth
                    } else if (desiredRenderWidth !== renderWidth) {
                        if (root.resizingPane)
                            singleRenderDebounce.stop()
                        else
                            singleRenderDebounce.restart()
                    }
                }
                onRenderWidthChanged: {
                    if (visible)
                        Qt.callLater(root.prefetchNeighbors)
                }

                Timer {
                    id: singleRenderDebounce
                    interval: 160
                    onTriggered: {
                        if (singlePageFlick.visible && !root.resizingPane)
                            singlePageFlick.renderWidth = singlePageFlick.desiredRenderWidth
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

                PdfPageSheet {
                    id: singleSheet
                    objectName: "singlePdfSheet"
                    x: Math.max(14, Math.round((singlePageFlick.contentWidth - width) / 2))
                    y: Math.max(14, Math.round((singlePageFlick.contentHeight - height) / 2))
                    width: singlePageFlick.sheetWidth
                    height: singlePageFlick.sheetHeight
                    pdfRevision: backend.pdfRevision
                    pageIndex: root.currentPage
                    renderWidth: singlePageFlick.renderWidth
                    renderActive: singlePageFlick.visible
                    dividerColor: root.dividerColor
                    loadingLabel: root.currentPageLabel()
                    selectionRects: root.selectionPage === root.currentPage ? root.selectionRects : []
                    onSelectionPressed: function(xNorm, yNorm) {
                        root.beginPdfSelection(root.currentPage, xNorm, yNorm)
                    }
                    onSelectionDragged: function(xNorm, yNorm) {
                        root.updatePdfSelection(root.currentPage, xNorm, yNorm)
                    }
                    onSelectionReleased: root.endPdfSelection()
                    onSelectionDoubleClicked: function(xNorm, yNorm) {
                        root.selectPdfWordAt(root.currentPage, xNorm, yNorm)
                    }
                }
            }

            Timer {
                id: singlePageFlipCooldown
                interval: 120
            }

            // Reliable wheel & Ctrl+wheel overlay for single-page view:
            // every discrete mouse wheel click flips immediately; touchpad uses smooth threshold + cooldown.
            MouseArea {
                objectName: "singlePdfWheelArea"
                anchors.fill: singlePageFlick
                visible: singlePageFlick.visible
                acceptedButtons: Qt.NoButton
                hoverEnabled: false
                z: 5
                onWheel: function(wheel) {
                    const notchStep = Math.max(220, Math.round(singlePageFlick.height * 0.28))
                    if (wheel.modifiers & Qt.ControlModifier) {
                        root.zoomByWheel(WheelDelta.classify(wheel, 120, 2.2).y)
                        wheel.accepted = true
                        return
                    }
                    const d = WheelDelta.classify(wheel, notchStep, 2.2)
                    const dy = d.y
                    if (dy === 0) {
                        wheel.accepted = true
                        return
                    }
                    const maxY = Math.max(0, singlePageFlick.contentHeight - singlePageFlick.height)
                    const fitsVertically = maxY <= 2
                    const atBottom = singlePageFlick.contentY >= maxY - 2
                    const atTop = singlePageFlick.contentY <= 2

                    if (fitsVertically || (dy < 0 && atBottom) || (dy > 0 && atTop)) {
                        if (d.discreteY) {
                            root.singlePageWheelAccum = 0
                            if (dy < 0 && root.currentPage + 1 < backend.pdfPageCount)
                                root.goToPage(root.currentPage + 1, false)
                            else if (dy > 0 && root.currentPage > 0)
                                root.goToPage(root.currentPage - 1, !fitsVertically)
                        } else if (!singlePageFlipCooldown.running) {
                            root.singlePageWheelAccum += dy
                            if (Math.abs(root.singlePageWheelAccum) >= Math.max(48, notchStep * 0.25)) {
                                const dir = root.singlePageWheelAccum < 0 ? 1 : -1
                                root.singlePageWheelAccum = 0
                                singlePageFlipCooldown.restart()
                                if (dir > 0 && root.currentPage + 1 < backend.pdfPageCount)
                                    root.goToPage(root.currentPage + 1, false)
                                else if (dir < 0 && root.currentPage > 0)
                                    root.goToPage(root.currentPage - 1, !fitsVertically)
                            }
                        }
                        wheel.accepted = true
                        return
                    }
                    root.singlePageWheelAccum = 0
                    root.wheelScrollFlickable(singlePageFlick, wheel, notchStep)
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
                        Keys.onEscapePressed: {
                            if (backend.pdfSearchCount > 0) {
                                pdfSearchInput.focus = false
                                root.paneActivated()
                            } else {
                                root.closePdfSearch()
                            }
                        }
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
                ScrollBar.vertical: SlimScrollBar {}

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
                        objectName: "detailsAuthorsLabel"
                        Layout.fillWidth: true
                        readonly property string formattedAuthors: backend.currentPaper
                            ? backend.formatCurrentAuthors(translator.language)
                            : ""
                        visible: formattedAuthors !== ""
                        text: formattedAuthors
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
                            Layout.alignment: Qt.AlignTop
                            topPadding: 3
                            text: "DOI"
                            font.pixelSize: 12
                            color: root.mutedColor
                        }
                        Item {
                            visible: Boolean(backend.currentPaper.doi)
                            Layout.fillWidth: true
                            Layout.preferredHeight: Math.max(doiText.implicitHeight, 22)

                            Label {
                                id: doiText
                                anchors.left: parent.left
                                anchors.top: parent.top
                                width: Math.min(doiMetrics.advanceWidth + 2, Math.max(80, parent.width - 26))
                                topPadding: 3
                                text: backend.currentPaper.doi || ""
                                font.pixelSize: 12
                                color: theme.accent
                                wrapMode: Text.WrapAnywhere
                            }

                            TextMetrics {
                                id: doiMetrics
                                font: doiText.font
                                text: doiText.text
                            }

                            Rectangle {
                                objectName: "copyDoiButton"
                                anchors.left: doiText.right
                                anchors.leftMargin: 4
                                anchors.top: parent.top
                                width: 22
                                height: 22
                                radius: Math.min(4, theme.radius)
                                color: copyDoiHover.hovered
                                    ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                                    : "transparent"
                                HoverHandler { id: copyDoiHover }

                                Glyph {
                                    anchors.centerIn: parent
                                    name: "copy"
                                    iconSize: 13
                                    color: copyDoiHover.hovered ? theme.foreground : root.mutedColor
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        backend.copyToClipboard(backend.currentPaper.doi)
                                        root.toastRequested(qsTr("Copied DOI"))
                                    }
                                }
                            }
                        }

                        Label {
                            visible: Boolean(backend.currentPaper.ref)
                            Layout.alignment: Qt.AlignTop
                            topPadding: 3
                            text: qsTr("Citekey")
                            font.pixelSize: 12
                            color: root.mutedColor
                        }
                        Item {
                            visible: Boolean(backend.currentPaper.ref)
                            Layout.fillWidth: true
                            Layout.preferredHeight: Math.max(refText.implicitHeight, 22)

                            Label {
                                id: refText
                                anchors.left: parent.left
                                anchors.top: parent.top
                                width: Math.min(refMetrics.advanceWidth + 2, Math.max(80, parent.width - 26))
                                topPadding: 3
                                text: backend.currentPaper.ref || ""
                                font.pixelSize: 12
                                color: theme.foreground
                                wrapMode: Text.WrapAnywhere
                            }

                            TextMetrics {
                                id: refMetrics
                                font: refText.font
                                text: refText.text
                            }

                            Rectangle {
                                objectName: "copyCitekeyButton"
                                anchors.left: refText.right
                                anchors.leftMargin: 4
                                anchors.top: parent.top
                                width: 22
                                height: 22
                                radius: Math.min(4, theme.radius)
                                color: copyRefHover.hovered
                                    ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                                    : "transparent"
                                HoverHandler { id: copyRefHover }

                                Glyph {
                                    anchors.centerIn: parent
                                    name: "copy"
                                    iconSize: 13
                                    color: copyRefHover.hovered ? theme.foreground : root.mutedColor
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        backend.copyToClipboard(backend.currentPaper.ref)
                                        root.toastRequested(qsTr("Copied citekey"))
                                    }
                                }
                            }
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
                        visible: root.currentFiles.length > 0
                        spacing: 6

                        Label {
                            text: qsTr("Files")
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            color: root.mutedColor
                        }

                        Repeater {
                            model: root.currentFiles
                            delegate: Rectangle {
                                required property var modelData
                                readonly property bool isActivePdf: modelData.isPdf && modelData.path === backend.activeFilePath
                                Layout.fillWidth: true
                                Layout.preferredHeight: 32
                                radius: Math.min(4, theme.radius)
                                color: isActivePdf
                                    ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.12)
                                    : (infoFileHover.hovered
                                        ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.07)
                                        : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.035))
                                border.width: 1
                                border.color: isActivePdf
                                    ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.35)
                                    : root.dividerColor
                                HoverHandler { id: infoFileHover }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 6
                                    spacing: 8

                                    Rectangle {
                                        Layout.preferredWidth: infoExtLabel.implicitWidth + 8
                                        Layout.preferredHeight: 16
                                        radius: Math.min(3, theme.radius)
                                        color: modelData.isPdf
                                            ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16)
                                            : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.09)

                                        Label {
                                            id: infoExtLabel
                                            anchors.centerIn: parent
                                            text: (modelData.ext || "file").toUpperCase()
                                            font.pixelSize: 9
                                            font.weight: Font.DemiBold
                                            color: modelData.isPdf ? theme.accent : root.mutedColor
                                        }
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: modelData.name || ""
                                        font.pixelSize: 12
                                        font.weight: isActivePdf ? Font.Medium : Font.Normal
                                        color: isActivePdf ? theme.accent : theme.foreground
                                        elide: Text.ElideMiddle
                                    }

                                    Rectangle {
                                        Layout.preferredWidth: 22
                                        Layout.preferredHeight: 22
                                        radius: Math.min(3, theme.radius)
                                        color: infoExtHover.hovered
                                            ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12)
                                            : "transparent"
                                        HoverHandler { id: infoExtHover }
                                        Glyph {
                                            anchors.centerIn: parent
                                            name: "external"
                                            iconSize: 12
                                            color: root.mutedColor
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: function(mouse) {
                                                mouse.accepted = true
                                                backend.openExternalFile(modelData.path)
                                            }
                                        }
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    anchors.rightMargin: 28
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (modelData.isPdf)
                                            root.showInfo = false
                                        backend.selectPaperFile(modelData.path)
                                    }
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

            WheelScrollArea {
                target: infoFlick
                visible: infoFlick.visible
                pixelMultiplier: 2.2
                notchStep: 200
                allowHorizontal: true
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
