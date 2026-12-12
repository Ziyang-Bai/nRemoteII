// SPDX-License-Identifier: GPL-3.0-only
#include "widgets/virtualkeypad.h"

#include <QApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPushButton>
#include <QQuickItem>
#include <QSignalSpy>
#include <QtTest>

#include <memory>

using namespace nremote;

class VirtualKeypadTest : public QObject {
    Q_OBJECT

private slots:
    void init()
    {
        keypad = std::make_unique<VirtualKeypad>();
        QCOMPARE(keypad->status(), QQuickWidget::Ready);
        keypad->resize(530, 680);
        keypad->show();
        QVERIFY(QTest::qWaitForWindowExposed(keypad.get()));
        QApplication::setActiveWindow(keypad.get());
        keypad->setFocus();
        keypad->rootObject()->forceActiveFocus();
        QTRY_VERIFY(keypad->hasFocus());
    }

    void cleanup()
    {
        keypad.reset();
    }

    void physicalKeysAfterToolbarClick()
    {
        QPushButton button(keypad.get());
        button.show();
        button.setFocus(Qt::MouseFocusReason);
        QTRY_VERIFY(button.hasFocus());
        auto *input = keypad->inputController();
        QTest::keyPress(&button, Qt::Key_Down);
        QVERIFY(input->isPressed(RemoteKeyCode::Down));
        QTest::keyRelease(keypad.get(), Qt::Key_Down);
        QVERIFY(!input->isPressed(RemoteKeyCode::Down));

        QLineEdit field(keypad.get());
        field.show();
        field.setFocus();
        QTRY_VERIFY(field.hasFocus());
        QTest::keyClicks(&field, "abc");
        QCOMPARE(field.text(), QStringLiteral("abc"));
        QVERIFY(input->pressedKeys().isEmpty());
    }

    void physicalKeysReachController()
    {
        auto *input = keypad->inputController();
        QSignalSpy pressed(input, &InputController::keyPressed);
        QSignalSpy released(input, &InputController::keyReleased);
        QTest::keyPress(keypad.get(), Qt::Key_Control);
        QTest::keyPress(keypad.get(), Qt::Key_A);
        QCOMPARE(pressed.size(), 2);
        QCOMPARE(qvariant_cast<RemoteKeyCode>(pressed.at(0).at(0)), RemoteKeyCode::Control);
        QCOMPARE(qvariant_cast<RemoteKeyCode>(pressed.at(1).at(0)), RemoteKeyCode::A);
        QTest::keyRelease(keypad.get(), Qt::Key_A);
        QVERIFY(input->isPressed(RemoteKeyCode::Control));
        QTest::keyRelease(keypad.get(), Qt::Key_Control);
        QCOMPARE(released.size(), 2);
        QVERIFY(input->pressedKeys().isEmpty());
    }

    void overlappingMouseAndKeyboard()
    {
        auto *input = keypad->inputController();
        QSignalSpy pressed(input, &InputController::keyPressed);
        QSignalSpy released(input, &InputController::keyReleased);
        auto *button = keypad->rootObject()->findChild<QQuickItem *>(QStringLiteral("keyNum7"));
        QVERIFY(button);
        const QPoint point = button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint();
        QTest::keyPress(keypad.get(), Qt::Key_7);
        QTest::mousePress(keypad.get(), Qt::LeftButton, Qt::NoModifier, point);
        QCOMPARE(pressed.size(), 1);
        QTest::keyRelease(keypad.get(), Qt::Key_7);
        QVERIFY(input->isPressed(RemoteKeyCode::Num7));
        QCOMPARE(released.size(), 0);
        QTest::mouseRelease(keypad.get(), Qt::LeftButton, Qt::NoModifier, point);
        QTRY_COMPARE(released.size(), 1);
        QCOMPARE(qvariant_cast<RemoteKeyCode>(released.at(0).at(0)), RemoteKeyCode::Num7);
    }

