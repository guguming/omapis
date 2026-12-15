import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    required property color dividerColor
    required property color mutedColor

    readonly property bool hasPaper: Boolean(backend.currentPaper && backend.currentPaper.papisId)
    readonly property bool hasPdf: hasPaper && Boolean(backend.currentPaper.hasPdf)
    readonly property var currentFiles: (hasPaper && backend.currentPaper.files) ? backend.currentPaper.files : []

    signal pdfFileSelected()
    signal toastRequested(string message)

    function resetScroll() { infoFlick.contentY = 0 }
    function scrollBy(pixels) {
        const maxY = Math.max(0, infoFlick.contentHeight - infoFlick.height)
        infoFlick.contentY = Math.max(0, Math.min(maxY, infoFlick.contentY + pixels))
    }

    component CopyableMetaRow: Item {
        id: metaRow
        required property string value
        required property color valueColor
        required property color mutedColor
        required property string buttonObjectName
        required property string copyToast
        signal copied(string message)

        implicitHeight: Math.max(valueLabel.implicitHeight, 22)

        Label {
            id: valueLabel
            anchors.left: parent.left; anchors.top: parent.top
            width: Math.min(metrics.advanceWidth + 2, Math.max(80, parent.width - 26))
            topPadding: 3
            text: metaRow.value
            font.pixelSize: 12
            color: metaRow.valueColor
            wrapMode: Text.WrapAnywhere
        }
        TextMetrics { id: metrics; font: valueLabel.font; text: valueLabel.text }
        Rectangle {
            objectName: metaRow.buttonObjectName
            anchors.left: valueLabel.right; anchors.leftMargin: 4; anchors.top: parent.top
            width: 22; height: 22
            radius: Math.min(4, theme.radius)
            color: copyHover.hovered ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08) : "transparent"
            HoverHandler { id: copyHover }
            Glyph { anchors.centerIn: parent; name: "copy"; iconSize: 13; color: copyHover.hovered ? theme.foreground : metaRow.mutedColor }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: { backend.copyToClipboard(metaRow.value); metaRow.copied(metaRow.copyToast) }
            }
        }
    }

    Flickable {
        id: infoFlick
        objectName: "detailsView"
        anchors.fill: parent
        visible: root.visible
        clip: true
        contentWidth: width
        contentHeight: detailsColumn.implicitHeight + 48
        ScrollBar.vertical: SlimScrollBar {}

        ColumnLayout {
            id: detailsColumn
            x: 24; y: 22
            width: Math.max(200, infoFlick.width - 48)
            spacing: 14

            Rectangle {
                visible: !root.hasPdf || backend.pdfErrorCode !== ""
                Layout.fillWidth: true
                Layout.preferredHeight: noticeLabel.implicitHeight + 14
                radius: Math.min(4, theme.radius)
                color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.05)
                border.width: 1
                border.color: root.dividerColor
                Label {
                    id: noticeLabel
                    anchors.fill: parent; anchors.margins: 7
                    font.pixelSize: 12
                    color: root.mutedColor
                    wrapMode: Text.Wrap
                    text: backend.pdfErrorCode === "missing"
                        ? qsTr("PDF file not found on disk")
                        : (backend.pdfErrorCode === "open_failed" || backend.pdfErrorCode === "locked"
                            ? qsTr("Could not render this PDF")
                            : qsTr("No PDF attached to this entry"))
                }
            }

            Label {
                Layout.fillWidth: true
                text: backend.currentPaper.title || ""
                font.pixelSize: 18; font.weight: Font.DemiBold
                color: theme.foreground
                wrapMode: Text.Wrap
            }

            Label {
                objectName: "detailsAuthorsLabel"
                Layout.fillWidth: true
                readonly property string formattedAuthors: backend.currentPaper ? backend.formatCurrentAuthors(translator.language) : ""
                visible: formattedAuthors !== ""
                text: formattedAuthors
                font.pixelSize: 13
                color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.80)
                wrapMode: Text.Wrap
            }

            GridLayout {
                Layout.fillWidth: true
                columns: 2; columnSpacing: 16; rowSpacing: 6

                Label { visible: Boolean(backend.currentPaper.year); text: qsTr("Year"); font.pixelSize: 12; color: root.mutedColor }
                Label {
                    visible: Boolean(backend.currentPaper.year); Layout.fillWidth: true
                    text: backend.currentPaper.year || ""
                    font.pixelSize: 12; color: theme.foreground
                }
                Label { visible: Boolean(backend.currentPaper.venue); text: qsTr("Venue"); font.pixelSize: 12; color: root.mutedColor }
                Label {
                    visible: Boolean(backend.currentPaper.venue); Layout.fillWidth: true
                    text: backend.currentPaper.rawVenue || backend.currentPaper.venue || ""
                    font.pixelSize: 12; color: theme.foreground
                    wrapMode: Text.Wrap
                }
                Label { visible: Boolean(backend.currentPaper.doi); Layout.alignment: Qt.AlignTop; topPadding: 3; text: "DOI"; font.pixelSize: 12; color: root.mutedColor }
                CopyableMetaRow {
                    visible: Boolean(backend.currentPaper.doi); Layout.fillWidth: true; Layout.preferredHeight: implicitHeight
                    value: backend.currentPaper.doi || ""
                    valueColor: theme.accent
                    mutedColor: root.mutedColor
                    buttonObjectName: "copyDoiButton"
                    copyToast: qsTr("Copied DOI")
                    onCopied: function(message) { root.toastRequested(message) }
                }
                Label { visible: Boolean(backend.currentPaper.ref); Layout.alignment: Qt.AlignTop; topPadding: 3; text: qsTr("Citekey"); font.pixelSize: 12; color: root.mutedColor }
                CopyableMetaRow {
                    visible: Boolean(backend.currentPaper.ref); Layout.fillWidth: true; Layout.preferredHeight: implicitHeight
                    value: backend.currentPaper.ref || ""
                    valueColor: theme.foreground
                    mutedColor: root.mutedColor
                    buttonObjectName: "copyCitekeyButton"
                    copyToast: qsTr("Copied citekey")
                    onCopied: function(message) { root.toastRequested(message) }
                }
            }

            Flow {
                Layout.fillWidth: true
                visible: Boolean(backend.currentPaper.tags && backend.currentPaper.tags.length > 0)
                spacing: 6
                Repeater {
                    model: backend.currentPaper.tags || []
                    delegate: Rectangle {
                        required property string modelData
                        width: tagLabel.implicitWidth + 14; height: 22
                        radius: Math.min(4, theme.radius)
                        color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.07)
                        Label { id: tagLabel; anchors.centerIn: parent; text: modelData; font.pixelSize: 11; color: theme.foreground }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: root.currentFiles.length > 0
                spacing: 6
                Label { text: qsTr("Files"); font.pixelSize: 12; font.weight: Font.DemiBold; color: root.mutedColor }
                Repeater {
                    model: root.currentFiles
                    delegate: FileRow {
                        required property var modelData
                        fileData: modelData
                        dividerColor: root.dividerColor
                        mutedColor: root.mutedColor
                        bordered: true
                        Layout.fillWidth: true; Layout.preferredHeight: 32
                        onActivated: {
                            if (fileData.isPdf)
                                root.pdfFileSelected()
                            backend.selectPaperFile(fileData.path)
                        }
                        onOpenExternalRequested: backend.openExternalFile(fileData.path)
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: Boolean(backend.currentPaper.abstractText)
                spacing: 6
                Label { text: qsTr("Abstract"); font.pixelSize: 12; font.weight: Font.DemiBold; color: root.mutedColor }
                Label {
                    Layout.fillWidth: true
                    text: backend.currentPaper.abstractText || ""
                    font.pixelSize: 13; lineHeight: 1.45
                    color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.88)
                    wrapMode: Text.Wrap
                }
            }
        }
    }

    WheelScrollArea {
        target: infoFlick
        visible: infoFlick.visible
        pixelMultiplier: 2.2
        notchStep: 200
        allowHorizontal: true
    }
}
