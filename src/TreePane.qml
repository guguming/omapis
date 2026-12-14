import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: root

    required property bool active
    required property color surfaceColor
    required property color dividerColor
    required property color mutedColor

    signal paneActivated()

    color: root.surfaceColor

    function moveSelection(delta) {
        if (treeList.count === 0)
            return
        var cur = backend.selectedCollectionRow
        if (cur < 0)
            cur = 0
        var next = Math.max(0, Math.min(treeList.count - 1, cur + delta))
        backend.selectCollectionRow(next)
        treeList.positionViewAtIndex(next, ListView.Contain)
    }

    function expandCurrent() {
        var cur = backend.selectedCollectionRow
        if (cur >= 0)
            backend.setCollectionExpanded(cur, true)
    }

    function collapseCurrent() {
        var cur = backend.selectedCollectionRow
        if (cur >= 0)
            backend.collapseOrSelectParent(cur)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Slim header
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: 38

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 10
                spacing: 6

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Collections")
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    color: root.active ? theme.accent : root.mutedColor
                    elide: Text.ElideRight
                }

                Label {
                    text: backend.totalCount.toLocaleString(Qt.locale(), 'f', 0)
                    font.pixelSize: 11
                    color: root.mutedColor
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

        // Collection tree list
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            ListView {
                id: treeList
                objectName: "collectionTree"
                anchors.fill: parent
                anchors.topMargin: 6
                anchors.bottomMargin: 6
                anchors.leftMargin: 6
                anchors.rightMargin: 6
                clip: true
                spacing: 1
                model: backend.collectionsModel
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                delegate: Rectangle {
                    id: rowRect
                    required property int index
                    required property string path
                    required property string name
                    required property int depth
                    required property int count
                    required property bool hasChildren
                    required property bool expanded
                    required property bool isSpecial
                    required property bool selected

                    width: ListView.view.width
                    height: 29
                    radius: Math.min(4, theme.radius)
                    color: selected
                        ? (root.active ? theme.colors.selection
                                       : Qt.rgba(theme.colors.selection.r, theme.colors.selection.g, theme.colors.selection.b, 0.55))
                        : (rowHover.hovered ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.05) : "transparent")

                    HoverHandler { id: rowHover }

                    // Subtle accent indicator bar on the selected row when this pane has focus.
                    Rectangle {
                        visible: rowRect.selected && root.active
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        anchors.topMargin: 5
                        anchors.bottomMargin: 5
                        width: 2
                        radius: 1
                        color: theme.accent
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 6 + rowRect.depth * 13
                        anchors.rightMargin: 8
                        spacing: 4

                        // Disclosure chevron
                        Item {
                            Layout.preferredWidth: 16
                            Layout.preferredHeight: 24

                            Label {
                                anchors.centerIn: parent
                                visible: rowRect.hasChildren
                                text: rowRect.expanded ? "▾" : "▸"
                                font.pixelSize: 11
                                color: rowRect.selected ? theme.foreground : root.mutedColor
                            }

                            MouseArea {
                                anchors.fill: parent
                                enabled: rowRect.hasChildren
                                cursorShape: Qt.PointingHandCursor
                                onClicked: function(mouse) {
                                    mouse.accepted = true
                                    root.paneActivated()
                                    backend.toggleCollectionExpanded(rowRect.index)
                                }
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            text: rowRect.path === ""
                                ? qsTr("All Papers")
                                : (rowRect.path === "__uncategorized__" ? qsTr("Uncategorized") : rowRect.name)
                            font.pixelSize: 12
                            font.weight: rowRect.selected || rowRect.isSpecial ? Font.Medium : Font.Normal
                            color: rowRect.selected ? theme.foreground : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.88)
                            elide: Text.ElideRight
                        }

                        Label {
                            text: rowRect.count.toLocaleString(Qt.locale(), 'f', 0)
                            font.pixelSize: 11
                            color: rowRect.selected ? theme.foreground : root.mutedColor
                            opacity: rowRect.selected ? 0.85 : 0.75
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        anchors.leftMargin: 22 + rowRect.depth * 13
                        onClicked: {
                            root.paneActivated()
                            backend.selectCollectionRow(rowRect.index)
                        }
                        onDoubleClicked: {
                            root.paneActivated()
                            if (rowRect.hasChildren)
                                backend.toggleCollectionExpanded(rowRect.index)
                        }
                    }
                }
            }

            Label {
                anchors.centerIn: parent
                visible: treeList.count === 0 && !backend.loading
                text: qsTr("No collections")
                font.pixelSize: 12
                color: root.mutedColor
            }
        }

        // Bottom footer: Include subfolders toggle
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: 38

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: 1
                color: root.dividerColor
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 10
                spacing: 8

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Include subfolders")
                    font.pixelSize: 12
                    color: root.mutedColor
                    elide: Text.ElideRight
                }

                // Compact theme-aware pill toggle button
                Rectangle {
                    id: toggleTrack
                    objectName: "subfoldersToggle"
                    Layout.preferredWidth: 34
                    Layout.preferredHeight: 18
                    radius: theme.radius > 0 ? 9 : 0
                    color: backend.includeSubfolders
                        ? theme.accent
                        : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.18)

                    Behavior on color { ColorAnimation { duration: 120 } }

                    Rectangle {
                        width: 12
                        height: 12
                        y: 3
                        x: backend.includeSubfolders ? parent.width - width - 3 : 3
                        radius: theme.radius > 0 ? 6 : 0
                        color: backend.includeSubfolders ? theme.accentForeground : theme.foreground

                        Behavior on x { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: backend.setIncludeSubfolders(!backend.includeSubfolders)
                    }
                }
            }
        }
    }
}
