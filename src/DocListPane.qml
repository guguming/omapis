import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: root

    required property bool active
    required property color dividerColor
    required property color mutedColor

    readonly property bool searchFocused: searchField.activeFocus

    signal paneActivated()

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
        var cur = backend.currentPaperIndex
        if (cur < 0)
            cur = 0
        var next = Math.max(0, Math.min(paperList.count - 1, cur + delta))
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

        // Compact search & sort bar
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: 38

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 8
                spacing: 6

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

                // Compact sort cycle button
                Rectangle {
                    id: sortBtn
                    objectName: "sortButton"
                    Layout.preferredWidth: sortLabel.implicitWidth + 14
                    Layout.preferredHeight: 26
                    radius: Math.min(4, theme.radius)
                    color: sortHover.hovered
                        ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                        : "transparent"
                    border.width: 1
                    border.color: root.dividerColor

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
                anchors.rightMargin: 6
                clip: true
                spacing: 2
                model: backend.papersModel
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                delegate: Rectangle {
                    id: itemRect
                    required property int index
                    required property string title
                    required property string year
                    required property string venue
                    required property string shortAuthor
                    required property bool hasPdf

                    readonly property bool isCurrent: index === backend.currentPaperIndex

                    width: ListView.view.width
                    height: 48
                    radius: Math.min(4, theme.radius)
                    color: isCurrent
                        ? (root.active ? theme.colors.selection
                                       : Qt.rgba(theme.colors.selection.r, theme.colors.selection.g, theme.colors.selection.b, 0.55))
                        : (itemHover.hovered ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.04) : "transparent")

                    HoverHandler { id: itemHover }

                    Rectangle {
                        visible: itemRect.isCurrent && root.active
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        anchors.topMargin: 6
                        anchors.bottomMargin: 6
                        width: 2
                        radius: 1
                        color: theme.accent
                    }

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        anchors.topMargin: 5
                        anchors.bottomMargin: 5
                        spacing: 2

                        // Primary row: paper title + subtle PDF indicator
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            Label {
                                Layout.fillWidth: true
                                text: itemRect.title
                                font.pixelSize: 13
                                font.weight: itemRect.isCurrent ? Font.DemiBold : Font.Medium
                                color: theme.foreground
                                elide: Text.ElideRight
                            }

                            Rectangle {
                                visible: itemRect.hasPdf
                                Layout.preferredWidth: pdfTag.implicitWidth + 8
                                Layout.preferredHeight: 15
                                radius: Math.min(3, theme.radius)
                                color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b,
                                               theme.light ? 0.18 : 0.16)

                                Label {
                                    id: pdfTag
                                    anchors.centerIn: parent
                                    text: "PDF"
                                    font.pixelSize: 9
                                    font.weight: Font.DemiBold
                                    color: theme.light ? theme.foreground : theme.accent
                                }
                            }
                        }

                        // Secondary row: prioritize Year + Journal Abbreviation / University, then short author
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            Label {
                                visible: itemRect.year !== ""
                                text: itemRect.year
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                                color: itemRect.isCurrent ? theme.foreground : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.78)
                            }

                            Label {
                                visible: itemRect.year !== "" && itemRect.venue !== ""
                                text: "·"
                                font.pixelSize: 11
                                color: root.mutedColor
                            }

                            Label {
                                Layout.fillWidth: true
                                visible: itemRect.venue !== ""
                                text: itemRect.venue
                                font.pixelSize: 11
                                color: itemRect.isCurrent
                                    ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.90)
                                    : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.70)
                                elide: Text.ElideRight
                            }

                            Item {
                                Layout.fillWidth: itemRect.venue === ""
                            }

                            Label {
                                visible: itemRect.shortAuthor !== ""
                                Layout.maximumWidth: 115
                                text: itemRect.shortAuthor
                                font.pixelSize: 11
                                color: root.mutedColor
                                elide: Text.ElideRight
                            }
                        }
                    }

                    // Hairline separator between non-selected rows
                    Rectangle {
                        visible: !itemRect.isCurrent
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        anchors.bottom: parent.bottom
                        height: 1
                        color: root.dividerColor
                        opacity: 0.45
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            root.paneActivated()
                            backend.selectPaper(itemRect.index)
                        }
                        onDoubleClicked: {
                            root.paneActivated()
                            backend.selectPaper(itemRect.index)
                            backend.openExternalPdf()
                        }
                    }
                }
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
