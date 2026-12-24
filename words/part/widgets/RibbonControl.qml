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
            // The custom content paints the label. Some desktop styles also
            // paint the button's text in their native style item.
            readonly property string commandLabel: root.presentation.text || ""
            readonly property bool underIcon: root.presentation.underIcon && commandLabel.length > 0
            readonly property bool hasArtwork: !!root.presentation.icon
            readonly property int artworkWidth: hasArtwork ? Math.round(root.presentation.iconWidth * 0.86) : 0
            readonly property int artworkHeight: hasArtwork ? Math.round(root.presentation.iconHeight * 0.86) : 0
            implicitHeight: Math.max(26, implicitContentHeight + topPadding + bottomPadding,
                                     implicitBackgroundHeight + topInset + bottomInset)
            implicitWidth: Math.max(implicitContentWidth + leftPadding + rightPadding,
                                    implicitBackgroundWidth + leftInset + rightInset)

            contentItem: GridLayout {
                columns: commandButton.underIcon ? 1 : 2
                columnSpacing: commandButton.spacing
                rowSpacing: commandButton.spacing

                Image {
                    objectName: "ribbonArtwork"
                    visible: commandButton.hasArtwork
                    Layout.alignment: Qt.AlignCenter
                    Layout.minimumWidth: commandButton.artworkWidth
                    Layout.minimumHeight: commandButton.artworkHeight
                    Layout.preferredWidth: commandButton.artworkWidth
                    Layout.preferredHeight: commandButton.artworkHeight
                    source: root.presentation.icon
                    sourceSize: Qt.size(root.presentation.iconWidth, root.presentation.iconHeight)
                    fillMode: Image.PreserveAspectFit
                }
                Label {
                    visible: commandButton.commandLabel.length > 0
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignVCenter
                    horizontalAlignment: commandButton.underIcon || !commandButton.hasArtwork ? Text.AlignHCenter : Text.AlignLeft
                    text: commandButton.commandLabel
                    font: commandButton.font
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                }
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
