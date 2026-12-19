// SPDX-License-Identifier: LGPL-2.0-or-later

import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.Button {
    id: button
    property url imageSource
    property int imageSize: 18
    property bool stacked: false
    property bool showLabel: true
    property bool dropdown: false
    property bool leading: false

    padding: 4
    spacing: 4
    hoverEnabled: true
    font.pixelSize: 12
    Accessible.name: text

    implicitWidth: Math.max(28, implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: stacked ? 62 : 28

    background: Rectangle {
        radius: 4
        readonly property color accent: button.palette.highlight
        readonly property real tint: button.down ? 0.24 : button.checked ? 0.16 : button.hovered ? 0.11 : 0
        color: Qt.tint(button.palette.window, Qt.rgba(accent.r, accent.g, accent.b, tint))
        border.color: button.visualFocus || button.checked ? accent : "transparent"
    }

    contentItem: Item {
        implicitWidth: contents.implicitWidth
        implicitHeight: contents.implicitHeight
        opacity: button.enabled ? 1 : 0.45

        Grid {
            id: contents
            x: button.leading ? 0 : (parent.width - width) / 2
            anchors.verticalCenter: parent.verticalCenter
            columns: button.stacked ? 1 : 2
            spacing: button.spacing
            horizontalItemAlignment: Grid.AlignHCenter
            verticalItemAlignment: Grid.AlignVCenter

            Image {
                width: button.imageSize
                height: width
                visible: !button.dropdown && button.imageSource.toString() !== ""
                source: button.imageSource
                cache: false
                sourceSize: Qt.size(button.imageSize, button.imageSize)
                fillMode: Image.PreserveAspectFit
            }

            Text {
                visible: button.dropdown || (button.showLabel && button.text !== "")
                text: button.dropdown ? "\u25be" : button.text
                font: button.font
                color: button.palette.buttonText
                textFormat: Text.PlainText
            }
        }
    }
}
