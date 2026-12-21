// SPDX-License-Identifier: LGPL-2.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import QtQuick.Templates as Templates

RowLayout {
    id: root
    readonly property var presentation: ribbonControl.state
    readonly property real minimumRibbonHeight: presentation.input ? implicitHeight
        : presentation.underIcon || presentation.presetTile ? 54 : 26
    width: implicitWidth
    spacing: 0
    enabled: presentation.enabled

    component LayoutButtonBackground: Rectangle {
        required property Templates.AbstractButton control
        radius: 6
        border.color: control.activeFocus || control.checked ? control.palette.highlight : control.palette.midlight
        color: {
            const opacity = control.down || control.checked ? 0.22 : control.hovered ? 0.12 : 0
            const accent = control.palette.highlight
            return Qt.tint(control.palette.base, Qt.rgba(accent.r, accent.g, accent.b, opacity))
        }
    }

    Loader {
        id: controlLoader
        Layout.fillWidth: true
        Layout.fillHeight: true
        sourceComponent: root.presentation.input ? field : root.presentation.checkbox ? check
            : root.presentation.radio ? radio : root.presentation.presetTile ? preset : button
    }

    Component {
        id: field
        TextField {
            text: root.presentation.text
            placeholderText: root.presentation.placeholder
            readOnly: root.presentation.readOnly
            echoMode: root.presentation.echoMode
            maximumLength: root.presentation.maximumLength
            validator: root.presentation.validator
            Accessible.name: root.presentation.label || root.presentation.tooltip || placeholderText
            selectByMouse: true
            onTextEdited: ribbonControl.editText(text)
            onAccepted: ribbonControl.acceptText()
            onEditingFinished: ribbonControl.finishEditing()
        }
    }

    Component {
        id: check
        CheckBox {
            text: root.presentation.text
            checked: root.presentation.checked
            onClicked: ribbonControl.activate()
        }
    }

    Component {
        id: radio
        RadioButton {
            text: root.presentation.text
            checked: root.presentation.checked
            onClicked: ribbonControl.activate()
        }
    }

    Component {
        id: preset
        Basic.Button {
            id: tile
            flat: true
            text: root.presentation.text
            Accessible.name: root.presentation.label || root.presentation.tooltip
            hoverEnabled: true
            background: LayoutButtonBackground { control: tile }
            onClicked: ribbonControl.activate()
            contentItem: ColumnLayout {
                spacing: 2
                Image {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredHeight: root.presentation.iconHeight
                    Layout.preferredWidth: root.presentation.iconWidth
                    fillMode: Image.PreserveAspectFit
                    source: root.presentation.icon
                    sourceSize: Qt.size(root.presentation.iconWidth, root.presentation.iconHeight)
                }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideRight
                    text: tile.text + " \u2304"
                }
            }
        }
    }

    Component {
        id: button
        Button {
            id: commandButton
            flat: true
            text: root.presentation.text
            display: !root.presentation.text ? AbstractButton.IconOnly
                : root.presentation.underIcon ? AbstractButton.TextUnderIcon : AbstractButton.TextBesideIcon
            icon.source: root.presentation.icon
            readonly property real preferredIconScale: 0.86
            readonly property real iconScale: {
                const labelHeight = display === AbstractButton.TextUnderIcon && text ? labelMeasure.implicitHeight + spacing : 0
                const availableHeight = Math.max(0, root.height - topPadding - bottomPadding - labelHeight)
                const labelWidth = display === AbstractButton.TextBesideIcon && text ? labelMeasure.implicitWidth + spacing : 0
                const availableWidth = Math.max(0, width - leftPadding - rightPadding - labelWidth)
                const scaleByHeight = root.presentation.iconHeight > 0 ? availableHeight / root.presentation.iconHeight : 1
                const scaleByWidth = root.presentation.iconWidth > 0 ? availableWidth / root.presentation.iconWidth : 1
                return Math.max(0, Math.min(preferredIconScale, scaleByHeight, scaleByWidth))
            }
            icon.width: root.presentation.iconWidth * iconScale
            icon.height: root.presentation.iconHeight * iconScale
            icon.color: "transparent"
            implicitHeight: {
                const labelHeight = labelMeasure.implicitHeight
                const iconHeight = icon.source.toString() ? root.presentation.iconHeight * preferredIconScale : 0
                const contentHeight = display === AbstractButton.TextUnderIcon
                    ? iconHeight + labelHeight + (iconHeight && labelHeight ? spacing : 0)
                    : Math.max(iconHeight, labelHeight)
                return Math.max(26, contentHeight + 12)
            }
            implicitWidth: {
                const iconWidth = icon.source.toString() ? root.presentation.iconWidth * preferredIconScale : 0
                const labelWidth = labelMeasure.implicitWidth
                const contentWidth = display === AbstractButton.TextBesideIcon
                    ? iconWidth + labelWidth + (iconWidth && labelWidth ? spacing : 0)
                    : Math.max(iconWidth, labelWidth)
                return Math.max(implicitBackgroundWidth + leftInset + rightInset,
                                implicitContentWidth + leftPadding + rightPadding,
                                contentWidth + leftPadding + rightPadding)
            }
            Text {
                id: labelMeasure
                visible: false
                font: commandButton.font
                text: commandButton.text
                textFormat: Text.PlainText
            }
            checkable: root.presentation.checkable
            checked: root.presentation.checked
            Accessible.name: root.presentation.label || root.presentation.tooltip
            hoverEnabled: true
            Component.onCompleted: {
                if (root.presentation.layoutControl)
                    background = layoutBackground.createObject(commandButton, { "control": commandButton })
            }
            onClicked: {
                if (root.presentation.hasMenu && root.presentation.menuOnly)
                    ribbonControl.openMenu()
                else
                    ribbonControl.activate()
            }
        }
    }

    Component {
        id: layoutBackground
        LayoutButtonBackground {}
    }

    Button {
        id: menuButton
        Layout.fillHeight: true
        visible: root.presentation.hasMenu && !root.presentation.menuOnly
        flat: true
        text: "⌄"
        Accessible.name: qsTr("%1 options").arg(root.presentation.label || root.presentation.tooltip)
        onClicked: ribbonControl.openMenu()
    }

    RibbonToolTip {
        anchorItem: root
        hovered: (controlLoader.item && controlLoader.item.hovered && !controlLoader.item.pressed)
            || (menuButton.visible && menuButton.hovered && !menuButton.pressed)
        description: root.presentation.tooltip || ""
    }
}
