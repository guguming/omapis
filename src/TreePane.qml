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
    signal collapseRequested()

    color: root.surfaceColor

    function moveSelection(delta) {
        if (treeList.count === 0)
            return
        let cur = backend.selectedCollectionRow
        if (cur < 0)
            cur = 0
        const next = Math.max(0, Math.min(treeList.count - 1, cur + delta))
        backend.selectCollectionRow(next)
        treeList.positionViewAtIndex(next, ListView.Contain)
    }

    function expandCurrent() {
        const cur = backend.selectedCollectionRow
        if (cur >= 0)
            backend.setCollectionExpanded(cur, true)
    }

    function collapseCurrent() {
        const cur = backend.selectedCollectionRow
        if (cur >= 0)
            backend.collapseOrSelectParent(cur)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Top bar: collapse sidebar button on the left + Include subfolders toggle on the right.
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: 38

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 10
                spacing: 8

                Rectangle {
                    objectName: "collapseTreeButton"
                    Layout.preferredWidth: 26
                    Layout.preferredHeight: 26
                    radius: Math.min(4, theme.radius)
                    color: collapseHover.hovered
                        ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                        : "transparent"

                    HoverHandler { id: collapseHover }

                    Glyph {
                        anchors.centerIn: parent
                        name: "sidebar-left"
                        iconSize: 15
                        color: root.active ? theme.accent : root.mutedColor
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.collapseRequested()
                    }
                }

                Item { Layout.fillWidth: true }

                Label {
                    text: qsTr("Include subfolders")
                    font.pixelSize: 11
                    color: root.mutedColor
                    elide: Text.ElideRight
                }

                // Compact theme-aware pill toggle button
                Rectangle {
                    id: toggleTrack
                    objectName: "subfoldersToggle"
                    Layout.preferredWidth: 32
                    Layout.preferredHeight: 17
                    radius: theme.radius > 0 ? 8.5 : 0
                    color: backend.includeSubfolders
                        ? theme.accent
                        : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.18)

                    Behavior on color { ColorAnimation { duration: 120 } }

                    Rectangle {
                        width: 11
                        height: 11
                        y: 3
                        x: backend.includeSubfolders ? parent.width - width - 3 : 3
                        radius: theme.radius > 0 ? 5.5 : 0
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

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: root.dividerColor
            }
        }

        // Collection tree list (takes full remaining height)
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
                            opacity: rowRect.selected ? 0.85 : 0.78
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

            MouseArea {
                anchors.fill: treeList
                acceptedButtons: Qt.NoButton
                hoverEnabled: false
                z: 5
                onWheel: function(wheel) {
                    treeList.cancelFlick()
                    const deltaY = wheel.pixelDelta.y !== 0
                        ? wheel.pixelDelta.y * 1.3
                        : (wheel.angleDelta.y / 120.0) * 110
                    if (deltaY !== 0) {
                        const minY = treeList.originY - treeList.topMargin
                        const maxY = Math.max(minY, treeList.originY + treeList.contentHeight - treeList.height + treeList.bottomMargin)
                        treeList.contentY = Math.max(minY, Math.min(maxY, treeList.contentY - deltaY))
                    }
                    wheel.accepted = true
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
    }
}
