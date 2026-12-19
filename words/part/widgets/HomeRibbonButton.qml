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
        readonly property bool hasImage: button.imageSource.toString() !== ""
        readonly property bool hasLabel: button.showLabel && button.text !== ""
        readonly property real contentLeft: button.leading ? 0 : (width - implicitWidth) / 2
        implicitWidth: {
            if (button.dropdown)
                return 10
            const imageWidth = hasImage ? button.imageSize : 0
            const labelWidth = hasLabel ? label.implicitWidth : 0
            return button.stacked ? Math.max(imageWidth, labelWidth)
                : imageWidth + labelWidth + (hasImage && hasLabel ? button.spacing : 0)
        }
        implicitHeight: button.stacked && hasImage && hasLabel
            ? button.imageSize + button.spacing + label.implicitHeight
            : Math.max(hasImage ? button.imageSize : 0, label.implicitHeight)
        opacity: button.enabled ? 1 : 0.45

        Image {
            id: image
            width: button.imageSize
            height: width
            visible: parent.hasImage && !button.dropdown
            source: button.imageSource
            cache: false
            sourceSize: Qt.size(button.imageSize, button.imageSize)
            fillMode: Image.PreserveAspectFit
            x: parent.contentLeft
                + (button.stacked ? (parent.implicitWidth - width) / 2 : 0)
            y: button.stacked ? (parent.height - parent.implicitHeight) / 2
                : (parent.height - height) / 2
        }

        Text {
            id: label
            visible: button.dropdown || parent.hasLabel
            text: button.dropdown ? "\u25be" : button.text
            font: button.font
            color: button.palette.buttonText
            textFormat: Text.PlainText
            x: button.stacked || button.dropdown ? (parent.width - width) / 2
                : parent.contentLeft + (parent.hasImage ? image.width + button.spacing : 0)
            y: button.stacked && parent.hasImage ? image.y + image.height + button.spacing
                : (parent.height - height) / 2
        }
    }
}
