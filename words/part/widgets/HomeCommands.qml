// SPDX-License-Identifier: LGPL-2.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

GridLayout {
    rows: homeCommandRows
    width: implicitWidth
    height: implicitHeight
    columnSpacing: 4
    rowSpacing: rows == 3 ? 1 : 3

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
            Layout.rowSpan: modelData.large ? homeCommandRows : 1
            Layout.fillWidth: homeCommandSingleColumn
            Layout.alignment: Qt.AlignLeft | Qt.AlignTop

            HomeRibbonButton {
                id: commandButton
                Layout.preferredWidth: entry.modelData.large ? Math.max(54, implicitWidth) : implicitWidth
                Layout.preferredHeight: homeCommandRows == 3 && !entry.modelData.large ? 24 : implicitHeight
                Layout.fillWidth: homeCommandSingleColumn
                text: entry.modelData.label
                stacked: entry.modelData.large
                showLabel: entry.modelData.large || entry.modelData.showLabel
                leading: homeCommandSingleColumn
                imageSource: entry.modelData.iconUrl
                imageSize: entry.modelData.large ? 24 : 18
                checkable: entry.command && entry.command.checkable
                checked: entry.command && entry.command.checked
                RibbonToolTip {
                    anchorItem: commandButton
                    hovered: commandButton.hovered && !commandButton.pressed
                    description: entry.command ? entry.command.toolTip : ""
                }
                onClicked: entry.command.trigger()
            }

            HomeRibbonButton {
                Layout.preferredWidth: 17
                Layout.preferredHeight: homeCommandRows == 3 && !entry.modelData.large ? 24 : implicitHeight
                padding: 0
                visible: !!entry.menuCommand
                dropdown: true
                Accessible.name: entry.modelData.label
                onClicked: entry.menuCommand.trigger()
            }
        }
    }
}