    void mouseHoldThenPhysicalEnter()
    {
        auto *input = keypad->inputController();
        QSignalSpy repeated(input, &InputController::keyRepeated);
        auto *button = keypad->rootObject()->findChild<QQuickItem *>(QStringLiteral("keyNum7"));
        QVERIFY(button);
        const QPoint point = button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint();
        QTest::mousePress(keypad.get(), Qt::LeftButton, Qt::NoModifier, point);
        QTRY_VERIFY(!repeated.isEmpty());
        QCOMPARE(qvariant_cast<RemoteKeyCode>(repeated.first().at(0)), RemoteKeyCode::Num7);
        QTest::mouseRelease(keypad.get(), Qt::LeftButton, Qt::NoModifier, point);
        QTest::keyPress(keypad.get(), Qt::Key_Return);
        QVERIFY(input->isPressed(RemoteKeyCode::Enter));
        QVERIFY(!input->isPressed(RemoteKeyCode::Num7));
        QTest::keyRelease(keypad.get(), Qt::Key_Return);
        QVERIFY(input->pressedKeys().isEmpty());
    }

    void centerClickIsOneKey()
    {
        auto *input = keypad->inputController();
        QSignalSpy pressed(input, &InputController::keyPressed);
        QSignalSpy released(input, &InputController::keyReleased);
        auto *button = keypad->rootObject()->findChild<QQuickItem *>(QStringLiteral("keyClick"));
        QVERIFY(button);
        const QPoint point = button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint();
        QTest::mouseClick(keypad.get(), Qt::LeftButton, Qt::NoModifier, point);
        QCOMPARE(pressed.size(), 1);
        QCOMPARE(qvariant_cast<RemoteKeyCode>(pressed.first().at(0)), RemoteKeyCode::Click);
        QCOMPARE(released.size(), 1);
        QVERIFY(input->pressedKeys().isEmpty());
    }

    void dragChangesDirectionAndReleases()
    {
        auto *input = keypad->inputController();
        const auto touch = [this](double x, double y, bool contact) {
            QVERIFY(QMetaObject::invokeMethod(keypad->rootObject(), "touchpadChanged",
                                              x, y, contact, false));
        };
        touch(0.1, 0.1, true);
        QVERIFY(input->pressedKeys().isEmpty());
        touch(0.8, 0.1, true);
        QVERIFY(input->isPressed(RemoteKeyCode::Right));
        touch(0.8, 0.9, true);
        QVERIFY(!input->isPressed(RemoteKeyCode::Right));
        QVERIFY(input->isPressed(RemoteKeyCode::Down));
        touch(0.8, 0.9, false);
        QVERIFY(input->pressedKeys().isEmpty());
    }

    void focusLossReleasesModifiers()
    {
        auto *input = keypad->inputController();
        QSignalSpy released(input, &InputController::keyReleased);
        QTest::keyPress(keypad.get(), Qt::Key_Control);
        QTest::keyPress(keypad.get(), Qt::Key_Shift);
        QEvent deactivate(QEvent::WindowDeactivate);
        QCoreApplication::sendEvent(keypad.get(), &deactivate);
        QVERIFY(input->pressedKeys().isEmpty());
        QCOMPARE(released.size(), 2);
        QTest::keyRelease(keypad.get(), Qt::Key_Control);
        QTest::keyRelease(keypad.get(), Qt::Key_Shift);
        QCOMPARE(released.size(), 2);
    }

    void autoRepeatKeepsKeyHeld()
    {
        auto *input = keypad->inputController();
        QSignalSpy repeated(input, &InputController::keyRepeated);
        QTest::keyPress(keypad.get(), Qt::Key_A);
        QKeyEvent repeat(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, QStringLiteral("a"), true);
        QCoreApplication::sendEvent(keypad.get(), &repeat);
        QCOMPARE(repeated.size(), 1);
        QCOMPARE(qvariant_cast<RemoteKeyCode>(repeated.at(0).at(0)), RemoteKeyCode::A);
        QKeyEvent interimRelease(QEvent::KeyRelease, Qt::Key_A, Qt::NoModifier, QStringLiteral("a"), true);
        QCoreApplication::sendEvent(keypad.get(), &interimRelease);
        QVERIFY(input->isPressed(RemoteKeyCode::A));
        QTest::keyRelease(keypad.get(), Qt::Key_A);
        QVERIFY(!input->isPressed(RemoteKeyCode::A));
    }

private:
    std::unique_ptr<VirtualKeypad> keypad;
};

QTEST_MAIN(VirtualKeypadTest)
#include "tst_virtualkeypad.moc"
