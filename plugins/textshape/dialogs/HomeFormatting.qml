// SPDX-License-Identifier: LGPL-2.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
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

        Basic.TextField {
            id: input
            Layout.fillWidth: true
            Layout.preferredHeight: 26
            topPadding: 2
            bottomPadding: 2
            leftPadding: 7
            rightPadding: 4
            font.pixelSize: 12
            background: Rectangle {
                radius: 4
                color: input.palette.base
                border.color: input.activeFocus ? input.palette.highlight : input.palette.mid
            }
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

        WordsRibbon.HomeRibbonButton {
            dropdown: true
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

                WordsRibbon.HomeRibbonButton {
                    id: commandButton
                    dropdown: entry.commandState.hasMenu && entry.commandState.menuOnly
                    text: entry.commandState.text
                    imageSource: entry.commandState.icon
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

                WordsRibbon.HomeRibbonButton {
                    visible: entry.commandState.hasMenu && !entry.commandState.menuOnly
                    Layout.preferredWidth: 16
                    padding: 0
                    dropdown: true
                    Accessible.name: entry.commandState.label
                    onClicked: entry.openMenu()
                }
            }
        }
    }
}
