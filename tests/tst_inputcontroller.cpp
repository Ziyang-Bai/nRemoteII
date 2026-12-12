// SPDX-License-Identifier: GPL-3.0-only
#include "core/inputcontroller.h"

#include <QKeyEvent>
#include <QSignalSpy>
#include <QTest>

using nremote::InputController;
using nremote::InputSource;
using nremote::RemoteKeyCode;

class InputControllerTest : public QObject
{
    Q_OBJECT

signals:
    void transition(nremote::RemoteKeyCode key, bool down);

private:
    void watchTransitions(InputController &input)
    {
        connect(&input, &InputController::keyPressed, this, [this](RemoteKeyCode key) {
            emit transition(key, true);
        });
        connect(&input, &InputController::keyReleased, this, [this](RemoteKeyCode key) {
            emit transition(key, false);
        });
    }

    static QVariantList event(RemoteKeyCode key, bool down)
    {
        return {QVariant::fromValue(key), down};
    }

private slots:
    void pressRelease()
    {
        InputController input;
        watchTransitions(input);
        QSignalSpy transitions(this, &InputControllerTest::transition);
        QSignalSpy changed(&input, &InputController::pressedKeysChanged);

        input.setKeyState(RemoteKeyCode::Num7, true, InputSource::Virtual);
        QVERIFY(input.isPressed(RemoteKeyCode::Num7));
        QCOMPARE(input.pressedKeys(), QVariantList{QVariant(static_cast<int>(RemoteKeyCode::Num7))});
        QCOMPARE(changed.size(), 1);

        input.setKeyState(RemoteKeyCode::Num7, false, InputSource::Virtual);
        QVERIFY(!input.isPressed(RemoteKeyCode::Num7));
        QVERIFY(input.pressedKeys().isEmpty());
        QCOMPARE(changed.size(), 2);
        QCOMPARE(transitions.size(), 2);
        QCOMPARE(transitions.at(0), event(RemoteKeyCode::Num7, true));
        QCOMPARE(transitions.at(1), event(RemoteKeyCode::Num7, false));
    }

    void overlappingSources_data()
    {
        QTest::addColumn<bool>("virtualFirst");
        QTest::newRow("release-virtual-first") << true;
        QTest::newRow("release-keyboard-first") << false;
    }

    void overlappingSources()
    {
        QFETCH(bool, virtualFirst);
        InputController input;
        watchTransitions(input);
        QSignalSpy transitions(this, &InputControllerTest::transition);
        QSignalSpy changed(&input, &InputController::pressedKeysChanged);
        const auto first = virtualFirst ? InputSource::Virtual : InputSource::Keyboard;
        const auto second = virtualFirst ? InputSource::Keyboard : InputSource::Virtual;

        input.setKeyState(RemoteKeyCode::Control, true, first);
        input.setKeyState(RemoteKeyCode::Control, true, second);
        input.setKeyState(RemoteKeyCode::Control, false, first);
        QVERIFY(input.isPressed(RemoteKeyCode::Control));
        QCOMPARE(input.pressedKeys(), QVariantList{QVariant(static_cast<int>(RemoteKeyCode::Control))});
        QCOMPARE(transitions.size(), 1);
        QCOMPARE(changed.size(), 1);

        input.setKeyState(RemoteKeyCode::Control, false, second);
        QVERIFY(!input.isPressed(RemoteKeyCode::Control));
        QCOMPARE(transitions.size(), 2);
        QCOMPARE(transitions.at(0), event(RemoteKeyCode::Control, true));
        QCOMPARE(transitions.at(1), event(RemoteKeyCode::Control, false));
        QCOMPARE(changed.size(), 2);
    }

    void duplicates()
    {
        InputController input;
        watchTransitions(input);
        QSignalSpy transitions(this, &InputControllerTest::transition);
        QSignalSpy changed(&input, &InputController::pressedKeysChanged);

        input.setKeyState(RemoteKeyCode::A, false, InputSource::Keyboard);
        input.setKeyState(RemoteKeyCode::A, true, InputSource::Keyboard);
        input.setKeyState(RemoteKeyCode::A, true, InputSource::Keyboard);
        input.setKeyState(RemoteKeyCode::A, false, InputSource::Virtual);
        QVERIFY(input.isPressed(RemoteKeyCode::A));
        input.setKeyState(RemoteKeyCode::A, false, InputSource::Keyboard);
        input.setKeyState(RemoteKeyCode::A, false, InputSource::Keyboard);

        QCOMPARE(transitions.size(), 2);
        QCOMPARE(transitions.at(0), event(RemoteKeyCode::A, true));
        QCOMPARE(transitions.at(1), event(RemoteKeyCode::A, false));
        QCOMPARE(changed.size(), 2);
    }

