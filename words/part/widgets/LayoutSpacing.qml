// SPDX-License-Identifier: LGPL-2.0-or-later

import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

Basic.Pane {
    padding: 12
    background: Rectangle {
        color: parent.palette.window
        radius: 8
    }

    contentItem: GridLayout {
        columns: 2
        columnSpacing: 16
        rowSpacing: 6

        Basic.Label {
            text: layoutIndentTitle
            font.bold: true
        }
        Basic.Label {
            text: layoutSpacingTitle
            font.bold: true
        }

        Repeater {
            model: [2, 0, 3, 1]

            RowLayout {
                required property int modelData
                readonly property var field: layoutSpacingFields[modelData]
                Layout.fillWidth: true
                spacing: 8

                Basic.Label {
                    Layout.fillWidth: true
                    text: parent.field.accessibleName
                }

                Basic.SpinBox {
                    id: input
                    readonly property var field: parent.field
                    Layout.minimumWidth: 114
                    Accessible.name: field.accessibleName
                    editable: true
                    enabled: field.enabled
                    from: Math.round(field.minimum * 100)
                    to: Math.round(field.maximum * 100)
                    stepSize: Math.round(field.singleStep * 100)
                    value: Math.round(field.value * 100)
                    textFromValue: (value, locale) => Number(value / 100).toLocaleString(locale, "f", 2) + field.suffix
                    valueFromText: (text, locale) => {
                        const numberText = text.endsWith(field.suffix) ? text.slice(0, -field.suffix.length) : text
                        try {
                            return Math.round(Number.fromLocaleString(locale, numberText.trim()) * 100)
                        } catch (error) {
                            return input.value
                        }
                    }
                    validator: null
                    onValueModified: field.value = value / 100
                }
            }
        }
    }
}
