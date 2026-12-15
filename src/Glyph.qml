import QtQuick

// Minimal vector icon rendered via qt6-svg data URI so every glyph stays
// razor-sharp at any DPI and follows the active Omarchy palette live.
Item {
    id: root

    required property string name
    property color color: theme.foreground
    property real iconSize: 15

    implicitWidth: iconSize
    implicitHeight: iconSize
    width: iconSize
    height: iconSize

    function hexColor(c) {
        const s = Qt.color(c).toString()
        // Qt.color.toString() returns #rrggbb or #aarrggbb; strip alpha to #rrggbb for SVG.
        const rgb = s.length === 9 ? ("#" + s.slice(3)) : s
        return rgb.replace("#", "%23")
    }

    function svgBody(n, col) {
        switch (n) {
        // File attachment icons (matching top-left folded corner design)
        case "file-single":
            return "<path d='M7 2.5H13.5V15.5H4.5V5.5L7 2.5Z' stroke='" + col + "' stroke-width='1.35' stroke-linejoin='round'/>"
                 + "<path d='M7 2.5V5.5H4.5' stroke='" + col + "' stroke-width='1.35' stroke-linejoin='round'/>"
        case "file-multi":
            return "<path d='M5 2.5H10.5V4.5M5 2.5L2.5 5.2V14.2H6.5M5 2.5V5.2H2.5' stroke='" + col + "' stroke-width='1.25' stroke-linecap='round' stroke-linejoin='round'/>"
                 + "<path d='M9.5 3.5H15.5V15.5H7V6.2L9.5 3.5Z' stroke='" + col + "' stroke-width='1.3' stroke-linejoin='round'/>"
                 + "<path d='M9.5 3.5V6.2H7' stroke='" + col + "' stroke-width='1.3' stroke-linejoin='round'/>"
        case "file-none":
            return "<rect x='4.5' y='3' width='9' height='12' rx='1.5' stroke='" + col + "' stroke-width='1.2' stroke-dasharray='2.2 2'/>"

        // Document type icons (minimal monochrome line marks)
        case "type-article":
            return "<rect x='3.5' y='2.5' width='11' height='13' rx='1.4' stroke='" + col + "' stroke-width='1.3'/>"
                 + "<path d='M6 6H12M6 9H12M6 12H9.5' stroke='" + col + "' stroke-width='1.25' stroke-linecap='round'/>"
        case "type-thesis":
            return "<path d='M2 7.5L9 4L16 7.5L9 11L2 7.5Z' stroke='" + col + "' stroke-width='1.3' stroke-linejoin='round'/>"
                 + "<path d='M5 9.2V13C6.8 14.3 11.2 14.3 13 13V9.2' stroke='" + col + "' stroke-width='1.3' stroke-linecap='round' stroke-linejoin='round'/>"
                 + "<path d='M15.2 8V12.5' stroke='" + col + "' stroke-width='1.25' stroke-linecap='round'/>"
        case "type-patent":
            return "<circle cx='9' cy='7' r='4.2' stroke='" + col + "' stroke-width='1.3'/>"
                 + "<path d='M6.8 10.6L5.8 15.5L9 13.8L12.2 15.5L11.2 10.6' stroke='" + col + "' stroke-width='1.25' stroke-linejoin='round'/>"
        case "type-conference":
            return "<rect x='2.5' y='3.5' width='13' height='8.5' rx='1.2' stroke='" + col + "' stroke-width='1.3'/>"
                 + "<path d='M9 12V15.5M6 15.5H12' stroke='" + col + "' stroke-width='1.3' stroke-linecap='round'/>"
        case "type-book":
            return "<path d='M4 3.2H13.5V14.8H4C3.2 14.8 3 14.2 3 13.5V4.5C3 3.7 3.3 3.2 4 3.2Z' stroke='" + col + "' stroke-width='1.3' stroke-linejoin='round'/>"
                 + "<path d='M6.2 3.2V14.8' stroke='" + col + "' stroke-width='1.25'/>"
        case "type-other":
            return "<path d='M9 3L14.5 9L9 15L3.5 9L9 3Z' stroke='" + col + "' stroke-width='1.3' stroke-linejoin='round'/>"

        // Navigation and toolbar icons
        case "sidebar-left":
            return "<rect x='2.5' y='3' width='13' height='12' rx='1.6' stroke='" + col + "' stroke-width='1.35'/>"
                 + "<path d='M6.8 3V15' stroke='" + col + "' stroke-width='1.35'/>"
        case "toc":
            return "<path d='M3.5 5H5M7.5 5H14.5M3.5 9H5M7.5 9H13M5.5 13H7M9.5 13H14.5' stroke='" + col + "' stroke-width='1.4' stroke-linecap='round'/>"
        case "pin":
            return "<path d='M6.5 3.5H11.5L10.8 7.8L13 10V11H9.6V15.2L9 15.8L8.4 15.2V11H5V10L7.2 7.8L6.5 3.5Z' stroke='" + col + "' stroke-width='1.25' stroke-linejoin='round'/>"
        case "pin-filled":
            return "<path d='M6.5 3.5H11.5L10.8 7.8L13 10V11H9.6V15.2L9 15.8L8.4 15.2V11H5V10L7.2 7.8L6.5 3.5Z' fill='" + col + "' stroke='" + col + "' stroke-width='1' stroke-linejoin='round'/>"
        case "view-single":
            return "<rect x='4' y='2.8' width='10' height='12.4' rx='1.4' stroke='" + col + "' stroke-width='1.35'/>"
        case "view-continuous":
            return "<path d='M4.5 2.5H13.5V7.5H4.5V2.5Z' stroke='" + col + "' stroke-width='1.3' stroke-linejoin='round'/>"
                 + "<path d='M4.5 10.5H13.5V15.5H4.5V10.5Z' stroke='" + col + "' stroke-width='1.3' stroke-linejoin='round'/>"
        case "search":
            return "<circle cx='8.2' cy='8.2' r='4.6' stroke='" + col + "' stroke-width='1.4'/>"
                 + "<path d='M11.8 11.8L15 15' stroke='" + col + "' stroke-width='1.45' stroke-linecap='round'/>"
        case "info":
            return "<circle cx='9' cy='9' r='6.2' stroke='" + col + "' stroke-width='1.35'/>"
                 + "<path d='M9 8.2V12.2M9 5.8V6.1' stroke='" + col + "' stroke-width='1.5' stroke-linecap='round'/>"
        case "external":
            return "<path d='M10.5 3.2H14.8V7.5M14.5 3.5L8.8 9.2' stroke='" + col + "' stroke-width='1.4' stroke-linecap='round' stroke-linejoin='round'/>"
                 + "<path d='M13.5 10.2V13.6C13.5 14.3 13 14.8 12.3 14.8H4.4C3.7 14.8 3.2 14.3 3.2 13.6V5.7C3.2 5 3.7 4.5 4.4 4.5H7.8' stroke='" + col + "' stroke-width='1.35' stroke-linecap='round'/>"
        case "copy":
            return "<rect x='6.5' y='6.5' width='8.3' height='8.3' rx='1.5' stroke='" + col + "' stroke-width='1.35'/>"
                 + "<path d='M11.5 6.5V4.7C11.5 3.9 10.9 3.2 10 3.2H4.7C3.9 3.2 3.2 3.9 3.2 4.7V10C3.2 10.9 3.9 11.5 4.7 11.5H6.5' stroke='" + col + "' stroke-width='1.35' stroke-linecap='round'/>"
        case "sort-desc":
            return "<path d='M9 3.5V14.5M5.5 11L9 14.5L12.5 11' stroke='" + col + "' stroke-width='1.45' stroke-linecap='round' stroke-linejoin='round'/>"
        case "sort-asc":
            return "<path d='M9 14.5V3.5M5.5 7L9 3.5L12.5 7' stroke='" + col + "' stroke-width='1.45' stroke-linecap='round' stroke-linejoin='round'/>"
        case "chevron-up":
            return "<path d='M5 11L9 7L13 11' stroke='" + col + "' stroke-width='1.5' stroke-linecap='round' stroke-linejoin='round'/>"
        case "chevron-down":
            return "<path d='M5 7L9 11L13 7' stroke='" + col + "' stroke-width='1.5' stroke-linecap='round' stroke-linejoin='round'/>"
        case "chevron-left":
            return "<path d='M11 5L7 9L11 13' stroke='" + col + "' stroke-width='1.5' stroke-linecap='round' stroke-linejoin='round'/>"
        case "chevron-right":
            return "<path d='M7 5L11 9L7 13' stroke='" + col + "' stroke-width='1.5' stroke-linecap='round' stroke-linejoin='round'/>"
        case "close":
            return "<path d='M5 5L13 13M13 5L5 13' stroke='" + col + "' stroke-width='1.45' stroke-linecap='round'/>"
        default:
            return ""
        }
    }

    Image {
        anchors.fill: parent
        readonly property real dpr: (Window.window && Window.window.devicePixelRatio > 0)
            ? Window.window.devicePixelRatio
            : Math.max(1.0, Screen.devicePixelRatio)
        sourceSize.width: Math.max(1, Math.round(root.iconSize * dpr))
        sourceSize.height: Math.max(1, Math.round(root.iconSize * dpr))
        fillMode: Image.PreserveAspectFit
        smooth: true
        mipmap: false
        source: "data:image/svg+xml;utf8,<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 18 18' fill='none'>"
              + root.svgBody(root.name, root.hexColor(root.color))
              + "</svg>"
    }
}
