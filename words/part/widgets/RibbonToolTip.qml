// SPDX-License-Identifier: LGPL-2.0-or-later

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window

Loader {
    id: tip
    required property Item anchorItem
    required property string description
    property bool hovered: false

    active: delay.completed && hovered && description.length > 0

    Timer {
        id: delay
        property bool completed: false
        interval: 450
        running: tip.hovered && tip.description.length > 0 && !completed
        onTriggered: completed = true
    }

    onHoveredChanged: {
        if (!hovered)
            delay.completed = false
    }

    sourceComponent: Window {
        id: overlay
        flags: Qt.ToolTip | Qt.WindowTransparentForInput | Qt.WindowDoesNotAcceptFocus
        color: "transparent"
        width: Math.ceil(Math.min(280, message.implicitWidth + 14))
        height: Math.ceil(message.height + 8)

        Component.onCompleted: {
            const point = tip.anchorItem.mapToGlobal(0, tip.anchorItem.height + 5)
            x = Math.max(Screen.virtualX, Math.min(point.x, Screen.virtualX + Screen.width - width))
            y = point.y + height <= Screen.virtualY + Screen.height ? point.y
                : Math.max(Screen.virtualY, point.y - tip.anchorItem.height - height - 10)
            visible = true
        }

        Rectangle {
            anchors.fill: parent
            radius: 4
            color: "#cf20242b"
            border.color: "#38ffffff"

            Text {
                id: message
                x: 7
                y: 4
                width: Math.min(266, implicitWidth)
                color: "#ffffff"
                font.pixelSize: 11
                wrapMode: Text.Wrap
                text: tip.description
                textFormat: Text.PlainText
            }
        }
    }
}
