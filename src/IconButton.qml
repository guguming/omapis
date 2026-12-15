import QtQuick

Rectangle {
    id: root

    required property color mutedColor
    required property string glyph

    property real iconSize: 15
    property bool muted: false
    property bool toggled: false
    property bool solidActive: false
    property bool accentIcon: false
    signal clicked()

    implicitWidth: 26; implicitHeight: 26
    radius: Math.min(4, theme.radius)
    color: root.toggled
        ? (root.solidActive ? theme.accent : Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.18))
        : (root.enabled && iconHover.hovered
            ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08) : "transparent")
    HoverHandler { id: iconHover }

    Glyph {
        anchors.centerIn: parent
        name: root.glyph
        iconSize: root.iconSize
        opacity: root.enabled ? 1.0 : 0.35
        color: root.toggled
            ? (root.solidActive ? theme.accentForeground : theme.accent)
            : (root.accentIcon ? theme.accent : (root.muted ? root.mutedColor : theme.foreground))
    }

    MouseArea {
        anchors.fill: parent
        enabled: root.enabled
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked()
    }
}
