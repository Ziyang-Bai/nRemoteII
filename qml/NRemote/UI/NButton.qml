// SPDX-License-Identifier: GPL-3.0-only
// Derived from Firebird contributors' QML at f75e590fd43365654ea2bbe6683f15b54e57abfb.
import QtQuick
import QtQuick.Controls

Rectangle {
    id: button

    required property Item eventTarget
    required property int keyCode
    property alias text: label.text
    property string accessibleName: label.text
    property string secondaryText
    property color activeColor: "#555"
    property color backColor: "#223"
    property color fontColor: "#fff"
    property bool modifier: false
    property bool latched: false
    property bool mouseHeld: false
    property bool touchHeld: false
    property bool latchArmed: false
    property int activationKey: 0
    property bool sentDown: false
    property bool clearingInput: false
    readonly property bool held: mouseHeld || touchHeld || activationKey !== 0 || latched
    readonly property bool pressed: eventTarget.pressedKeys.indexOf(keyCode) !== -1

    activeFocusOnTab: true
    border.width: pressed || activeFocus ? 2 : 1
    border.color: activeFocus ? "#68cce0" : "#888"
    radius: 4
    color: pressed || mouseArea.containsMouse ? activeColor : backColor

    Accessible.role: Accessible.Button
    Accessible.name: accessibleName
    Accessible.description: modifier ? qsTr("Hold to modify another key, or right-click to lock or unlock.") : secondaryText
    Accessible.focusable: true
    Accessible.pressed: pressed
    Accessible.checkable: modifier
    Accessible.checked: latched
    Accessible.onPressAction: {
        if (!held) {
            activationKey = Qt.Key_Space
            activationKey = 0
        }
    }
    Accessible.onToggleAction: {
        if (modifier)
            latched = !latched
    }

    ToolTip.visible: modifier && mouseArea.containsMouse
    ToolTip.delay: 600
    ToolTip.text: latched ? qsTr("Locked — right-click to unlock") : qsTr("Hold, or right-click to lock")

    function clearInput(notify) {
        const wasDown = sentDown
        clearingInput = true
        sentDown = false
        mouseHeld = false
        touchHeld = false
        activationKey = 0
        latched = false
        latchArmed = false
        clearingInput = false
        if (notify && wasDown)
            eventTarget.keyUp(keyCode)
    }
    onHeldChanged: {
        if (!clearingInput && held !== sentDown) {
            sentDown = held
            if (held)
                eventTarget.keyDown(keyCode)
            else
                eventTarget.keyUp(keyCode)
        }
    }
    onActiveFocusChanged: {
        if (!activeFocus)
            activationKey = 0
    }
    onEnabledChanged: {
        if (!enabled)
            clearInput(true)
    }
    onVisibleChanged: {
        if (!visible)
            clearInput(true)
    }

    Connections {
        target: button.eventTarget
        function onInputReset() { button.clearInput(true) }
        function onPressedKeysChanged() {
            if (button.sentDown && button.eventTarget.pressedKeys.indexOf(button.keyCode) === -1)
                button.clearInput(false)
        }
    }
    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_Space || event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            event.accepted = true
            if (!event.isAutoRepeat && activationKey === 0)
                activationKey = event.key
        }
    }
    Keys.onReleased: function(event) {
        if (event.key === Qt.Key_Space || event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            event.accepted = true
            if (!event.isAutoRepeat && activationKey === event.key)
                activationKey = 0
        }
    }

    Text {
        id: label
        anchors.fill: parent
        font.pixelSize: height * 0.55
        color: button.fontColor
        font.bold: true
        textFormat: text.indexOf("<sup>") === -1 ? Text.PlainText : Text.RichText
        verticalAlignment: Text.AlignVCenter
        horizontalAlignment: Text.AlignHCenter
    }

    Text {
        anchors.bottom: parent.top
        width: parent.width
        height: 11
        color: "#68cce0"
        text: button.secondaryText
        textFormat: text.indexOf("<sup>") === -1 ? Text.PlainText : Text.RichText
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        font.pixelSize: 9
        font.bold: true
    }

    Rectangle {
        visible: button.latched
        width: 4
        height: 4
        radius: 2
        color: "#68cce0"
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 2
    }

    MouseArea {
        id: mouseArea
        anchors.fill: parent
        acceptedButtons: button.modifier ? Qt.LeftButton | Qt.RightButton : Qt.LeftButton
        hoverEnabled: true
        preventStealing: true
        onPressed: function(mouse) {
            button.forceActiveFocus(Qt.MouseFocusReason)
            if (mouse.button === Qt.LeftButton)
                button.mouseHeld = true
            else
                button.latchArmed = true
        }
        onReleased: function(mouse) {
            if (mouse.button === Qt.LeftButton)
                button.mouseHeld = false
            else if (!containsMouse)
                button.latchArmed = false
        }
        onClicked: function(mouse) {
            if (mouse.button === Qt.RightButton && button.latchArmed) {
                button.latchArmed = false
                button.latched = !button.latched
            }
        }
        onCanceled: {
            button.mouseHeld = false
            button.latchArmed = false
        }
    }

    MultiPointTouchArea {
        anchors.fill: parent
        mouseEnabled: false
        minimumTouchPoints: 1
        maximumTouchPoints: 1
        onPressed: {
            button.forceActiveFocus(Qt.MouseFocusReason)
            button.touchHeld = true
        }
        onReleased: button.touchHeld = false
        onCanceled: button.touchHeld = false
    }
}
