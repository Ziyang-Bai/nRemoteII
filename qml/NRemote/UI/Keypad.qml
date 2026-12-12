// SPDX-License-Identifier: GPL-3.0-only
// Derived from Firebird contributors' QML at f75e590fd43365654ea2bbe6683f15b54e57abfb.
import QtQuick
import QtQuick.Layouts
import NRemote.UI

FocusScope {
    id: root
    width: 265
    height: 340
    implicitWidth: 265
    implicitHeight: 340
    focus: true

    property var pressedKeys: []
    signal keyDown(int key)
    signal keyUp(int key)
    signal touchpadChanged(real x, real y, bool contact, bool down)
    signal inputReset()

    function resetInput() {
        inputReset()
    }

    onActiveFocusChanged: {
        if (!activeFocus)
            resetInput()
    }
    onVisibleChanged: {
        if (!visible)
            resetInput()
    }
    onEnabledChanged: {
        if (!enabled)
            resetInput()
    }

    Rectangle {
        id: layout
        width: 265
        height: 340
        scale: Math.min(root.width / width, root.height / height)
        transformOrigin: Item.TopLeft
        x: (root.width - width * scale) / 2
        y: (root.height - height * scale) / 2
        color: "#444"

        Rectangle {
            width: parent.width
            height: 90
            color: "#111"
        }

        Column {
            x: 5
            y: 6
            spacing: 10
            NBigButton { objectName: "keyEscape"; eventTarget: root; keyCode: RemoteKey.Escape; width: 33; text: "esc"; accessibleName: qsTr("Escape") }
            NBigButton { objectName: "keyScratchpad"; eventTarget: root; keyCode: RemoteKey.Scratchpad; width: 33; text: "pad"; accessibleName: qsTr("Scratchpad"); secondaryText: "save" }
            NBigButton { objectName: "keyTab"; eventTarget: root; keyCode: RemoteKey.Tab; width: 33; text: "tab"; accessibleName: qsTr("Tab") }
        }

        Column {
            x: 227
            y: 6
            spacing: 10
            NBigButton { objectName: "keyHome"; eventTarget: root; keyCode: RemoteKey.Home; width: 33; text: "⌂on"; accessibleName: qsTr("Home / on") }
            NBigButton { objectName: "keyDoc"; eventTarget: root; keyCode: RemoteKey.Doc; width: 33; text: "doc"; accessibleName: qsTr("Document"); secondaryText: "+page" }
            NBigButton { objectName: "keyMenu"; eventTarget: root; keyCode: RemoteKey.Menu; width: 33; text: "menu"; accessibleName: qsTr("Menu"); secondaryText: "context" }
        }

        Touchpad {
            eventTarget: root
            x: 73
            y: 6
            width: 119
            height: 78
        }

        NBigButton {
            objectName: "keyControl"
            eventTarget: root
            keyCode: RemoteKey.Control
            x: 5
            y: 102
            width: 33
            text: "ctrl"
            accessibleName: qsTr("Control")
            modifier: true
            activeColor: "#cce"
            backColor: "#bbf"
            fontColor: "#222"
        }

        NBigButton {
            objectName: "keyDelete"
            eventTarget: root
            keyCode: RemoteKey.Delete
            x: 227
            y: 102
            width: 33
            text: "del"
            accessibleName: qsTr("Delete")
            secondaryText: "clear"
        }

        GridLayout {
            x: 73
            y: 102
            width: 119
            height: 140
            columns: 3
            rowSpacing: 10
            columnSpacing: 10

            NBigButton { objectName: "keyShift"; eventTarget: root; keyCode: RemoteKey.Shift; width: 33; text: "shift"; accessibleName: qsTr("Shift"); secondaryText: "CAPS"; modifier: true }
            NBigButton { objectName: "keyVariable"; eventTarget: root; keyCode: RemoteKey.Variable; width: 33; text: "var"; accessibleName: qsTr("Variable"); secondaryText: "sto→"; Layout.column: 2 }
            NNumButton { objectName: "keyNum7"; eventTarget: root; keyCode: RemoteKey.Num7; text: "7" }
            NNumButton { objectName: "keyNum8"; eventTarget: root; keyCode: RemoteKey.Num8; text: "8" }
            NNumButton { objectName: "keyNum9"; eventTarget: root; keyCode: RemoteKey.Num9; text: "9" }
            NNumButton { objectName: "keyNum4"; eventTarget: root; keyCode: RemoteKey.Num4; text: "4" }
            NNumButton { objectName: "keyNum5"; eventTarget: root; keyCode: RemoteKey.Num5; text: "5" }
            NNumButton { objectName: "keyNum6"; eventTarget: root; keyCode: RemoteKey.Num6; text: "6" }
            NNumButton { objectName: "keyNum1"; eventTarget: root; keyCode: RemoteKey.Num1; text: "1" }
            NNumButton { objectName: "keyNum2"; eventTarget: root; keyCode: RemoteKey.Num2; text: "2" }
            NNumButton { objectName: "keyNum3"; eventTarget: root; keyCode: RemoteKey.Num3; text: "3" }
            NNumButton { objectName: "keyNum0"; eventTarget: root; keyCode: RemoteKey.Num0; text: "0" }
            NNumButton { objectName: "keyDot"; eventTarget: root; keyCode: RemoteKey.Dot; text: "."; accessibleName: qsTr("Decimal point"); secondaryText: "capture" }
            NNumButton { objectName: "keyNegate"; eventTarget: root; keyCode: RemoteKey.Negate; text: "(-)"; accessibleName: qsTr("Negate"); secondaryText: "ans" }
        }

        Column {
            x: 5
            y: 122
            NDualButton { eventTarget: root; key1: RemoteKey.Equals; key2: RemoteKey.Trig; name1: "keyEquals"; name2: "keyTrig"; text1: "="; text2: "trig"; accessibleName1: qsTr("Equals"); accessibleName2: qsTr("Trigonometry"); topText1: "|≠≥>"; topText2: "?" }
            NDualButton { eventTarget: root; key1: RemoteKey.Power; key2: RemoteKey.Square; name1: "keyPower"; name2: "keySquare"; text1: "^"; text2: "x<sup>2</sup>"; accessibleName1: qsTr("Power"); accessibleName2: qsTr("Square"); topText1: "ⁿ√x"; topText2: "√" }
            NDualButton { eventTarget: root; key1: RemoteKey.Exp; key2: RemoteKey.TenPower; name1: "keyExp"; name2: "keyTenPower"; text1: "e<sup>x</sup>"; text2: "10<sup>x</sup>"; accessibleName1: qsTr("Exponential"); accessibleName2: qsTr("Ten to the power"); topText1: "ln"; topText2: "log" }
            NDualButton { eventTarget: root; key1: RemoteKey.LeftParen; key2: RemoteKey.RightParen; name1: "keyLeftParen"; name2: "keyRightParen"; text1: "("; text2: ")"; accessibleName1: qsTr("Left parenthesis"); accessibleName2: qsTr("Right parenthesis"); topText1: "[ ]"; topText2: "{ }" }
        }

        Column {
            x: 210
            y: 122
            NDualButton { eventTarget: root; key1: RemoteKey.Template; key2: RemoteKey.Catalog; name1: "keyTemplate"; name2: "keyCatalog"; text1: "▦"; text2: "▤"; accessibleName1: qsTr("Templates"); accessibleName2: qsTr("Catalog"); topText1: ":="; topText2: "∞β°" }
            NDualButton { eventTarget: root; key1: RemoteKey.Multiply; key2: RemoteKey.Divide; name1: "keyMultiply"; name2: "keyDivide"; text1: "×"; text2: "÷"; accessibleName1: qsTr("Multiply"); accessibleName2: qsTr("Divide"); topText1: "\"□\""; topText2: "÷" }
            NDualButton { eventTarget: root; key1: RemoteKey.Plus; key2: RemoteKey.Minus; name1: "keyPlus"; name2: "keyMinus"; text1: "+"; text2: "‒"; accessibleName1: qsTr("Plus"); accessibleName2: qsTr("Minus"); topText1: "☼+"; topText2: "☼−" }
        }

        NButton {
            objectName: "keyEnter"
            eventTarget: root
            keyCode: RemoteKey.Enter
            x: 210
            y: 222
            width: 50
            height: 20
            text: "enter"
            accessibleName: qsTr("Enter")
            secondaryText: "≈"
        }

        GridLayout {
            x: 5
            y: 253
            width: 255
            height: 83
            columns: 9
            rowSpacing: 0
            columnSpacing: 10

            NAlphaButton { objectName: "keyEE"; eventTarget: root; keyCode: RemoteKey.EE; width: 21; text: "EE"; accessibleName: qsTr("Scientific exponent") }
            NAlphaButton { objectName: "keyA"; eventTarget: root; keyCode: RemoteKey.A; text: "A" }
            NAlphaButton { objectName: "keyB"; eventTarget: root; keyCode: RemoteKey.B; text: "B" }
            NAlphaButton { objectName: "keyC"; eventTarget: root; keyCode: RemoteKey.C; text: "C" }
            NAlphaButton { objectName: "keyD"; eventTarget: root; keyCode: RemoteKey.D; text: "D" }
            NAlphaButton { objectName: "keyE"; eventTarget: root; keyCode: RemoteKey.E; text: "E" }
            NAlphaButton { objectName: "keyF"; eventTarget: root; keyCode: RemoteKey.F; text: "F" }
            NAlphaButton { objectName: "keyG"; eventTarget: root; keyCode: RemoteKey.G; text: "G" }
            NAlphaButton { objectName: "keyPunctuation"; eventTarget: root; keyCode: RemoteKey.Punctuation; width: 21; text: "?!▸"; accessibleName: qsTr("Punctuation") }
            NAlphaButton { objectName: "keyPi"; eventTarget: root; keyCode: RemoteKey.Pi; width: 21; text: "π▸"; accessibleName: qsTr("Pi and symbols") }
            NAlphaButton { objectName: "keyH"; eventTarget: root; keyCode: RemoteKey.H; text: "H" }
            NAlphaButton { objectName: "keyI"; eventTarget: root; keyCode: RemoteKey.I; text: "I" }
            NAlphaButton { objectName: "keyJ"; eventTarget: root; keyCode: RemoteKey.J; text: "J" }
            NAlphaButton { objectName: "keyK"; eventTarget: root; keyCode: RemoteKey.K; text: "K" }
            NAlphaButton { objectName: "keyL"; eventTarget: root; keyCode: RemoteKey.L; text: "L" }
            NAlphaButton { objectName: "keyM"; eventTarget: root; keyCode: RemoteKey.M; text: "M" }
            NAlphaButton { objectName: "keyN"; eventTarget: root; keyCode: RemoteKey.N; text: "N" }
            NAlphaButton { objectName: "keyFlag"; eventTarget: root; keyCode: RemoteKey.Flag; width: 21; text: "⚑"; accessibleName: qsTr("Flag") }
            NAlphaButton { objectName: "keyComma"; eventTarget: root; keyCode: RemoteKey.Comma; width: 21; text: ","; accessibleName: qsTr("Comma") }
            NAlphaButton { objectName: "keyO"; eventTarget: root; keyCode: RemoteKey.O; text: "O" }
            NAlphaButton { objectName: "keyP"; eventTarget: root; keyCode: RemoteKey.P; text: "P" }
            NAlphaButton { objectName: "keyQ"; eventTarget: root; keyCode: RemoteKey.Q; text: "Q" }
            NAlphaButton { objectName: "keyR"; eventTarget: root; keyCode: RemoteKey.R; text: "R" }
            NAlphaButton { objectName: "keyS"; eventTarget: root; keyCode: RemoteKey.S; text: "S" }
            NAlphaButton { objectName: "keyT"; eventTarget: root; keyCode: RemoteKey.T; text: "T" }
            NAlphaButton { objectName: "keyU"; eventTarget: root; keyCode: RemoteKey.U; text: "U" }
            NAlphaButton { objectName: "keyReturn"; eventTarget: root; keyCode: RemoteKey.Return; width: 21; text: "↵"; accessibleName: qsTr("Return") }
            Item { width: 15; height: 15 }
            NAlphaButton { objectName: "keyV"; eventTarget: root; keyCode: RemoteKey.V; text: "V" }
            NAlphaButton { objectName: "keyW"; eventTarget: root; keyCode: RemoteKey.W; text: "W" }
            NAlphaButton { objectName: "keyX"; eventTarget: root; keyCode: RemoteKey.X; text: "X" }
            NAlphaButton { objectName: "keyY"; eventTarget: root; keyCode: RemoteKey.Y; text: "Y" }
            NAlphaButton { objectName: "keyZ"; eventTarget: root; keyCode: RemoteKey.Z; text: "Z" }
            NAlphaButton { objectName: "keySpace"; eventTarget: root; keyCode: RemoteKey.Space; text: "space"; accessibleName: qsTr("Space"); Layout.fillWidth: true; Layout.columnSpan: 2 }
        }
    }
}
