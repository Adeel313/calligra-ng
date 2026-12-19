// SPDX-License-Identifier: LGPL-2.0-or-later

import QtQuick
import QtQuick.Controls

ListView {
    id: choices
    implicitWidth: 84
    implicitHeight: Math.min(Math.max(count, 1), 10) * 26
    width: implicitWidth
    height: implicitHeight
    clip: true
    model: fontChoices.items
    keyNavigationEnabled: true
    Accessible.name: fontChoices.label

    delegate: ItemDelegate {
        required property string modelData
        required property int index
        width: choices.width
        height: 26
        text: modelData
        highlighted: index === choices.currentIndex
        onClicked: fontChoices.apply(modelData)
    }
    ScrollBar.vertical: ScrollBar {}
    Keys.onReturnPressed: {
        if (currentIndex >= 0)
            fontChoices.apply(model[currentIndex])
    }
    Keys.onEscapePressed: fontChoices.closeMenu()
    Connections {
        target: fontChoices
        function onOpened() {
            choices.currentIndex = Math.max(0, choices.model.indexOf(fontChoices.currentText))
            choices.positionViewAtIndex(choices.currentIndex, ListView.Contain)
            choices.forceActiveFocus()
        }
    }
}