    void repeat()
    {
        InputController input;
        QSignalSpy pressed(&input, &InputController::keyPressed);
        QSignalSpy released(&input, &InputController::keyReleased);
        QSignalSpy repeated(&input, &InputController::keyRepeated);
        QSignalSpy changed(&input, &InputController::pressedKeysChanged);

        input.repeatKey(RemoteKeyCode::Left);
        input.setKeyState(RemoteKeyCode::Left, true, InputSource::Keyboard);
        input.repeatKey(RemoteKeyCode::Left);
        input.repeatKey(RemoteKeyCode::Right);
        input.repeatKey(RemoteKeyCode::Left);
        QCOMPARE(repeated.size(), 2);
        QCOMPARE(repeated.at(0), QVariantList({QVariant::fromValue(RemoteKeyCode::Left)}));
        QCOMPARE(repeated.at(1), QVariantList({QVariant::fromValue(RemoteKeyCode::Left)}));
        QCOMPARE(pressed.size(), 1);
        QCOMPARE(changed.size(), 1);
        QVERIFY(input.isPressed(RemoteKeyCode::Left));

        input.setKeyState(RemoteKeyCode::Left, false, InputSource::Keyboard);
        input.repeatKey(RemoteKeyCode::Left);
        QCOMPARE(repeated.size(), 2);
        QCOMPARE(released.size(), 1);
        QCOMPARE(released.at(0), QVariantList({QVariant::fromValue(RemoteKeyCode::Left)}));
    }

    void releaseAll()
    {
        InputController input;
        watchTransitions(input);
        QSignalSpy transitions(this, &InputControllerTest::transition);
        QSignalSpy changed(&input, &InputController::pressedKeysChanged);
        QSignalSpy repeated(&input, &InputController::keyRepeated);

        input.setKeyState(RemoteKeyCode::Z, true, InputSource::Keyboard);
        input.setKeyState(RemoteKeyCode::Shift, true, InputSource::Virtual);
        input.setKeyState(RemoteKeyCode::Control, true, InputSource::Keyboard);
        input.setKeyState(RemoteKeyCode::Shift, true, InputSource::Keyboard);
        QCOMPARE(input.pressedKeys(), QVariantList({static_cast<int>(RemoteKeyCode::Control),
                                                  static_cast<int>(RemoteKeyCode::Shift),
                                                  static_cast<int>(RemoteKeyCode::Z)}));

        input.releaseAll();
        QVERIFY(input.pressedKeys().isEmpty());
        QVERIFY(!input.isPressed(RemoteKeyCode::Control));
        QVERIFY(!input.isPressed(RemoteKeyCode::Shift));
        QVERIFY(!input.isPressed(RemoteKeyCode::Z));
        QCOMPARE(transitions.size(), 6);
        QCOMPARE(transitions.at(0), event(RemoteKeyCode::Z, true));
        QCOMPARE(transitions.at(1), event(RemoteKeyCode::Shift, true));
        QCOMPARE(transitions.at(2), event(RemoteKeyCode::Control, true));
        QCOMPARE(transitions.at(3), event(RemoteKeyCode::Control, false));
        QCOMPARE(transitions.at(4), event(RemoteKeyCode::Shift, false));
        QCOMPARE(transitions.at(5), event(RemoteKeyCode::Z, false));
        QCOMPARE(changed.size(), 4);

        input.releaseAll();
        input.repeatKey(RemoteKeyCode::Shift);
        input.setKeyState(RemoteKeyCode::Shift, false, InputSource::Keyboard);
        input.setKeyState(RemoteKeyCode::Shift, false, InputSource::Virtual);
        QCOMPARE(transitions.size(), 6);
        QCOMPARE(changed.size(), 4);
        QVERIFY(repeated.isEmpty());

        input.setKeyState(RemoteKeyCode::Shift, true, InputSource::Virtual);
        input.setKeyState(RemoteKeyCode::Shift, false, InputSource::Virtual);
        QVERIFY(!input.isPressed(RemoteKeyCode::Shift));
        QCOMPARE(transitions.size(), 8);
        QCOMPARE(transitions.at(6), event(RemoteKeyCode::Shift, true));
        QCOMPARE(transitions.at(7), event(RemoteKeyCode::Shift, false));
    }

