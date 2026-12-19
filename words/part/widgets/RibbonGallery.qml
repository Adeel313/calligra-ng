// SPDX-License-Identifier: LGPL-2.0-or-later

import QtQuick
import QtQuick.Controls

ListView {
    id: gallery
    implicitWidth: 320
    implicitHeight: 62
    width: implicitWidth
    height: implicitHeight
    orientation: Qt.Horizontal
    clip: true
    currentIndex: -1
    model: ribbonGallery.previews
    Accessible.name: qsTr("Document styles")
    ScrollBar.horizontal: ScrollBar {}

    delegate: Button {
        id: card
        required property int index
        required property var modelData
        width: 88
        height: gallery.height - 4
        text: modelData.label
        display: AbstractButton.TextUnderIcon
        icon.source: modelData.image
        icon.width: 72
        icon.height: 36
        icon.color: "transparent"
        flat: gallery.currentIndex !== index
        RibbonToolTip {
            anchorItem: card
            hovered: card.hovered && !card.pressed
            description: card.modelData.description
        }
        onClicked: {
            gallery.currentIndex = index
            ribbonGallery.activate(index)
        }
    }
}
