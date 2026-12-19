// SPDX-License-Identifier: LGPL-2.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    width: implicitWidth
    height: implicitHeight

    GridView {
        Layout.preferredWidth: 408
        Layout.preferredHeight: Math.min(3, Math.max(1, Math.ceil(count / 3))) * cellHeight
        cellWidth: 136
        cellHeight: 66
        model: styleGallery.styles
        clip: true
        Accessible.name: qsTr("All paragraph styles")
        ScrollBar.vertical: ScrollBar {}
        delegate: HomeStyleCard {
            galleryController: styleGallery
            onClicked: galleryController.activate(modelData.id)
        }
    }
    Button {
        Layout.fillWidth: true
        text: styleGallery.manageAction ? styleGallery.manageAction.text : ""
        enabled: styleGallery.manageAction && styleGallery.manageAction.enabled
        onClicked: styleGallery.openManager()
    }
}
