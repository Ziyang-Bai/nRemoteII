// SPDX-License-Identifier: GPL-3.0-only
#include "virtualkeypad.h"

#include <QApplication>
#include <QComboBox>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QFocusEvent>
#include <QHideEvent>
#include <QKeyEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtQml/QQmlExtensionPlugin>

#include <algorithm>
#include <cmath>

Q_IMPORT_QML_PLUGIN(NRemoteUiPlugin)

namespace nremote {
namespace {

bool canRepeat(RemoteKeyCode key)
{
    return key != RemoteKeyCode::Control && key != RemoteKeyCode::Shift && key != RemoteKeyCode::Click;
}

}

VirtualKeypad::VirtualKeypad(QWidget *parent) : QQuickWidget(parent)
{
    setObjectName(QStringLiteral("virtualKeypad"));
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(265, 340);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setClearColor(palette().color(QPalette::Window));
    setSource(QUrl(QStringLiteral("qrc:/qt/qml/NRemote/UI/Keypad.qml")));

    if (auto *root = rootObject()) {
        connect(root, SIGNAL(keyDown(int)), this, SLOT(keyDown(int)));
        connect(root, SIGNAL(keyUp(int)), this, SLOT(keyUp(int)));
        connect(root, SIGNAL(touchpadChanged(double,double,bool,bool)),
                this, SLOT(updateTouchpad(double,double,bool,bool)));
        connect(&m_input, &InputController::pressedKeysChanged, this, [this] {
            rootObject()->setProperty("pressedKeys", m_input.pressedKeys());
        });
        root->setProperty("pressedKeys", m_input.pressedKeys());
    }
    m_repeat.setSingleShot(true);
    connect(&m_repeat, &QTimer::timeout, this, [this] {
        m_repeat.start(80);
        if (std::find(m_physicalKeys.cbegin(), m_physicalKeys.cend(), m_repeatKey) == m_physicalKeys.cend())
            m_input.repeatKey(m_repeatKey);
    });
    qApp->installEventFilter(this);
}

void VirtualKeypad::keyDown(int key)
{
    m_buttons.set(key);
    if (m_touchKey != static_cast<RemoteKeyCode>(key))
        setVirtualKey(static_cast<RemoteKeyCode>(key), true);
}

void VirtualKeypad::keyUp(int key)
{
    m_buttons.reset(key);
    if (m_touchKey != static_cast<RemoteKeyCode>(key))
        setVirtualKey(static_cast<RemoteKeyCode>(key), false);
}

void VirtualKeypad::setVirtualKey(RemoteKeyCode key, bool down)
{
    if (!down && key == m_repeatKey) {
        m_repeat.stop();
    } else if (down && canRepeat(key)) {
        m_repeatKey = key;
        m_repeat.start(450);
    }
    m_input.setKeyState(key, down, InputSource::Virtual);
}

void VirtualKeypad::updateTouchpad(double x, double y, bool contact, bool down)
{
    const QPointF position(x, y);
    if (!m_touchContact)
        m_touchOrigin = position;
    m_touchContact = contact;
    auto key = m_touchKey;
    if (!contact) {
        key.reset();
    } else if (down) {
        key = RemoteKeyCode::Click;
    } else {
        const auto delta = position - m_touchOrigin;
        const auto dx = std::abs(delta.x());
        const auto dy = std::abs(delta.y());
        if (std::max(dx, dy) >= 0.12) {
            if (dx > dy)
                key = delta.x() > 0 ? RemoteKeyCode::Right : RemoteKeyCode::Left;
            else
                key = delta.y() > 0 ? RemoteKeyCode::Down : RemoteKeyCode::Up;
            m_touchOrigin = position;
        }
    }

    // The QML center button reports both a key and a pad press.
    if (key == m_touchKey)
        return;
    if (m_touchKey && !m_buttons.test(static_cast<std::size_t>(*m_touchKey)))
        setVirtualKey(*m_touchKey, false);
    m_touchKey = key;
    if (key && !m_buttons.test(static_cast<std::size_t>(*key)))
        setVirtualKey(*key, true);
}

void VirtualKeypad::resetInput()
{
    const bool held = !m_input.pressedKeys().isEmpty();
    if (rootObject())
        QMetaObject::invokeMethod(rootObject(), "resetInput");
    m_repeat.stop();
    m_buttons.reset();
    m_touchKey.reset();
    m_touchContact = false;
    m_physicalKeys.clear();
    m_input.releaseAll();
    if (held)
        emit inputReset();
}

bool VirtualKeypad::eventFilter(QObject *object, QEvent *event)
{
    if (event->type() == QEvent::ApplicationDeactivate
        || (event->type() == QEvent::WindowDeactivate && object == window())) {
        resetInput();
    }

    if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::TouchBegin)
        m_buttonNavigation = false;
    if (isEnabled() && isVisible()
        && (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease)
        && QApplication::activeWindow() == window() && !QApplication::activePopupWidget()) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (!hasFocus() && event->type() == QEvent::KeyPress && !m_buttonNavigation
            && key->key() != Qt::Key_Tab && key->key() != Qt::Key_Backtab && keyForEvent(*key)) {
            // A toolbar click or reconnect can leave focus on a status control.
            // Keep editable fields, shortcut copying and open popups local.
            auto *focus = QApplication::focusWidget();
            auto *text = qobject_cast<QPlainTextEdit *>(focus);
            if (!qobject_cast<QLineEdit *>(focus) && !qobject_cast<QComboBox *>(focus)
                && (!text || (text->isReadOnly() && !key->modifiers().testFlag(Qt::ControlModifier))))
                setFocus(Qt::OtherFocusReason);
        }
        if (hasFocus() && handleKey(key))
            return true;
    }
    return QQuickWidget::eventFilter(object, event);
}

