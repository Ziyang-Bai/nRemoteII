// SPDX-License-Identifier: GPL-3.0-only
#include "inputcontroller.h"

#include <algorithm>
#include <utility>

namespace nremote {

InputController::InputController(QObject *parent)
    : QObject(parent)
{
}

void InputController::setKeyState(RemoteKeyCode key, bool down, InputSource source)
{
    const auto index = static_cast<std::size_t>(key);
    if (index >= keySources_.size())
        return;

    auto &sources = keySources_[index];
    const auto mask = static_cast<std::uint8_t>(source == InputSource::Virtual ? 1 : 2);
    const bool wasDown = sources != 0;
    if (down)
        sources |= mask;
    else
        sources &= static_cast<std::uint8_t>(~mask);

    if (wasDown == (sources != 0))
        return;

    const int value = static_cast<int>(key);
    const auto position = std::lower_bound(pressedKeys_.begin(), pressedKeys_.end(), value,
                                          [](const QVariant &held, int code) {
                                              return held.toInt() < code;
                                          });
    if (down) {
        pressedKeys_.insert(position, value);
        emit keyPressed(key);
    } else {
        pressedKeys_.erase(position);
        emit keyReleased(key);
    }
    emit pressedKeysChanged();
}

void InputController::repeatKey(RemoteKeyCode key)
{
    if (isPressed(key))
        emit keyRepeated(key);
}

void InputController::releaseAll()
{
    if (pressedKeys_.isEmpty())
        return;

    keySources_.fill(0);
    const auto released = std::exchange(pressedKeys_, {});
    for (const auto &key : released)
        emit keyReleased(static_cast<RemoteKeyCode>(key.toInt()));
    emit pressedKeysChanged();
}

bool InputController::isPressed(RemoteKeyCode key) const
{
    const auto index = static_cast<std::size_t>(key);
    return index < keySources_.size() && keySources_[index] != 0;
}

const QVariantList &InputController::pressedKeys() const
{
    return pressedKeys_;
}

} // namespace nremote
