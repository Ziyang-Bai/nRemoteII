// SPDX-License-Identifier: GPL-3.0-only
import QtQuick
import QtTest
import NRemote.UI

Item {
    id: fixture
    width: 530
    height: 680
    property var events: []

    Keypad {
        id: keypad
        onKeyDown: function(key) {
            fixture.events = fixture.events.concat([["down", key]])
            if (pressedKeys.indexOf(key) === -1)
                pressedKeys = pressedKeys.concat([key])
        }
        onKeyUp: function(key) {
            fixture.events = fixture.events.concat([["up", key]])
            pressedKeys = pressedKeys.filter(function(value) { return value !== key })
        }
    }

    Item { id: focusSink }
    SignalSpy { id: touchSpy; target: keypad; signalName: "touchpadChanged" }

    TestCase {
        name: "Keypad"
        when: windowShown

        function button(name) {
            const item = findChild(keypad, "key" + name)
            verify(item !== null, "Missing key " + name)
            return item
        }

        function lastTouch() {
            verify(touchSpy.count > 0)
            return Array.prototype.slice.call(touchSpy.signalArguments[touchSpy.count - 1])
        }

        function init() {
            keypad.visible = true
            keypad.enabled = true
            keypad.width = 265
            keypad.height = 340
            keypad.resetInput()
            keypad.pressedKeys = []
            keypad.forceActiveFocus()
            fixture.events = []
            touchSpy.clear()
        }

        function cleanup() {
            keypad.resetInput()
            keypad.pressedKeys = []
        }

        function test_mouseIdentity_data() {
            return [
                { tag: "zero", name: "Num0", code: RemoteKey.Num0 },
                { tag: "one", name: "Num1", code: RemoteKey.Num1 },
                { tag: "two", name: "Num2", code: RemoteKey.Num2 },
                { tag: "three", name: "Num3", code: RemoteKey.Num3 },
                { tag: "four", name: "Num4", code: RemoteKey.Num4 },
                { tag: "five", name: "Num5", code: RemoteKey.Num5 },
                { tag: "six", name: "Num6", code: RemoteKey.Num6 },
                { tag: "seven", name: "Num7", code: RemoteKey.Num7 },
                { tag: "eight", name: "Num8", code: RemoteKey.Num8 },
                { tag: "nine", name: "Num9", code: RemoteKey.Num9 },
                { tag: "enter", name: "Enter", code: RemoteKey.Enter },
                { tag: "return", name: "Return", code: RemoteKey.Return },
                { tag: "dual-left", name: "Power", code: RemoteKey.Power },
                { tag: "dual-right", name: "Square", code: RemoteKey.Square },
                { tag: "touchpad-up", name: "Up", code: RemoteKey.Up },
                { tag: "touchpad-down", name: "Down", code: RemoteKey.Down },
                { tag: "touchpad-left", name: "Left", code: RemoteKey.Left },
                { tag: "touchpad-right", name: "Right", code: RemoteKey.Right },
                { tag: "alphabet", name: "A", code: RemoteKey.A }
            ]
        }

        function test_mouseIdentity(data) {
            const key = button(data.name)
            mousePress(key, key.width / 2, key.height / 2)
            compare(fixture.events, [["down", data.code]])
            compare(key.pressed, true)
            mouseRelease(key, key.width / 2, key.height / 2)
            compare(fixture.events, [["down", data.code], ["up", data.code]])
            compare(key.pressed, false)
        }

        function test_mouseReleaseOutside() {
            const key = button("Num7")
            mousePress(key, key.width / 2, key.height / 2)
            mouseMove(key, key.width + 15, key.height + 15)
            mouseRelease(key, key.width + 15, key.height + 15)
            compare(fixture.events, [["down", RemoteKey.Num7], ["up", RemoteKey.Num7]])
            compare(key.pressed, false)
        }

        function test_mouseCancellation() {
            const key = button("Num7")
            mousePress(key, key.width / 2, key.height / 2)
            key.enabled = false
            compare(fixture.events, [["down", RemoteKey.Num7], ["up", RemoteKey.Num7]])
            mouseRelease(key, key.width / 2, key.height / 2)
            key.enabled = true
            compare(fixture.events, [["down", RemoteKey.Num7], ["up", RemoteKey.Num7]])
            compare(key.pressed, false)
            mouseClick(key, key.width / 2, key.height / 2)
            compare(fixture.events.slice(2), [["down", RemoteKey.Num7], ["up", RemoteKey.Num7]])
        }

        function test_keyboardActivation_data() {
            return [
                { tag: "space", activation: Qt.Key_Space },
                { tag: "return", activation: Qt.Key_Return },
                { tag: "keypad-enter", activation: Qt.Key_Enter }
            ]
        }

        function test_keyboardActivation(data) {
            const key = button("Num7")
            key.forceActiveFocus()
            verify(key.activeFocus)
            keyPress(data.activation)
            compare(fixture.events, [["down", RemoteKey.Num7]])
            compare(key.pressed, true)
            keyRelease(data.activation)
            compare(fixture.events, [["down", RemoteKey.Num7], ["up", RemoteKey.Num7]])
            compare(key.pressed, false)
        }

        function test_keyboardFocusLoss() {
            const key = button("Num7")
            key.forceActiveFocus()
            keyPress(Qt.Key_Space)
            focusSink.forceActiveFocus()
            compare(fixture.events, [["down", RemoteKey.Num7], ["up", RemoteKey.Num7]])
            keyRelease(Qt.Key_Space)
            compare(key.pressed, false)
            compare(fixture.events, [["down", RemoteKey.Num7], ["up", RemoteKey.Num7]])
        }

        function test_tabNavigationDoesNotPressCalculatorTab() {
            const key = button("Num7")
            key.forceActiveFocus()
            keyClick(Qt.Key_Tab)
            verify(!key.activeFocus)
            compare(fixture.events, [])
            keyClick(Qt.Key_Backtab)
            verify(key.activeFocus)
            compare(fixture.events, [])
        }

        function test_accessibleGlyphs_data() {
            return [
                { tag: "templates", name: "Template", label: "Templates", code: RemoteKey.Template },
                { tag: "catalog", name: "Catalog", label: "Catalog", code: RemoteKey.Catalog },
                { tag: "flag", name: "Flag", label: "Flag", code: RemoteKey.Flag },
                { tag: "up", name: "Up", label: "Up", code: RemoteKey.Up },
                { tag: "down", name: "Down", label: "Down", code: RemoteKey.Down },
                { tag: "left", name: "Left", label: "Left", code: RemoteKey.Left },
                { tag: "right", name: "Right", label: "Right", code: RemoteKey.Right },
                { tag: "click", name: "Click", label: "Touchpad click", code: RemoteKey.Click }
            ]
        }

        function test_accessibleGlyphs(data) {
            const key = button(data.name)
            compare(key.Accessible.role, Accessible.Button)
            compare(key.Accessible.name, data.label)
            key.forceActiveFocus()
            keyClick(Qt.Key_Space)
            compare(fixture.events, [["down", data.code], ["up", data.code]])
        }

        function test_accessibleClickAction() {
            const key = button("Click")
            key.Accessible.pressAction()
            compare(fixture.events, [["down", RemoteKey.Click], ["up", RemoteKey.Click]])
            compare(touchSpy.count, 2)
            compare(Array.prototype.slice.call(touchSpy.signalArguments[0]), [0.5, 0.5, true, true])
            compare(lastTouch(), [0.5, 0.5, false, false])
        }

        function test_resetDuringRightClickDoesNotLatch() {
            const ctrl = button("Control")
            mousePress(ctrl, ctrl.width / 2, ctrl.height / 2, Qt.RightButton)
            keypad.resetInput()
            mouseRelease(ctrl, ctrl.width / 2, ctrl.height / 2, Qt.RightButton)
            verify(!ctrl.latched)
            compare(fixture.events, [])
            compare(keypad.pressedKeys, [])
        }

        function test_modifierLatchAndSecondKey() {
            const ctrl = button("Control")
            const seven = button("Num7")
            mouseClick(ctrl, ctrl.width / 2, ctrl.height / 2, Qt.RightButton)
            verify(ctrl.latched)
            compare(ctrl.Accessible.checked, true)
            mouseClick(seven, seven.width / 2, seven.height / 2)
            compare(fixture.events, [["down", RemoteKey.Control], ["down", RemoteKey.Num7], ["up", RemoteKey.Num7]])
            compare(keypad.pressedKeys, [RemoteKey.Control])
            mouseClick(ctrl, ctrl.width / 2, ctrl.height / 2, Qt.RightButton)
            compare(fixture.events[3], ["up", RemoteKey.Control])
            verify(!ctrl.latched)
            compare(keypad.pressedKeys, [])
        }

        function test_modifierTouchHoldAndSecondKey() {
            const ctrl = button("Control")
            const seven = button("Num7")
            const touch = touchEvent(keypad)
            touch.press(0, ctrl, ctrl.width / 2, ctrl.height / 2).commit()
            touch.stationary(0).press(1, seven, seven.width / 2, seven.height / 2).commit()
            compare(fixture.events, [["down", RemoteKey.Control], ["down", RemoteKey.Num7]])
            touch.stationary(0).release(1, seven, seven.width / 2, seven.height / 2).commit()
            compare(keypad.pressedKeys, [RemoteKey.Control])
            touch.release(0, ctrl, ctrl.width / 2, ctrl.height / 2).commit()
            compare(fixture.events, [["down", RemoteKey.Control], ["down", RemoteKey.Num7], ["up", RemoteKey.Num7], ["up", RemoteKey.Control]])
            compare(keypad.pressedKeys, [])
        }

        function test_resetReleasesLatchAndMouseOnce() {
            const ctrl = button("Control")
            const seven = button("Num7")
            mouseClick(ctrl, ctrl.width / 2, ctrl.height / 2, Qt.RightButton)
            mousePress(seven, seven.width / 2, seven.height / 2)
            keypad.resetInput()
            compare(keypad.pressedKeys, [])
            verify(!ctrl.latched)
            const released = fixture.events.filter(function(event) { return event[0] === "up" }).map(function(event) { return event[1] })
            compare(released.sort(), [RemoteKey.Control, RemoteKey.Num7].sort())
            const afterReset = fixture.events.slice()
            mouseRelease(seven, seven.width / 2, seven.height / 2)
            compare(fixture.events, afterReset)
        }

        function test_externalClearUnlocksModifier() {
            const shift = button("Shift")
            mouseClick(shift, shift.width / 2, shift.height / 2, Qt.RightButton)
            keypad.pressedKeys = []
            verify(!shift.latched)
            verify(!shift.pressed)
            fixture.events = []
            mouseClick(shift, shift.width / 2, shift.height / 2)
            compare(fixture.events, [["down", RemoteKey.Shift], ["up", RemoteKey.Shift]])
        }

        function test_touchpadDrag() {
            const pad = findChild(keypad, "touchpad")
            const surface = findChild(keypad, "touchpadSurface")
            mousePress(surface, 8, 8)
            let state = lastTouch()
            fuzzyCompare(state[0], 8 / pad.width, 0.001)
            fuzzyCompare(state[1], 8 / pad.height, 0.001)
            compare(state.slice(2), [true, false])
            mouseMove(surface, pad.width + 10, pad.height + 10)
            compare(lastTouch(), [1, 1, true, false])
            mouseRelease(surface, pad.width + 10, pad.height + 10)
            compare(lastTouch(), [1, 1, false, false])
            compare(fixture.events, [])
        }

        function test_touchpadTap() {
            const pad = findChild(keypad, "touchpad")
            const surface = findChild(keypad, "touchpadSurface")
            mousePress(surface, 8, 8)
            mouseRelease(surface, 8, 8)
            compare(lastTouch().slice(2), [true, true])
            tryCompare(pad, "contact", false)
            compare(lastTouch().slice(2), [false, false])
        }

        function test_touchpadHold() {
            const pad = findChild(keypad, "touchpad")
            const surface = findChild(keypad, "touchpadSurface")
            mousePress(surface, 8, 8)
            tryCompare(pad, "down", true)
            compare(lastTouch().slice(2), [true, true])
            mouseRelease(surface, 8, 8)
            compare(lastTouch().slice(2), [false, false])
        }

        function test_touchpadCancellationStopsTimers() {
            const pad = findChild(keypad, "touchpad")
            const surface = findChild(keypad, "touchpadSurface")
            mousePress(surface, 8, 8)
            keypad.visible = false
            compare(lastTouch().slice(2), [false, false])
            mouseRelease(surface, 8, 8)
            wait(250)
            compare(pad.contact, false)
            compare(pad.down, false)
            compare(lastTouch().slice(2), [false, false])
        }

        function test_touchpadClickKey() {
            const key = button("Click")
            mousePress(key, key.width / 2, key.height / 2)
            compare(fixture.events, [["down", RemoteKey.Click]])
            compare(lastTouch(), [0.5, 0.5, true, true])
            mouseRelease(key, key.width / 2, key.height / 2)
            compare(fixture.events, [["down", RemoteKey.Click], ["up", RemoteKey.Click]])
            compare(lastTouch(), [0.5, 0.5, false, false])
        }

        function test_scaledKeyIdentity() {
            keypad.width = 530
            keypad.height = 680
            const seven = button("Num7")
            mouseClick(seven, seven.width / 2, seven.height / 2)
            compare(fixture.events, [["down", RemoteKey.Num7], ["up", RemoteKey.Num7]])
        }
    }
}