bool VirtualKeypad::handleKey(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Tab || event->key() == Qt::Key_Backtab) {
        m_buttonNavigation = true;
        return false;
    }

    const qint64 id = event->nativeScanCode() ? event->nativeScanCode() : -qint64(event->key());
    const auto held = m_physicalKeys.constFind(id);
    if (event->type() == QEvent::KeyRelease) {
        if (held == m_physicalKeys.cend())
            return false;
        if (!event->isAutoRepeat()) {
            const auto key = *held;
            m_physicalKeys.remove(id);
            const bool stillHeld = std::any_of(m_physicalKeys.cbegin(), m_physicalKeys.cend(),
                                               [key](RemoteKeyCode other) { return other == key; });
            if (!stillHeld)
                m_input.setKeyState(key, false, InputSource::Keyboard);
        }
        return true;
    }

    if (held != m_physicalKeys.cend()) {
        if (event->isAutoRepeat() && canRepeat(*held))
            m_input.repeatKey(*held);
        return true;
    }
    if (m_buttonNavigation && !event->modifiers().testFlag(Qt::AltModifier)
        && (event->key() == Qt::Key_Space || event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)) {
        const auto *focused = quickWindow()->activeFocusItem();
        if (focused && focused->property("keyCode").isValid())
            return false;
    }
    if (event->isAutoRepeat())
        return true;
    const auto key = keyForEvent(*event);
    if (!key)
        return false;
    m_physicalKeys.insert(id, *key);
    m_input.setKeyState(*key, true, InputSource::Keyboard);
    return true;
}

void VirtualKeypad::focusInEvent(QFocusEvent *event)
{
    m_buttonNavigation = event->reason() == Qt::TabFocusReason || event->reason() == Qt::BacktabFocusReason;
    QQuickWidget::focusInEvent(event);
}

void VirtualKeypad::focusOutEvent(QFocusEvent *event)
{
    resetInput();
    QQuickWidget::focusOutEvent(event);
}

void VirtualKeypad::hideEvent(QHideEvent *event)
{
    resetInput();
    QQuickWidget::hideEvent(event);
}

}