    void keyMapping_data()
    {
        QTest::addColumn<int>("key");
        QTest::addColumn<Qt::KeyboardModifiers>("modifiers");
        QTest::addColumn<RemoteKeyCode>("expected");
        struct Binding {
            const char *name;
            Qt::Key key;
            Qt::KeyboardModifiers modifiers;
            RemoteKeyCode expected;
        };
        const Binding bindings[] = {
            {"escape", Qt::Key_Escape, Qt::NoModifier, RemoteKeyCode::Escape},
            {"tab", Qt::Key_Tab, Qt::NoModifier, RemoteKeyCode::Tab},
            {"backtab", Qt::Key_Backtab, Qt::ShiftModifier, RemoteKeyCode::Tab},
            {"menu", Qt::Key_Menu, Qt::NoModifier, RemoteKeyCode::Menu},
            {"scratchpad", Qt::Key_F1, Qt::NoModifier, RemoteKeyCode::Scratchpad},
            {"doc", Qt::Key_F2, Qt::NoModifier, RemoteKeyCode::Doc},
            {"menu-f3", Qt::Key_F3, Qt::NoModifier, RemoteKeyCode::Menu},
            {"main-return", Qt::Key_Return, Qt::NoModifier, RemoteKeyCode::Enter},
            {"keypad-enter", Qt::Key_Enter, Qt::KeypadModifier, RemoteKeyCode::Enter},
            {"separate-return", Qt::Key_Return, Qt::AltModifier, RemoteKeyCode::Return},
            {"separate-keypad-return", Qt::Key_Enter, Qt::AltModifier | Qt::KeypadModifier,
             RemoteKeyCode::Return},
            {"backspace", Qt::Key_Backspace, Qt::NoModifier, RemoteKeyCode::Delete},
            {"delete", Qt::Key_Delete, Qt::NoModifier, RemoteKeyCode::Delete},
            {"control", Qt::Key_Control, Qt::ControlModifier, RemoteKeyCode::Control},
            {"shift", Qt::Key_Shift, Qt::ShiftModifier, RemoteKeyCode::Shift},
            {"home", Qt::Key_Home, Qt::NoModifier, RemoteKeyCode::Home},
            {"up", Qt::Key_Up, Qt::NoModifier, RemoteKeyCode::Up},
            {"down", Qt::Key_Down, Qt::NoModifier, RemoteKeyCode::Down},
            {"left", Qt::Key_Left, Qt::NoModifier, RemoteKeyCode::Left},
            {"right", Qt::Key_Right, Qt::NoModifier, RemoteKeyCode::Right},
            {"click", Qt::Key_End, Qt::NoModifier, RemoteKeyCode::Click},
            {"dot", Qt::Key_Period, Qt::KeypadModifier, RemoteKeyCode::Dot},
            {"negate", Qt::Key_Minus, Qt::AltModifier, RemoteKeyCode::Negate},
            {"equals", Qt::Key_Equal, Qt::NoModifier, RemoteKeyCode::Equals},
            {"trig", Qt::Key_Backslash, Qt::NoModifier, RemoteKeyCode::Trig},
            {"power", Qt::Key_AsciiCircum, Qt::ShiftModifier, RemoteKeyCode::Power},
            {"square", Qt::Key_At, Qt::ShiftModifier, RemoteKeyCode::Square},
            {"exp", Qt::Key_BracketLeft, Qt::NoModifier, RemoteKeyCode::Exp},
            {"ten-power", Qt::Key_BracketRight, Qt::NoModifier, RemoteKeyCode::TenPower},
            {"left-paren", Qt::Key_ParenLeft, Qt::ShiftModifier, RemoteKeyCode::LeftParen},
            {"right-paren", Qt::Key_ParenRight, Qt::ShiftModifier, RemoteKeyCode::RightParen},
            {"variable", Qt::Key_Insert, Qt::NoModifier, RemoteKeyCode::Variable},
            {"template", Qt::Key_Semicolon, Qt::NoModifier, RemoteKeyCode::Template},
            {"catalog", Qt::Key_Apostrophe, Qt::NoModifier, RemoteKeyCode::Catalog},
            {"multiply", Qt::Key_Asterisk, Qt::KeypadModifier, RemoteKeyCode::Multiply},
            {"divide", Qt::Key_Slash, Qt::KeypadModifier, RemoteKeyCode::Divide},
            {"plus", Qt::Key_Plus, Qt::ShiftModifier, RemoteKeyCode::Plus},
            {"minus", Qt::Key_Minus, Qt::NoModifier, RemoteKeyCode::Minus},
            {"underscore", Qt::Key_Underscore, Qt::ShiftModifier, RemoteKeyCode::Minus},
            {"ee", Qt::Key_Less, Qt::ShiftModifier, RemoteKeyCode::EE},
            {"punctuation", Qt::Key_Question, Qt::ShiftModifier, RemoteKeyCode::Punctuation},
            {"pi", Qt::Key_Bar, Qt::ShiftModifier, RemoteKeyCode::Pi},
            {"flag", Qt::Key_Greater, Qt::ShiftModifier, RemoteKeyCode::Flag},
            {"comma", Qt::Key_Comma, Qt::NoModifier, RemoteKeyCode::Comma},
            {"space", Qt::Key_Space, Qt::NoModifier, RemoteKeyCode::Space}
        };
        for (const auto &binding : bindings)
            QTest::newRow(binding.name) << static_cast<int>(binding.key) << binding.modifiers
                                        << binding.expected;
    }

