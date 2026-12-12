// SPDX-License-Identifier: GPL-3.0-only
#include "remote_key.h"

#include <QKeyEvent>
#include <QMetaEnum>

namespace nremote {

std::optional<RemoteKeyCode> keyForEvent(const QKeyEvent &event)
{
    const int key = event.key();
    if (event.modifiers().testFlag(Qt::AltModifier)) {
        switch (key) {
        case Qt::Key_Return:
        case Qt::Key_Enter: return RemoteKeyCode::Return;
        case Qt::Key_Escape: return RemoteKeyCode::Home;
        case Qt::Key_D: return RemoteKeyCode::Doc;
        case Qt::Key_M: return RemoteKeyCode::Menu;
        case Qt::Key_V: return RemoteKeyCode::Variable;
        case Qt::Key_E: return RemoteKeyCode::EE;
        case Qt::Key_W: return RemoteKeyCode::Punctuation;
        case Qt::Key_F: return RemoteKeyCode::Flag;
        case Qt::Key_Minus: return RemoteKeyCode::Negate;
        case Qt::Key_Q: return RemoteKeyCode::Equals;
        case Qt::Key_T: return RemoteKeyCode::Trig;
        case Qt::Key_P: return RemoteKeyCode::Power;
        case Qt::Key_2: return RemoteKeyCode::Square;
        case Qt::Key_X: return RemoteKeyCode::Exp;
        case Qt::Key_1: return RemoteKeyCode::TenPower;
        case Qt::Key_O: return RemoteKeyCode::Template;
        case Qt::Key_C: return RemoteKeyCode::Catalog;
        case Qt::Key_A: return RemoteKeyCode::Multiply;
        case Qt::Key_Equal: return RemoteKeyCode::Plus;
        default: break;
        }
    }

    if (key >= Qt::Key_0 && key <= Qt::Key_9)
        return static_cast<RemoteKeyCode>(static_cast<int>(RemoteKeyCode::Num0) + key - Qt::Key_0);
    if (key >= Qt::Key_A && key <= Qt::Key_Z)
        return static_cast<RemoteKeyCode>(static_cast<int>(RemoteKeyCode::A) + key - Qt::Key_A);

    switch (key) {
    case Qt::Key_Escape: return RemoteKeyCode::Escape;
    case Qt::Key_Tab:
    case Qt::Key_Backtab: return RemoteKeyCode::Tab;
    case Qt::Key_Menu:
    case Qt::Key_PageDown:
    case Qt::Key_F3: return RemoteKeyCode::Menu;
    case Qt::Key_PageUp:
    case Qt::Key_F2: return RemoteKeyCode::Doc;
    case Qt::Key_Return:
    case Qt::Key_Enter: return RemoteKeyCode::Enter;
    case Qt::Key_Backspace:
    case Qt::Key_Delete: return RemoteKeyCode::Delete;
    case Qt::Key_Control: return RemoteKeyCode::Control;
    case Qt::Key_Shift: return RemoteKeyCode::Shift;
    case Qt::Key_Home: return RemoteKeyCode::Home;
    case Qt::Key_F1: return RemoteKeyCode::Scratchpad;
    case Qt::Key_Up: return RemoteKeyCode::Up;
    case Qt::Key_Down: return RemoteKeyCode::Down;
    case Qt::Key_Left: return RemoteKeyCode::Left;
    case Qt::Key_Right: return RemoteKeyCode::Right;
    case Qt::Key_End: return RemoteKeyCode::Click;
    case Qt::Key_Period: return RemoteKeyCode::Dot;
    case Qt::Key_QuoteLeft: return RemoteKeyCode::Negate;
    case Qt::Key_Equal: return RemoteKeyCode::Equals;
    case Qt::Key_Backslash: return RemoteKeyCode::Trig;
    case Qt::Key_AsciiCircum: return RemoteKeyCode::Power;
    case Qt::Key_At: return RemoteKeyCode::Square;
    case Qt::Key_BracketLeft: return RemoteKeyCode::Exp;
    case Qt::Key_BracketRight: return RemoteKeyCode::TenPower;
    case Qt::Key_ParenLeft: return RemoteKeyCode::LeftParen;
    case Qt::Key_ParenRight: return RemoteKeyCode::RightParen;
    case Qt::Key_Insert: return RemoteKeyCode::Variable;
    case Qt::Key_Semicolon: return RemoteKeyCode::Template;
    case Qt::Key_Apostrophe: return RemoteKeyCode::Catalog;
    case Qt::Key_Asterisk: return RemoteKeyCode::Multiply;
    case Qt::Key_Slash: return RemoteKeyCode::Divide;
    case Qt::Key_Plus: return RemoteKeyCode::Plus;
    case Qt::Key_Minus:
    case Qt::Key_Underscore: return RemoteKeyCode::Minus;
    case Qt::Key_Less: return RemoteKeyCode::EE;
    case Qt::Key_Question: return RemoteKeyCode::Punctuation;
    case Qt::Key_Bar: return RemoteKeyCode::Pi;
    case Qt::Key_Greater: return RemoteKeyCode::Flag;
    case Qt::Key_Comma: return RemoteKeyCode::Comma;
    case Qt::Key_Space: return RemoteKeyCode::Space;
    default: return std::nullopt;
    }
}

nrp_key protocolKey(RemoteKeyCode key)
{
    switch (key) {
    case RemoteKeyCode::Escape: return NRP_KEY_ESCAPE;
    case RemoteKeyCode::Tab: return NRP_KEY_TAB;
    case RemoteKeyCode::Menu: return NRP_KEY_MENU;
    case RemoteKeyCode::Doc: return NRP_KEY_DOC;
    case RemoteKeyCode::Enter: return NRP_KEY_ENTER;
    case RemoteKeyCode::Return: return NRP_KEY_RETURN;
    case RemoteKeyCode::Delete: return NRP_KEY_DELETE;
    case RemoteKeyCode::Control: return NRP_KEY_CONTROL;
    case RemoteKeyCode::Shift: return NRP_KEY_SHIFT;
    case RemoteKeyCode::Home: return NRP_KEY_HOME;
    case RemoteKeyCode::Scratchpad: return NRP_KEY_SCRATCHPAD;
    case RemoteKeyCode::Up: return NRP_KEY_UP_ARROW;
    case RemoteKeyCode::Down: return NRP_KEY_DOWN_ARROW;
    case RemoteKeyCode::Left: return NRP_KEY_LEFT;
    case RemoteKeyCode::Right: return NRP_KEY_RIGHT;
    case RemoteKeyCode::Click: return NRP_KEY_CLICK;
    case RemoteKeyCode::Num0: return NRP_KEY_NUM0;
    case RemoteKeyCode::Num1: return NRP_KEY_NUM1;
    case RemoteKeyCode::Num2: return NRP_KEY_NUM2;
    case RemoteKeyCode::Num3: return NRP_KEY_NUM3;
    case RemoteKeyCode::Num4: return NRP_KEY_NUM4;
    case RemoteKeyCode::Num5: return NRP_KEY_NUM5;
    case RemoteKeyCode::Num6: return NRP_KEY_NUM6;
    case RemoteKeyCode::Num7: return NRP_KEY_NUM7;
    case RemoteKeyCode::Num8: return NRP_KEY_NUM8;
    case RemoteKeyCode::Num9: return NRP_KEY_NUM9;
    case RemoteKeyCode::Dot: return NRP_KEY_DOT;
    case RemoteKeyCode::Negate: return NRP_KEY_NEGATE;
    case RemoteKeyCode::Equals: return NRP_KEY_EQUALS;
    case RemoteKeyCode::Trig: return NRP_KEY_TRIG;
    case RemoteKeyCode::Power: return NRP_KEY_POWER;
    case RemoteKeyCode::Square: return NRP_KEY_SQUARE;
    case RemoteKeyCode::Exp: return NRP_KEY_EXP;
    case RemoteKeyCode::TenPower: return NRP_KEY_TENPOWER;
    case RemoteKeyCode::LeftParen: return NRP_KEY_LEFTPAREN;
    case RemoteKeyCode::RightParen: return NRP_KEY_RIGHTPAREN;
    case RemoteKeyCode::Variable: return NRP_KEY_VARIABLE;
    case RemoteKeyCode::Template: return NRP_KEY_TEMPLATE;
    case RemoteKeyCode::Catalog: return NRP_KEY_CATALOG;
    case RemoteKeyCode::Multiply: return NRP_KEY_MULTIPLY;
    case RemoteKeyCode::Divide: return NRP_KEY_DIVIDE;
    case RemoteKeyCode::Plus: return NRP_KEY_PLUS;
    case RemoteKeyCode::Minus: return NRP_KEY_MINUS;
    case RemoteKeyCode::EE: return NRP_KEY_EE;
    case RemoteKeyCode::Punctuation: return NRP_KEY_PUNCTUATION;
    case RemoteKeyCode::Pi: return NRP_KEY_PI;
    case RemoteKeyCode::Flag: return NRP_KEY_FLAG;
    case RemoteKeyCode::Comma: return NRP_KEY_COMMA;
    case RemoteKeyCode::Space: return NRP_KEY_SPACE;
    case RemoteKeyCode::A: return NRP_KEY_A;
    case RemoteKeyCode::B: return NRP_KEY_B;
    case RemoteKeyCode::C: return NRP_KEY_C;
    case RemoteKeyCode::D: return NRP_KEY_D;
    case RemoteKeyCode::E: return NRP_KEY_E;
    case RemoteKeyCode::F: return NRP_KEY_F;
    case RemoteKeyCode::G: return NRP_KEY_G;
    case RemoteKeyCode::H: return NRP_KEY_H;
    case RemoteKeyCode::I: return NRP_KEY_I;
    case RemoteKeyCode::J: return NRP_KEY_J;
    case RemoteKeyCode::K: return NRP_KEY_K;
    case RemoteKeyCode::L: return NRP_KEY_L;
    case RemoteKeyCode::M: return NRP_KEY_M;
    case RemoteKeyCode::N: return NRP_KEY_N;
    case RemoteKeyCode::O: return NRP_KEY_O;
    case RemoteKeyCode::P: return NRP_KEY_P;
    case RemoteKeyCode::Q: return NRP_KEY_Q;
    case RemoteKeyCode::R: return NRP_KEY_R;
    case RemoteKeyCode::S: return NRP_KEY_S;
    case RemoteKeyCode::T: return NRP_KEY_T;
    case RemoteKeyCode::U: return NRP_KEY_U;
    case RemoteKeyCode::V: return NRP_KEY_V;
    case RemoteKeyCode::W: return NRP_KEY_W;
    case RemoteKeyCode::X: return NRP_KEY_X;
    case RemoteKeyCode::Y: return NRP_KEY_Y;
    case RemoteKeyCode::Z: return NRP_KEY_Z;
    }
    return NRP_KEY_NONE;
}

QString keyName(RemoteKeyCode key)
{
    const auto meta = QMetaEnum::fromType<RemoteKeyCode>();
    const char *name = meta.valueToKey(static_cast<int>(key));
    if (!name)
        return {};
    const auto label = QString::fromLatin1(name);
    return label.startsWith(QLatin1String("Num")) ? label.mid(3) : label;
}

} // namespace nremote
