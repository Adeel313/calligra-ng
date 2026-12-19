// SPDX-License-Identifier: LGPL-2.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic

Basic.Button {
    id: card
    required property var modelData
    required property var galleryController
    readonly property bool selected: modelData.id === galleryController.selectedStyle
    implicitWidth: 132
    implicitHeight: 62
    padding: 9
    text: modelData.name
    background: Rectangle {
        radius: 5
        color: card.selected || card.hovered
            ? Qt.tint(card.palette.base, Qt.alpha(card.palette.highlight, card.selected ? 0.14 : 0.07))
            : card.palette.base
        border.color: card.visualFocus ? card.palette.highlight : Qt.alpha(card.palette.mid, 0.45)
        Rectangle {
            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottomMargin: 4
            width: parent.width - 16
            height: 2
            radius: 1
            visible: card.selected
            color: card.palette.highlight
        }
    }
    contentItem: Label {
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        text: card.text
        textFormat: Text.PlainText
        font: card.modelData.preview
        fontSizeMode: Text.HorizontalFit
        minimumPointSize: 9
        elide: Text.ElideRight
        color: card.modelData.hasForeground && palette.base.hslLightness > palette.text.hslLightness
            ? card.modelData.foreground : palette.buttonText
    }
}