    void keyMapping()
    {
        QFETCH(int, key);
        QFETCH(Qt::KeyboardModifiers, modifiers);
        QFETCH(RemoteKeyCode, expected);
        const QKeyEvent event(QEvent::KeyPress, key, modifiers);
        const auto mapped = nremote::keyForEvent(event);
        QVERIFY(mapped.has_value());
        QCOMPARE(*mapped, expected);
    }

    void digitsAndLetters()
    {
        for (int digit = 0; digit < 10; ++digit) {
            for (const auto modifiers : {Qt::NoModifier, Qt::KeypadModifier}) {
                const QKeyEvent event(QEvent::KeyPress, Qt::Key_0 + digit, modifiers);
                const auto mapped = nremote::keyForEvent(event);
                QVERIFY(mapped.has_value());
                QCOMPARE(*mapped, static_cast<RemoteKeyCode>(static_cast<int>(RemoteKeyCode::Num0)
                                                             + digit));
            }
        }
        for (int letter = 0; letter < 26; ++letter) {
            for (const auto modifiers : {Qt::NoModifier, Qt::ShiftModifier}) {
                const QKeyEvent event(QEvent::KeyPress, Qt::Key_A + letter, modifiers);
                const auto mapped = nremote::keyForEvent(event);
                QVERIFY(mapped.has_value());
                QCOMPARE(*mapped, static_cast<RemoteKeyCode>(static_cast<int>(RemoteKeyCode::A)
                                                             + letter));
            }
        }
    }

    void unknownKey()
    {
        for (const auto key : {Qt::Key_unknown, Qt::Key_F12, Qt::Key_Alt}) {
            const QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier);
            QVERIFY(!nremote::keyForEvent(event).has_value());
        }
    }

    void keyNames()
    {
        QCOMPARE(nremote::keyName(RemoteKeyCode::Num7), QStringLiteral("7"));
        QCOMPARE(nremote::keyName(RemoteKeyCode::Control), QStringLiteral("Control"));
        QCOMPARE(nremote::keyName(RemoteKeyCode::Return), QStringLiteral("Return"));
        QCOMPARE(nremote::keyName(RemoteKeyCode::Z), QStringLiteral("Z"));
    }
};

QTEST_GUILESS_MAIN(InputControllerTest)
#include "tst_inputcontroller.moc"
