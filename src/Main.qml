import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1280
    height: 800
    minimumWidth: 760
    minimumHeight: 480
    visible: true
    title: "Omapis"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft

    readonly property color sidebarColor: Qt.tint(
        theme.background,
        Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.03 : 0.035)
    )
    readonly property color pdfCanvasColor: Qt.tint(
        theme.background,
        theme.light ? Qt.rgba(0, 0, 0, 0.045) : Qt.rgba(0, 0, 0, 0.25)
    )
    readonly property color dividerColor: Qt.rgba(
        theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.12 : 0.11
    )
    readonly property color mutedColor: Qt.rgba(
        theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.58 : 0.56
    )

    // Active pane for keyboard navigation: 0 = Collections, 1 = Papers, 2 = PDF.
    property int activePane: 1
    // Group A (1 + 2): Collection tree + Paper list
    property bool showTree: true
    // Group B (3 + 4): PDF Outline (default hidden, remembered when Group B toggles) + PDF Preview
    property bool showPreview: true
    onShowPreviewChanged: {
        if (!showPreview)
            backend.releasePdfCache()
    }
    property bool showOutline: false
    property bool resizingPane: false
    property string toastMessage: ""

    readonly property bool typing: docListPane.searchFocused || pdfPane.inputFocused || help.opened

    function showToast(message) {
        toastMessage = message
        toastTimer.restart()
    }

    function stepPane(delta) {
        let panes = []
        if (showTree) panes.push(0)
        panes.push(1)
        if (showPreview) panes.push(2)
        let idx = panes.indexOf(activePane)
        if (idx < 0) idx = 0
        activePane = panes[(idx + delta + panes.length) % panes.length]
    }

    Timer {
        id: toastTimer
        interval: 1800
        onTriggered: win.toastMessage = ""
    }

    // Keyboard shortcuts (single-key bindings stay off while any text field or help popup is open).
    Shortcut { sequence: "?"; enabled: !docListPane.searchFocused && !pdfPane.inputFocused; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "F1"; enabled: !docListPane.searchFocused && !pdfPane.inputFocused; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: !win.typing; onActivated: Qt.quit() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: Qt.quit() }
    Shortcut { sequence: "/"; enabled: !win.typing; onActivated: docListPane.focusSearch() }
    Shortcut { sequence: "Ctrl+F"; enabled: !help.opened; onActivated: docListPane.focusSearch() }
    Shortcut { sequence: "Ctrl+Shift+F"; enabled: !help.opened && win.showPreview && pdfPane.showingPdf; onActivated: pdfPane.openPdfSearch() }
    Shortcut { sequence: "F"; enabled: !win.typing && win.showPreview && pdfPane.showingPdf; onActivated: pdfPane.openPdfSearch() }
    Shortcut { sequence: "N"; enabled: !win.typing && win.showPreview && pdfPane.showingPdf && backend.pdfSearchCount > 0; onActivated: backend.nextPdfSearchHit() }
    Shortcut { sequence: "Shift+N"; enabled: !win.typing && win.showPreview && pdfPane.showingPdf && backend.pdfSearchCount > 0; onActivated: backend.prevPdfSearchHit() }
    Shortcut { sequence: "Ctrl+C"; enabled: !win.typing && win.showPreview && pdfPane.showingPdf && pdfPane.hasSelection; onActivated: pdfPane.copyPdfSelection() }
    Shortcut { sequence: "R"; enabled: !win.typing; onActivated: { backend.reload(); win.showToast(qsTr("Reloaded")) } }
    Shortcut { sequence: "S"; enabled: !win.typing; onActivated: backend.setIncludeSubfolders(!backend.includeSubfolders) }
    Shortcut { sequence: "P"; enabled: !win.typing; onActivated: backend.toggleCurrentPin() }
    Shortcut { sequence: "T"; enabled: !win.typing && win.showPreview && pdfPane.hasPdf; onActivated: win.showOutline = !win.showOutline }
    Shortcut { sequence: "V"; enabled: !win.typing && win.showPreview && pdfPane.showingPdf; onActivated: pdfPane.toggleSinglePageMode() }
    Shortcut { sequence: "["; enabled: !win.typing; onActivated: win.showTree = !win.showTree }
    Shortcut { sequence: "]"; enabled: !win.typing; onActivated: win.showPreview = !win.showPreview }
    Shortcut { sequence: "I"; enabled: !win.typing && pdfPane.hasPdf; onActivated: pdfPane.showInfo = !pdfPane.showInfo }
    Shortcut { sequence: "O"; enabled: !win.typing && pdfPane.hasPdf; onActivated: backend.openExternalPdf() }
    Shortcut { sequence: "Return"; enabled: !win.typing && pdfPane.hasPdf; onActivated: backend.openExternalPdf() }
    Shortcut { sequence: "+"; enabled: !win.typing && pdfPane.showingPdf; onActivated: pdfPane.zoomIn() }
    Shortcut { sequence: "="; enabled: !win.typing && pdfPane.showingPdf; onActivated: pdfPane.zoomIn() }
    Shortcut { sequence: "-"; enabled: !win.typing && pdfPane.showingPdf; onActivated: pdfPane.zoomOut() }
    Shortcut { sequence: "0"; enabled: !win.typing && pdfPane.showingPdf; onActivated: pdfPane.resetZoom() }

    Shortcut { sequence: "Tab"; enabled: !win.typing; onActivated: win.stepPane(1) }
    Shortcut { sequence: "Backtab"; enabled: !win.typing; onActivated: win.stepPane(-1) }

    Shortcut {
        sequence: "Down"
        enabled: !win.typing
        onActivated: {
            if (win.activePane === 0) treePane.moveSelection(1)
            else if (win.activePane === 1) docListPane.moveSelection(1)
            else pdfPane.scrollBy(120)
        }
    }
    Shortcut {
        sequence: "J"
        enabled: !win.typing
        onActivated: {
            if (win.activePane === 0) treePane.moveSelection(1)
            else if (win.activePane === 1) docListPane.moveSelection(1)
            else pdfPane.scrollBy(120)
        }
    }
    Shortcut {
        sequence: "Up"
        enabled: !win.typing
        onActivated: {
            if (win.activePane === 0) treePane.moveSelection(-1)
            else if (win.activePane === 1) docListPane.moveSelection(-1)
            else pdfPane.scrollBy(-120)
        }
    }
    Shortcut {
        sequence: "K"
        enabled: !win.typing
        onActivated: {
            if (win.activePane === 0) treePane.moveSelection(-1)
            else if (win.activePane === 1) docListPane.moveSelection(-1)
            else pdfPane.scrollBy(-120)
        }
    }
    Shortcut {
        sequence: "Right"
        enabled: !win.typing
        onActivated: {
            if (win.activePane === 0) treePane.expandCurrent()
            else win.stepPane(1)
        }
    }
    Shortcut {
        sequence: "L"
        enabled: !win.typing
        onActivated: {
            if (win.activePane === 0) treePane.expandCurrent()
            else win.stepPane(1)
        }
    }
    Shortcut {
        sequence: "Left"
        enabled: !win.typing
        onActivated: {
            if (win.activePane === 0) treePane.collapseCurrent()
            else win.stepPane(-1)
        }
    }
    Shortcut {
        sequence: "H"
        enabled: !win.typing
        onActivated: {
            if (win.activePane === 0) treePane.collapseCurrent()
            else win.stepPane(-1)
        }
    }
    Shortcut { sequence: "Space"; enabled: !win.typing && win.showPreview; onActivated: pdfPane.scrollPage(1) }
    Shortcut { sequence: "Shift+Space"; enabled: !win.typing && win.showPreview; onActivated: pdfPane.scrollPage(-1) }
    Shortcut { sequence: "PgDown"; enabled: !win.typing && win.showPreview; onActivated: pdfPane.scrollPage(1) }
    Shortcut { sequence: "PgUp"; enabled: !win.typing && win.showPreview; onActivated: pdfPane.scrollPage(-1) }
    Shortcut {
        sequence: "Escape"
        enabled: !docListPane.searchFocused && !pdfPane.inputFocused && !help.opened && (pdfPane.pdfSearchOpen || pdfPane.showInfo || pdfPane.hasSelection)
        onActivated: {
            if (pdfPane.pdfSearchOpen) pdfPane.closePdfSearch()
            else if (pdfPane.showInfo) pdfPane.showInfo = false
            else if (pdfPane.hasSelection) pdfPane.clearPdfSelection()
        }
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        SplitView {
            anchors.fill: parent
            orientation: Qt.Horizontal

            handle: Rectangle {
                implicitWidth: 1
                color: SplitHandle.hovered || SplitHandle.pressed ? theme.accent : win.dividerColor
                property bool handlePressed: SplitHandle.pressed
                onHandlePressedChanged: win.resizingPane = handlePressed
            }

            // Pane 1: Collection tree (Group A left)
            TreePane {
                id: treePane
                visible: win.showTree
                SplitView.preferredWidth: 225
                SplitView.minimumWidth: 175
                SplitView.maximumWidth: 360
                active: win.activePane === 0
                surfaceColor: win.sidebarColor
                dividerColor: win.dividerColor
                mutedColor: win.mutedColor
                onPaneActivated: win.activePane = 0
                onCollapseRequested: win.showTree = false
            }

            // Pane 2: Paper list (Group A right)
            DocListPane {
                id: docListPane
                SplitView.preferredWidth: 390
                SplitView.minimumWidth: 260
                SplitView.fillWidth: !win.showPreview
                active: win.activePane === 1
                treeCollapsed: !win.showTree
                dividerColor: win.dividerColor
                mutedColor: win.mutedColor
                onPaneActivated: win.activePane = 1
                onExpandTreeRequested: win.showTree = true
            }

            // Pane 3: PDF Outline / TOC (Group B left; hidden by default, remembered when Group B toggles)
            OutlinePane {
                id: outlinePane
                visible: win.showPreview && win.showOutline && pdfPane.hasPdf
                SplitView.preferredWidth: 210
                SplitView.minimumWidth: 160
                SplitView.maximumWidth: 340
                surfaceColor: win.sidebarColor
                dividerColor: win.dividerColor
                mutedColor: win.mutedColor
                currentPage: pdfPane.currentPage
                onCollapseRequested: win.showOutline = false
                onPageSelected: function(idx) {
                    pdfPane.showInfo = false
                    pdfPane.goToPage(idx)
                }
            }

            // Pane 4: PDF Preview / Metadata details (Group B right)
            PdfPane {
                id: pdfPane
                visible: win.showPreview
                SplitView.fillWidth: true
                SplitView.minimumWidth: 300
                active: win.activePane === 2
                outlineVisible: outlinePane.visible
                resizingPane: win.resizingPane
                canvasColor: win.pdfCanvasColor
                dividerColor: win.dividerColor
                mutedColor: win.mutedColor
                onPaneActivated: win.activePane = 2
                onToggleOutlineRequested: win.showOutline = !win.showOutline
                onToastRequested: function(msg) { win.showToast(msg) }
            }
        }

        // Brief toast pill
        Rectangle {
            visible: win.toastMessage !== ""
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 18
            width: toastLabel.implicitWidth + 24
            height: 30
            radius: Math.min(6, theme.radius)
            color: theme.accent

            Label {
                id: toastLabel
                anchors.centerIn: parent
                text: win.toastMessage
                font.pixelSize: 12
                font.weight: Font.Medium
                color: theme.accentForeground
            }
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 7
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: "j / k", action: qsTr("Move selection or scroll PDF") },
                    { keys: "h / l", action: qsTr("Switch pane or fold collection") },
                    { keys: "/", action: qsTr("Search papers") },
                    { keys: "f", action: qsTr("Find in PDF") },
                    { keys: "n / N", action: qsTr("Next / previous PDF match") },
                    { keys: "drag / Ctrl+C", action: qsTr("Select PDF text and copy with path + page") },
                    { keys: "p", action: qsTr("Pin or unpin paper") },
                    { keys: "s", action: qsTr("Toggle subfolders") },
                    { keys: "t", action: qsTr("Toggle PDF outline") },
                    { keys: "v", action: qsTr("Toggle single-page view") },
                    { keys: "o / ↵", action: qsTr("Open PDF externally") },
                    { keys: "i", action: qsTr("Toggle paper details") },
                    { keys: "+ / - / 0", action: qsTr("Zoom PDF") },
                    { keys: "[ / ]", action: qsTr("Hide or show side panes") },
                    { keys: "r", action: qsTr("Reload library") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 20

                    Label {
                        Layout.preferredWidth: 80
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                        font.pixelSize: 12
                    }
                    Label {
                        text: modelData.action
                        font.pixelSize: 12
                    }
                }
            }
        }
    }
}
