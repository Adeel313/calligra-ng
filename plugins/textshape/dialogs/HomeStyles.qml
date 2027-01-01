// SPDX-License-Identifier: LGPL-2.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "qrc:/calligra/words/widgets" as WordsRibbon

RowLayout {
    id: root
    readonly property int minimumRibbonWidth: 128
    width: implicitWidth
    height: implicitHeight
    spacing: 4

    ListView {
        id: gallery
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumWidth: 100
        Layout.preferredWidth: 294
        Layout.preferredHeight: 54
        Layout.maximumHeight: 60
        Layout.alignment: Qt.AlignVCenter
        orientation: Qt.Horizontal
        clip: true
        snapMode: ListView.SnapToItem
        spacing: 4
        keyNavigationEnabled: true
        model: styleGallery.styles
        Accessible.name: qsTr("Quick Styles")
        delegate: HomeStyleCard {
            width: Math.max(96, (gallery.width - 2 * gallery.spacing) / 3)
            height: gallery.height
            galleryController: styleGallery
            onClicked: styleGallery.activate(modelData.id)
        }

        function scrollToSelection() {
            for (let row = 0; row < count; ++row) {
                if (model[row].id === styleGallery.selectedStyle) {
                    if (!itemAtIndex(row) || itemAtIndex(row).x < contentX
                        || itemAtIndex(row).x + itemAtIndex(row).width > contentX + width) {
                        positionViewAtIndex(Math.max(0, row - 2), ListView.Beginning)
                    }
                    return
                }
            }
        }

        Connections {
            target: styleGallery
            function onSelectedStyleChanged() { gallery.scrollToSelection() }
            function onStylesChanged() { Qt.callLater(gallery.scrollToSelection) }
        }
    }

    WordsRibbon.HomeRibbonButton {
        id: more
        Layout.preferredWidth: 24
        Layout.preferredHeight: 54
        Layout.maximumHeight: 60
        Layout.fillHeight: true
        Layout.alignment: Qt.AlignVCenter
        dropdown: true
        padding: 0
        font.pixelSize: 12
        Accessible.name: qsTr("More Styles")
        onClicked: {
            const anchor = mapToItem(null, 0, height)
            styleGallery.openMenu(anchor.x, anchor.y)
        }
    }
}
