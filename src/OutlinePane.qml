import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: root

    required property color surfaceColor
    required property color dividerColor
    required property color mutedColor
    required property int currentPage

    signal collapseRequested()
    signal pageSelected(int pageIndex)

    color: root.surfaceColor

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Top bar: collapse button on the left (stationary with PdfPane's expand button), "Outline" label on the right.
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: 38

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 12
                spacing: 6

                Rectangle {
                    objectName: "collapseOutlineButton"
                    Layout.preferredWidth: 26
                    Layout.preferredHeight: 26
                    radius: Math.min(4, theme.radius)
                    color: closeHover.hovered
                        ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                        : "transparent"

                    HoverHandler { id: closeHover }

                    Glyph {
                        anchors.centerIn: parent
                        name: "toc"
                        iconSize: 15
                        color: root.mutedColor
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.collapseRequested()
                    }
                }

                Item { Layout.fillWidth: true }

                Label {
                    text: qsTr("Outline")
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    color: root.mutedColor
                    elide: Text.ElideRight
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

        // Outline entries list
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            ListView {
                id: outlineList
                objectName: "outlineList"
                anchors.fill: parent
                anchors.topMargin: 6
                anchors.bottomMargin: 6
                anchors.leftMargin: 6
                anchors.rightMargin: 6
                clip: true
                spacing: 1
                model: backend.pdfOutline
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                WheelHandler {
                    onWheel: function(event) {
                        outlineList.cancelFlick()
                        const deltaY = event.pixelDelta.y !== 0
                            ? event.pixelDelta.y * 1.3
                            : (event.angleDelta.y / 120.0) * 110
                        if (deltaY !== 0) {
                            const minY = outlineList.originY - outlineList.topMargin
                            const maxY = Math.max(minY, outlineList.originY + outlineList.contentHeight - outlineList.height + outlineList.bottomMargin)
                            outlineList.contentY = Math.max(minY, Math.min(maxY, outlineList.contentY - deltaY))
                        }
                        event.accepted = true
                    }
                }

                delegate: Rectangle {
                    id: entryRect
                    required property var modelData
                    readonly property int entryPage: modelData.pageIndex !== undefined ? modelData.pageIndex : -1
                    readonly property int entryDepth: modelData.depth !== undefined ? modelData.depth : 0
                    readonly property bool isCurrent: entryPage >= 0 && entryPage === root.currentPage

                    width: ListView.view.width
                    height: 28
                    radius: Math.min(4, theme.radius)
                    color: isCurrent
                        ? Qt.rgba(theme.colors.selection.r, theme.colors.selection.g, theme.colors.selection.b, 0.7)
                        : (entryHover.hovered ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.05) : "transparent")

                    HoverHandler { id: entryHover }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8 + Math.min(4, entryRect.entryDepth) * 12
                        anchors.rightMargin: 8
                        spacing: 6

                        Label {
                            Layout.fillWidth: true
                            text: entryRect.modelData.title || ""
                            font.pixelSize: 12
                            font.weight: entryRect.entryDepth === 0 ? Font.Medium : Font.Normal
                            color: entryRect.isCurrent ? theme.accent : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.86)
                            elide: Text.ElideRight
                        }

                        Label {
                            visible: entryRect.entryPage >= 0
                            text: (entryRect.entryPage >= 0 && entryRect.entryPage < backend.pdfPageLabels.length)
                                ? backend.pdfPageLabels[entryRect.entryPage]
                                : (entryRect.entryPage >= 0 ? String(entryRect.entryPage + 1) : "")
                            font.pixelSize: 10
                            color: root.mutedColor
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        enabled: entryRect.entryPage >= 0
                        cursorShape: entryRect.entryPage >= 0 ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: root.pageSelected(entryRect.entryPage)
                    }
                }
            }

            Label {
                anchors.centerIn: parent
                width: Math.min(parent.width - 24, 180)
                visible: outlineList.count === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("No outline")
                font.pixelSize: 12
                color: root.mutedColor
            }
        }
    }
}
