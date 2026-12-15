import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root

    required property var fileData
    required property color dividerColor
    required property color mutedColor
    property bool bordered: true

    readonly property bool isActivePdf: fileData.isPdf && fileData.path === backend.activeFilePath
    signal activated()
    signal openExternalRequested()

    implicitHeight: root.bordered ? 32 : 30
    radius: Math.min(4, theme.radius)
    color: root.isActivePdf
        ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, root.bordered ? 0.12 : 0.14)
        : (rowHover.hovered
            ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, root.bordered ? 0.07 : 0.08)
            : (root.bordered ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.035) : "transparent"))
    border.width: root.bordered ? 1 : 0
    border.color: root.isActivePdf
        ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.35) : root.dividerColor
    HoverHandler { id: rowHover }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 8; anchors.rightMargin: 6
        spacing: root.bordered ? 8 : 6

        Rectangle {
            Layout.preferredWidth: extBadgeLabel.implicitWidth + 8
            Layout.preferredHeight: 16
            radius: Math.min(3, theme.radius)
            color: root.fileData.isPdf
                ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16)
                : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.09)
            Label {
                id: extBadgeLabel
                anchors.centerIn: parent
                text: (root.fileData.ext || "file").toUpperCase()
                font.pixelSize: 9; font.weight: Font.DemiBold
                color: root.fileData.isPdf ? theme.accent : root.mutedColor
            }
        }
        Label {
            Layout.fillWidth: true
            text: root.fileData.name || ""
            font.pixelSize: 12
            font.weight: root.isActivePdf ? Font.Medium : Font.Normal
            color: root.isActivePdf ? theme.accent : theme.foreground
            elide: Text.ElideMiddle
        }
        Rectangle {
            Layout.preferredWidth: 22; Layout.preferredHeight: 22
            radius: Math.min(3, theme.radius)
            color: extHover.hovered ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12) : "transparent"
            HoverHandler { id: extHover }
            Glyph { anchors.centerIn: parent; name: "external"; iconSize: 12; color: root.mutedColor }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: function(mouse) { mouse.accepted = true; root.openExternalRequested() }
            }
        }
    }

    MouseArea {
        anchors.fill: parent
        anchors.rightMargin: 28
        cursorShape: Qt.PointingHandCursor
        onClicked: root.activated()
    }
}
