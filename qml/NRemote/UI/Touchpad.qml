// SPDX-License-Identifier: GPL-3.0-only
// Derived from Firebird contributors' QML at f75e590fd43365654ea2bbe6683f15b54e57abfb.
import QtQuick
import NRemote.UI

Rectangle {
    id: pad
    required property Item eventTarget
    objectName: "touchpad"
    width: 119
    height: 78
    color: "#222"
    radius: 10
    border.width: 2
    border.color: "#abc2c7"

    property real positionX: 0.5
    property real positionY: 0.5
    property bool contact: false
    property bool down: false
    property bool pointerHeld: false
    property real originX: 0
    property real originY: 0

    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Touchpad")
    Accessible.description: qsTr("Drag the surface to move. Tap or hold to click. Arrow buttons and the center button can also be focused and activated with Space or Enter.")

    function submit(x, y, touching, pressing) {
        const nx = Math.max(0, Math.min(1, x))
        const ny = Math.max(0, Math.min(1, y))
        if (positionX === nx && positionY === ny && contact === touching && down === pressing)
            return
        positionX = nx
        positionY = ny
        contact = touching
        down = pressing
        eventTarget.touchpadChanged(nx, ny, touching, pressing)
    }

    function resetInput() {
        holdTimer.stop()
        tapTimer.stop()
        pointerHeld = false
        submit(positionX, positionY, false, false)
    }

    Connections {
        target: pad.eventTarget
        function onInputReset() { pad.resetInput() }
    }

    MouseArea {
        id: surface
        objectName: "touchpadSurface"
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton
        preventStealing: true

        onPressed: function(mouse) {
            tapTimer.stop()
            pad.pointerHeld = true
            pad.originX = mouse.x
            pad.originY = mouse.y
            pad.submit(mouse.x / width, mouse.y / height, true, false)
            holdTimer.restart()
        }
        onPositionChanged: function(mouse) {
            if (!pad.pointerHeld)
                return
            if (Math.abs(mouse.x - pad.originX) > 5 || Math.abs(mouse.y - pad.originY) > 5)
                holdTimer.stop()
            pad.submit(mouse.x / width, mouse.y / height, true, pad.down)
        }
        onReleased: {
            pad.pointerHeld = false
            if (holdTimer.running) {
                holdTimer.stop()
                pad.submit(pad.positionX, pad.positionY, true, true)
                tapTimer.restart()
            } else {
                pad.submit(pad.positionX, pad.positionY, false, false)
            }
        }
        onCanceled: pad.resetInput()
    }

    Timer {
        id: holdTimer
        interval: 200
        onTriggered: pad.submit(pad.positionX, pad.positionY, true, true)
    }

    Timer {
        id: tapTimer
        interval: 100
        onTriggered: pad.submit(pad.positionX, pad.positionY, false, false)
    }

    Rectangle {
        x: pad.positionX * pad.width - width / 2
        y: pad.positionY * pad.height - height / 2
        width: 10
        height: 10
        radius: 5
        visible: pad.contact
        color: pad.down ? "#b3edf200" : "#b38080ff"
    }

    NButton {
        objectName: "keyUp"
        eventTarget: pad.eventTarget
        keyCode: RemoteKey.Up
        accessibleName: qsTr("Up")
        text: "▴"
        x: (pad.width - width) / 2
        y: 3
        width: 24
        height: 16
        backColor: "#222"
    }
    NButton {
        objectName: "keyDown"
        eventTarget: pad.eventTarget
        keyCode: RemoteKey.Down
        accessibleName: qsTr("Down")
        text: "▾"
        x: (pad.width - width) / 2
        y: pad.height - height - 3
        width: 24
        height: 16
        backColor: "#222"
    }
    NButton {
        objectName: "keyLeft"
        eventTarget: pad.eventTarget
        keyCode: RemoteKey.Left
        accessibleName: qsTr("Left")
        text: "◂"
        x: 3
        y: (pad.height - height) / 2
        width: 20
        height: 22
        backColor: "#222"
    }
    NButton {
        objectName: "keyRight"
        eventTarget: pad.eventTarget
        keyCode: RemoteKey.Right
        accessibleName: qsTr("Right")
        text: "▸"
        x: pad.width - width - 3
        y: (pad.height - height) / 2
        width: 20
        height: 22
        backColor: "#222"
    }
    NButton {
        id: clickButton
        objectName: "keyClick"
        eventTarget: pad.eventTarget
        keyCode: RemoteKey.Click
        accessibleName: qsTr("Touchpad click")
        text: "●"
        x: (pad.width - width) / 2
        y: (pad.height - height) / 2
        width: 35
        height: 35
        radius: 8
        backColor: "#222"
    }

    Connections {
        target: clickButton
        function onHeldChanged() {
            if (clickButton.held)
                pad.submit(0.5, 0.5, true, true)
            else
                pad.submit(pad.positionX, pad.positionY, false, false)
        }
    }
}
