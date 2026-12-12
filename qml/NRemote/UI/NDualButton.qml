// SPDX-License-Identifier: GPL-3.0-only
// Derived from Firebird contributors' QML at f75e590fd43365654ea2bbe6683f15b54e57abfb.
import QtQuick

Item {
    id: dual
    required property Item eventTarget
    required property int key1
    required property int key2
    property alias text1: button1.text
    property alias text2: button2.text
    property alias topText1: top1.text
    property alias topText2: top2.text
    property alias name1: button1.objectName
    property alias name2: button2.objectName
    property alias accessibleName1: button1.accessibleName
    property alias accessibleName2: button2.accessibleName

    width: 50
    height: 30

    NButton {
        id: button1
        eventTarget: dual.eventTarget
        keyCode: dual.key1
        x: 0
        y: 10
        width: 25
        height: 20
    }

    NButton {
        id: button2
        eventTarget: dual.eventTarget
        keyCode: dual.key2
        x: 25
        y: 10
        width: 25
        height: 20
    }

    Rectangle {
        x: 21
        y: 10
        width: 8
        height: 20
        color: "#223"
        border.width: 1
        border.color: "#888"
    }

    Rectangle {
        x: 21
        y: 11
        width: 8
        height: 18
        color: "#223"
    }

    Text {
        id: top1
        x: 0
        y: -2
        width: 25
        height: 13
        color: "#68cce0"
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        font.pixelSize: 8
        font.bold: true
        textFormat: text.indexOf("<sup>") === -1 ? Text.PlainText : Text.RichText
    }

    Text {
        id: top2
        x: 25
        y: -2
        width: 25
        height: 13
        color: "#68cce0"
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        font.pixelSize: 8
        font.bold: true
        textFormat: text.indexOf("<sup>") === -1 ? Text.PlainText : Text.RichText
    }
}
