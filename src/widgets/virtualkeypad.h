// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "core/inputcontroller.h"

#include <QHash>
#include <QQuickWidget>
#include <QTimer>

#include <bitset>
#include <optional>

class QFocusEvent;
class QHideEvent;
class QKeyEvent;

namespace nremote {

class VirtualKeypad : public QQuickWidget {
    Q_OBJECT

public:
    explicit VirtualKeypad(QWidget *parent = nullptr);
    InputController *inputController() { return &m_input; }
    void resetInput();

signals:
    void inputReset();

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private slots:
    void keyDown(int key);
    void keyUp(int key);
    void updateTouchpad(double x, double y, bool contact, bool down);

private:
    bool handleKey(QKeyEvent *event);
    void setVirtualKey(RemoteKeyCode key, bool down);

    InputController m_input;
    QHash<qint64, RemoteKeyCode> m_physicalKeys;
    std::bitset<static_cast<std::size_t>(RemoteKeyCode::Z) + 1> m_buttons;
    std::optional<RemoteKeyCode> m_touchKey;
    QPointF m_touchOrigin;
    bool m_touchContact = false;
    bool m_buttonNavigation = false;
    QTimer m_repeat;
    RemoteKeyCode m_repeatKey = RemoteKeyCode::Escape;
};

}
