// SPDX-License-Identifier: LGPL-2.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "qrc:/calligra/words/widgets" as WordsRibbon

ColumnLayout {
    width: implicitWidth
    height: implicitHeight
    spacing: 3

    component FontPicker: RowLayout {
        id: field
        property var picker
        property alias validator: input.validator

        visible: !!picker
        enabled: picker ? picker.enabled : false
        spacing: 0

        function openChoices() {
            const anchor = field.mapToItem(null, 0, height)
            picker.openMenu(anchor.x, anchor.y, width)
        }

        TextField {
            id: input
            Layout.fillWidth: true
            Layout.preferredHeight: 26
            topPadding: 2
            bottomPadding: 2
            leftPadding: 7
            rightPadding: 4
            font.pixelSize: 12
            text: field.picker ? field.picker.currentText : ""
            Accessible.name: field.picker ? field.picker.label : ""
            selectByMouse: true
            onAccepted: field.picker.apply(text)
            Keys.onDownPressed: event => {
                field.openChoices()
                event.accepted = true
            }
            Connections {
                target: field.picker
                function onChanged() { input.text = field.picker.currentText }
            }
        }

        Button {
            text: "\u25be"
            Layout.preferredWidth: 20
            Layout.preferredHeight: 26
            padding: 0
            font.pixelSize: 12
            Accessible.name: field.picker ? qsTr("Show %1 choices").arg(field.picker.label) : ""
            onClicked: field.openChoices()
        }
    }

    RowLayout {
        visible: !!fontFamilyPicker || !!fontSizePicker
        Layout.fillWidth: true
        spacing: 4

        FontPicker {
            picker: fontFamilyPicker
            Layout.fillWidth: true
            Layout.preferredWidth: 132
        }

        FontPicker {
            picker: fontSizePicker
            Layout.preferredWidth: 56
            validator: DoubleValidator {
                bottom: 2
                top: 999
                decimals: 1
            }
        }
    }

    GridLayout {
        id: commands
        Layout.fillWidth: true
        columnSpacing: 2
        rowSpacing: 2

        Repeater {
            model: formattingButtons

            delegate: RowLayout {
                id: entry
                required property var modelData
                readonly property var commandState: modelData.state

                Layout.row: commandState.row
                Layout.column: commandState.column
                Layout.alignment: Qt.AlignLeft
                spacing: 0
                visible: commandState.visible
                enabled: commandState.enabled

                function openMenu() {
                    const anchor = mapToItem(null, 0, height)
                    modelData.openMenu(anchor.x, anchor.y)
                }

                Button {
                    id: commandButton
                    flat: true
                    Layout.preferredWidth: Math.max(27, implicitContentWidth + 8)
                    Layout.preferredHeight: 25
                    padding: 3
                    font.pixelSize: 12
                    text: entry.commandState.hasMenu && entry.commandState.menuOnly
                        ? "\u25be" : entry.commandState.text
                    icon.source: entry.commandState.icon
                    icon.width: 18
                    icon.height: 18
                    icon.color: "transparent"
                    checkable: entry.commandState.checkable
                    checked: entry.commandState.checked
                    Accessible.name: entry.commandState.label
                    WordsRibbon.RibbonToolTip {
                        anchorItem: commandButton
                        hovered: commandButton.hovered && !commandButton.pressed
                        description: entry.commandState.tooltip
                    }
                    onClicked: {
                        if (entry.commandState.hasMenu && entry.commandState.menuOnly)
                            entry.openMenu()
                        else
                            entry.modelData.activate()
                    }
                }

                Button {
                    visible: entry.commandState.hasMenu && !entry.commandState.menuOnly
                    Layout.preferredWidth: 16
                    Layout.preferredHeight: 25
                    padding: 0
                    font.pixelSize: 12
                    flat: true
                    text: "\u25be"
                    Accessible.name: entry.commandState.label
                    onClicked: entry.openMenu()
                }
            }
        }
    }
}
