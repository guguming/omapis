import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: root

    required property bool active
    required property bool treeCollapsed
    required property color dividerColor
    required property color mutedColor

    readonly property bool searchFocused: searchField.activeFocus
    // Harmonious, low-glare brick red for file attachment glyphs in both light and dark modes.
    readonly property color fileGlyphColor: theme.light ? "#C45B5B" : "#D67A7A"

    signal paneActivated()
    signal expandTreeRequested()

    color: theme.background

    function focusSearch() {
        searchField.forceActiveFocus()
        searchField.selectAll()
    }

    function clearOrBlurSearch() {
        if (searchField.text !== "") {
            searchField.text = ""
            backend.setSearchQuery("")
        } else {
            searchField.focus = false
        }
    }

    function moveSelection(delta) {
        if (paperList.count === 0)
            return
        const cur = backend.currentPaperIndex
        const next = cur < 0
            ? (delta >= 0 ? 0 : paperList.count - 1)
            : Math.max(0, Math.min(paperList.count - 1, cur + delta))
        backend.selectPaper(next)
        paperList.positionViewAtIndex(next, ListView.Contain)
    }

    function cycleSort() {
        if (backend.sortBy === "year")
            backend.setSortBy("title")
        else if (backend.sortBy === "title")
            backend.setSortBy("added")
        else
            backend.setSortBy("year")
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Compact search, sort field, sort direction arrow, and item count bar
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: 38

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: root.treeCollapsed ? 8 : 10
                anchors.rightMargin: 8
                spacing: 5

                // Expand left sidebar button appears here when TreePane is collapsed
                Rectangle {
                    objectName: "expandTreeButton"
                    visible: root.treeCollapsed
                    Layout.preferredWidth: 26
                    Layout.preferredHeight: 26
                    radius: Math.min(4, theme.radius)
                    color: expandHover.hovered
                        ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                        : "transparent"

                    HoverHandler { id: expandHover }

                    Glyph {
                        anchors.centerIn: parent
                        name: "sidebar-left"
                        iconSize: 15
                        color: root.mutedColor
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.expandTreeRequested()
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 26
                    radius: Math.min(4, theme.radius)
                    color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b,
                                   searchField.activeFocus ? 0.08 : 0.04)
                    border.width: 1
                    border.color: searchField.activeFocus ? theme.accent : root.dividerColor

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 6
                        spacing: 4

                        TextInput {
                            id: searchField
                            objectName: "searchField"
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignVCenter
                            font.pixelSize: 12
                            color: theme.foreground
                            selectionColor: theme.accent
                            selectedTextColor: theme.accentForeground
                            clip: true
                            text: backend.searchQuery
                            onTextEdited: backend.setSearchQuery(text)
                            Keys.onEscapePressed: root.clearOrBlurSearch()
                            Keys.onReturnPressed: {
                                searchField.focus = false
                                root.paneActivated()
                            }
                            Keys.onDownPressed: {
                                searchField.focus = false
                                root.paneActivated()
                                root.moveSelection(1)
                            }

                            Label {
                                anchors.fill: parent
                                verticalAlignment: Text.AlignVCenter
                                visible: searchField.text === ""
                                text: qsTr("Search papers…")
                                font.pixelSize: 12
                                color: root.mutedColor
                                elide: Text.ElideRight
                            }
                        }

                        Label {
                            visible: searchField.text !== ""
                            text: "×"
                            font.pixelSize: 14
                            color: root.mutedColor
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    searchField.text = ""
                                    backend.setSearchQuery("")
                                }
                            }
                        }
                    }
                }

                // Sort field + ascending/descending arrow pill
                Rectangle {
                    Layout.preferredWidth: sortRow.implicitWidth + 4
                    Layout.preferredHeight: 26
                    radius: Math.min(4, theme.radius)
                    color: "transparent"
                    border.width: 1
                    border.color: root.dividerColor

                    RowLayout {
                        id: sortRow
                        anchors.fill: parent
                        spacing: 0

                        Rectangle {
                            objectName: "sortButton"
                            Layout.preferredWidth: sortLabel.implicitWidth + 10
                            Layout.fillHeight: true
                            radius: Math.min(3, theme.radius)
                            color: sortHover.hovered
                                ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                                : "transparent"

                            HoverHandler { id: sortHover }

                            Label {
                                id: sortLabel
                                anchors.centerIn: parent
                                font.pixelSize: 11
                                color: root.mutedColor
                                text: backend.sortBy === "title"
                                    ? qsTr("Title")
                                    : (backend.sortBy === "added" ? qsTr("Added") : qsTr("Year"))
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.cycleSort()
                            }
                        }

                        Rectangle {
                            Layout.preferredWidth: 1
                            Layout.fillHeight: true
                            Layout.topMargin: 5
                            Layout.bottomMargin: 5
                            color: root.dividerColor
                        }

                        Rectangle {
                            objectName: "sortOrderButton"
                            Layout.preferredWidth: 22
                            Layout.fillHeight: true
                            radius: Math.min(3, theme.radius)
                            color: orderHover.hovered
                                ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                                : "transparent"

                            HoverHandler { id: orderHover }

                            Glyph {
                                anchors.centerIn: parent
                                name: backend.sortAscending ? "sort-asc" : "sort-desc"
                                iconSize: 12
                                color: root.mutedColor
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: backend.toggleSortOrder()
                            }
                        }
                    }
                }

                Label {
                    text: backend.visibleCount.toLocaleString(Qt.locale(), 'f', 0)
                    font.pixelSize: 11
                    color: root.mutedColor
                    Layout.minimumWidth: 22
                    horizontalAlignment: Text.AlignRight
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

        // Compact two-line paper list
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            ListView {
                id: paperList
                objectName: "paperList"
                anchors.fill: parent
                anchors.topMargin: 4
                anchors.bottomMargin: 4
                anchors.leftMargin: 6
                anchors.rightMargin: paperScrollBar.needed ? 11 : 6
                clip: true
                spacing: 2
                model: backend.papersModel
                ScrollBar.vertical: paperScrollBar

                delegate: Item {
                    id: rowWrapper
                    required property int index
                    required property string papisId
                    required property string title
                    required property string year
                    required property string venue
                    required property string shortAuthor
                    required property string typeCategory
                    required property int fileCount
                    required property bool pinned
                    required property bool isLastPinned

                    readonly property bool isCurrent: index === backend.currentPaperIndex

                    width: ListView.view.width
                    height: isLastPinned ? 56 : 48

                    Rectangle {
                        id: itemRect
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        height: 48
                        radius: Math.min(4, theme.radius)
                        color: rowWrapper.isCurrent
                            ? (root.active ? theme.colors.selection
                                           : Qt.rgba(theme.colors.selection.r, theme.colors.selection.g, theme.colors.selection.b, 0.55))
                            : (rowWrapper.pinned
                                ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, theme.light ? 0.06 : 0.07)
                                : (itemHover.hovered ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.04) : "transparent"))

                        HoverHandler { id: itemHover }

                        Rectangle {
                            visible: rowWrapper.isCurrent && root.active
                            anchors.left: parent.left
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            anchors.topMargin: 6
                            anchors.bottomMargin: 6
                            width: 2
                            radius: 1
                            color: theme.accent
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                root.paneActivated()
                                backend.selectPaper(rowWrapper.index)
                            }
                            onDoubleClicked: {
                                root.paneActivated()
                                backend.selectPaper(rowWrapper.index)
                                backend.openExternalPdf()
                            }
                        }

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 9
                            anchors.rightMargin: 8
                            anchors.topMargin: 6
                            anchors.bottomMargin: 6
                            spacing: 2

                            // Primary row: fixed 18px height so showing the on-hover pin button
                            // never shifts the title or metadata vertically.
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 18
                                Layout.minimumHeight: 18
                                Layout.maximumHeight: 18
                                spacing: 6

                                Glyph {
                                    Layout.alignment: Qt.AlignVCenter
                                    name: "type-" + rowWrapper.typeCategory
                                    iconSize: 13
                                    color: rowWrapper.isCurrent ? theme.foreground : root.mutedColor
                                    opacity: rowWrapper.isCurrent ? 0.85 : 0.72
                                }

                                Label {
                                    Layout.fillWidth: true
                                    Layout.alignment: Qt.AlignVCenter
                                    text: rowWrapper.title
                                    font.pixelSize: 13
                                    font.weight: rowWrapper.isCurrent ? Font.DemiBold : Font.Medium
                                    color: theme.foreground
                                    elide: Text.ElideRight
                                }

                                Rectangle {
                                    Layout.preferredWidth: 18
                                    Layout.preferredHeight: 18
                                    Layout.alignment: Qt.AlignVCenter
                                    radius: Math.min(3, theme.radius)
                                    visible: rowWrapper.pinned || itemHover.hovered || pinHover.hovered
                                    color: pinHover.hovered
                                        ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.10)
                                        : "transparent"

                                    HoverHandler { id: pinHover }

                                    Glyph {
                                        anchors.centerIn: parent
                                        name: rowWrapper.pinned ? "pin-filled" : "pin"
                                        iconSize: 12
                                        color: rowWrapper.pinned ? theme.accent : root.mutedColor
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: function(mouse) {
                                            mouse.accepted = true
                                            backend.togglePin(rowWrapper.papisId)
                                        }
                                    }
                                }
                            }

                            // Secondary row: Year · Abbreviated Venue + trailing Author + fixed File Glyph at far right
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 16
                                Layout.minimumHeight: 16
                                Layout.maximumHeight: 16
                                spacing: 6

                                Label {
                                    visible: rowWrapper.year !== ""
                                    text: rowWrapper.year
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                    color: rowWrapper.isCurrent ? theme.foreground : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.78)
                                }

                                Label {
                                    visible: rowWrapper.year !== "" && rowWrapper.venue !== ""
                                    text: "·"
                                    font.pixelSize: 11
                                    color: root.mutedColor
                                }

                                Label {
                                    Layout.fillWidth: true
                                    visible: rowWrapper.venue !== ""
                                    text: rowWrapper.venue
                                    font.pixelSize: 11
                                    color: rowWrapper.isCurrent
                                        ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.90)
                                        : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.74)
                                    elide: Text.ElideRight
                                }

                                Item {
                                    Layout.fillWidth: rowWrapper.venue === ""
                                }

                                Label {
                                    visible: rowWrapper.shortAuthor !== ""
                                    Layout.maximumWidth: 100
                                    text: rowWrapper.shortAuthor
                                    font.pixelSize: 11
                                    color: root.mutedColor
                                    elide: Text.ElideRight
                                }

                                // Fixed-slot file indicator glyph: red single / multi folded sheet, or subtle dashed box when empty.
                                Item {
                                    Layout.preferredWidth: 16
                                    Layout.preferredHeight: 16

                                    Glyph {
                                        anchors.centerIn: parent
                                        iconSize: 14
                                        name: rowWrapper.fileCount > 1
                                            ? "file-multi"
                                            : (rowWrapper.fileCount === 1 ? "file-single" : "file-none")
                                        color: rowWrapper.fileCount > 0 ? root.fileGlyphColor : root.mutedColor
                                        opacity: rowWrapper.fileCount > 0 ? 0.92 : 0.42
                                    }
                                }
                            }
                        }

                        // Subtle divider between normal rows
                        Rectangle {
                            visible: !rowWrapper.isCurrent && !rowWrapper.isLastPinned
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            anchors.bottom: parent.bottom
                            height: 1
                            color: root.dividerColor
                            opacity: 0.45
                        }
                    }

                    // Distinct separator right below the pinned tabs block
                    Rectangle {
                        visible: rowWrapper.isLastPinned
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 6
                        anchors.rightMargin: 6
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 3
                        height: 1
                        color: theme.accent
                        opacity: 0.35
                    }
                }
            }

            SlimScrollBar {
                id: paperScrollBar
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                anchors.topMargin: 4
                anchors.bottomMargin: 4
                anchors.rightMargin: 2
            }

            WheelScrollArea {
                target: paperList
                notchStep: 150
            }

            // Empty / Error states
            ColumnLayout {
                anchors.centerIn: parent
                width: Math.min(parent.width - 32, 320)
                visible: paperList.count === 0 && !backend.loading
                spacing: 8

                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    font.pixelSize: 13
                    color: root.mutedColor
                    text: backend.errorCode === "missing_db"
                        ? qsTr("Papis SQLite database not found")
                        : (backend.errorCode === "db_error"
                            ? qsTr("Could not read Papis database")
                            : qsTr("No matching papers"))
                }

                Label {
                    Layout.fillWidth: true
                    visible: backend.errorDetail !== ""
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    font.pixelSize: 11
                    color: root.mutedColor
                    opacity: 0.8
                    text: backend.errorDetail
                }
            }
        }
    }
}
