// SPDX-License-Identifier: LGPL-2.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

GridLayout {
    rows: 2
    width: implicitWidth
    height: implicitHeight
    columnSpacing: 3
    rowSpacing: 0

    Repeater {
        model: homeCommands

        delegate: RowLayout {
            id: entry
            required property var modelData
            readonly property var command: modelData.command
            readonly property var menuCommand: modelData.menuCommand

            spacing: 0
            visible: command && command.visible
            enabled: command && command.enabled
            Layout.row: modelData.row
            Layout.column: modelData.column
            Layout.rowSpan: modelData.large ? 2 : 1
            Layout.fillHeight: true
            Layout.alignment: Qt.AlignLeft

            Button {
                id: commandButton
                Layout.fillHeight: true
                flat: true
                text: entry.modelData.label
                display: entry.modelData.large ? AbstractButton.TextUnderIcon
                    : entry.modelData.showLabel ? AbstractButton.TextBesideIcon
                    : AbstractButton.IconOnly
                icon.source: entry.modelData.iconUrl
                icon.width: entry.modelData.large ? 32 : 18
                icon.height: entry.modelData.large ? 32 : 18
                icon.color: "transparent"
                checkable: entry.command && entry.command.checkable
                checked: entry.command && entry.command.checked
                RibbonToolTip {
                    anchorItem: commandButton
                    hovered: commandButton.hovered && !commandButton.pressed
                    description: entry.command ? entry.command.toolTip : ""
                }
                onClicked: entry.command.trigger()
            }

            Button {
                Layout.fillHeight: true
                flat: true
                visible: !!entry.menuCommand
                text: "⌄"
                Accessible.name: entry.modelData.label
                onClicked: entry.menuCommand.trigger()
            }
        }
    }
}
