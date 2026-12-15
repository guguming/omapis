import QtQuick
import QtQuick.Controls

// Slim theme-aware vertical scrollbar that hides cleanly whenever content fits.
ScrollBar {
    id: control

    readonly property bool needed: size > 0 && size < 0.999

    width: 7
    padding: 1
    minimumSize: 0.04
    policy: ScrollBar.AsNeeded
    interactive: needed
    background: Item {}

    contentItem: Rectangle {
        visible: control.needed
        implicitWidth: 4
        implicitHeight: 28
        radius: 2
        color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b,
                       control.pressed ? 0.38 : (control.hovered ? 0.26 : 0.16))
    }
}
