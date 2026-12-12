// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "remote_keys.h"

#include <QObject>
#include <QString>
#include <QtQmlIntegration/qqmlintegration.h>

#include <cstdint>
#include <optional>

class QKeyEvent;

namespace nremote {
Q_NAMESPACE
QML_NAMED_ELEMENT(RemoteKey)

// Semantic identifiers, not keypad matrix positions or protocol values.
enum class RemoteKeyCode : std::uint16_t {
    Escape,
    Tab,
    Menu,
    Doc,
    Enter,
    Return,
    Delete,
    Control,
    Shift,
    Home,
    Scratchpad,
    Up,
    Down,
    Left,
    Right,
    Click,
    Num0,
    Num1,
    Num2,
    Num3,
    Num4,
    Num5,
    Num6,
    Num7,
    Num8,
    Num9,
    Dot,
    Negate,
    Equals,
    Trig,
    Power,
    Square,
    Exp,
    TenPower,
    LeftParen,
    RightParen,
    Variable,
    Template,
    Catalog,
    Multiply,
    Divide,
    Plus,
    Minus,
    EE,
    Punctuation,
    Pi,
    Flag,
    Comma,
    Space,
    A,
    B,
    C,
    D,
    E,
    F,
    G,
    H,
    I,
    J,
    K,
    L,
    M,
    N,
    O,
    P,
    Q,
    R,
    S,
    T,
    U,
    V,
    W,
    X,
    Y,
    Z
};
Q_ENUM_NS(RemoteKeyCode)

// Main Return and keypad Enter both activate Enter; Alt+either selects Return.
// F1/F2/F3 select Scratchpad/Doc/Menu. Releases must use the key's press mapping.
std::optional<RemoteKeyCode> keyForEvent(const QKeyEvent &event);
QString keyName(RemoteKeyCode key);
nrp_key protocolKey(RemoteKeyCode key);

} // namespace nremote
