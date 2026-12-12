// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "remote_key.h"

#include <QObject>
#include <QVariantList>

#include <array>
#include <cstddef>
#include <cstdint>

namespace nremote {

enum class InputSource { Virtual, Keyboard };

class InputController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList pressedKeys READ pressedKeys NOTIFY pressedKeysChanged)

public:
    explicit InputController(QObject *parent = nullptr);

    void setKeyState(RemoteKeyCode key, bool down, InputSource source);
    void repeatKey(RemoteKeyCode key);
    void releaseAll();
    bool isPressed(RemoteKeyCode key) const;
    const QVariantList &pressedKeys() const;

signals:
    void keyPressed(nremote::RemoteKeyCode key);
    void keyReleased(nremote::RemoteKeyCode key);
    void keyRepeated(nremote::RemoteKeyCode key);
    void pressedKeysChanged();

private:
    std::array<std::uint8_t, static_cast<std::size_t>(RemoteKeyCode::Z) + 1> keySources_{};
    QVariantList pressedKeys_;
};

} // namespace nremote
