// SPDX-License-Identifier: LGPL-2.0-or-later

import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import QtQuick.Templates as Templates

Basic.Pane {
    padding: 8
    background: Rectangle {
        color: parent.palette.window
        radius: 8
    }

    contentItem: GridLayout {
        columns: layoutBreaks ? 1 : Math.min(4, layoutPresets.length)
        rowSpacing: 5
        columnSpacing: 5

        Repeater {
            model: layoutPresets

            Basic.Button {
                id: preset
                required property var modelData
                Layout.fillWidth: true
                Layout.minimumWidth: layoutBreaks ? 144 : 96
                Layout.minimumHeight: layoutBreaks ? 34 : 72
                text: modelData.command.text
                hoverEnabled: true
                display: layoutBreaks ? Templates.AbstractButton.TextBesideIcon : Templates.AbstractButton.TextUnderIcon
                icon.source: modelData.image
                icon.color: "transparent"
                icon.width: layoutBreaks ? 20 : 76
                icon.height: layoutBreaks ? 20 : 42
                background: Rectangle {
                    readonly property color accent: preset.palette.highlight
                    radius: 6
                    color: Qt.tint(preset.palette.base,
                                   Qt.rgba(accent.r, accent.g, accent.b, preset.down ? 0.24 : preset.hovered ? 0.12 : 0))
                    border.color: preset.activeFocus ? preset.palette.highlight : preset.palette.midlight
                }
                onClicked: modelData.command.trigger()
            }
        }
    }
}
