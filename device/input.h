// SPDX-License-Identifier: GPL-3.0-only
// Ndless additional permission: ../THIRD_PARTY_NOTICES.md
#pragma once

#include <os.h>
#include <syscall.h>

#include "guest.h"
#include "../shared/nrp.h"

namespace nremote {

struct Input {
    Guest guest;
    bool init(uint32_t osIndex)
    {
        if (!_nl_hassyscall(e_send_key_event))
            return false;
        send = syscall<e_send_key_event | __SYSCALLS_ISVAR, decltype(send)>();
        if (nrp_supports_pointer(NRP_AGENT_BUILD, osIndex) && _nl_hassyscall(e_send_pad_event)
            && _nl_hassyscall(e_send_click_event)) {
            pad = syscall<e_send_pad_event | __SYSCALLS_ISVAR, decltype(pad)>();
            click = syscall<e_send_click_event | __SYSCALLS_ISVAR, decltype(click)>();
        }
        return send != nullptr;
    }

    bool apply(uint8_t action, uint16_t key)
    {
        if (action == NRP_INPUT_RESET) {
            if (key != NRP_KEY_NONE)
                return false;
            reset();
            return true;
        }
        if (guest.mode != Guest::System)
            return guest.apply(action, key);
        if (!send || key == NRP_KEY_NONE || key > NRP_KEY_Z)
            return false;

        uint8_t &press = held[key];
        switch (action) {
        case NRP_KEY_DOWN:
            if (press)
                return false;
            press = pressed;
            press |= modifiers();
            break;
        case NRP_KEY_UP:
            if (!press)
                return true;
            break;
        case NRP_KEY_REPEAT:
            if (!press || key == NRP_KEY_CONTROL || key == NRP_KEY_SHIFT)
                return false;
            break;
        default:
            return false;
        }

        // Pair releases and repeats with the original packed key even if the
        // host releases a modifier first. Modifier-up reports the new state.
        const uint8_t flags = press & (shift | control);
        const Key &mapping = lookup(key);
        const uint16_t code = flags == control ? mapping.controlled
                            : flags == shift ? mapping.shifted : mapping.plain;
        if (action == NRP_KEY_UP)
            press = 0;

        s_ns_event event = {};
        event.ascii = code & 0xff;
        event.key = code >> 8;
        event.click = mapping.scan;
        event.modifiers = action == NRP_KEY_UP ? modifiers() : flags;

        // The native repeat path sends an up/down pair with bit 5 set.
        // FALSE in the last slot uses the supplied event without enrolling
        // remote keys in the physical keyboard's repeat queue.
        if (action == NRP_KEY_REPEAT) {
            event.modifiers |= 0x20;
            send(&event, code, TRUE, FALSE);
        }
        send(&event, code, action == NRP_KEY_UP ? TRUE : FALSE, FALSE);
        return true;
    }

    void tapEscape()
    {
        apply(NRP_KEY_DOWN, NRP_KEY_ESCAPE);
        apply(NRP_KEY_UP, NRP_KEY_ESCAPE);
    }

    bool pointer(uint8_t action, uint16_t x, uint16_t y)
    {
        if (!pad || !click || x >= NRP_WIDTH || y >= NRP_HEIGHT
            || action < NRP_POINTER_MOVE || action > NRP_POINTER_UP)
            return false;

        if (guest.mode != Guest::System)
            return guest.pointer(action, x, y);
        // CX II OS 6.4 uses a fifth argument for physical repeat handling.
        // A zero direction preserves the supplied absolute cursor position.
        s_ns_event event = {};
        event.type = 1;
        event.key = 0x7f;
        event.cursor_x = x;
        event.cursor_y = y;
        pad(&event, 0x7f00, FALSE, FALSE, FALSE);
        if (action != NRP_POINTER_MOVE)
            button(action == NRP_POINTER_DOWN);
        return true;
    }

    void reset()
    {
        if (guest.mode != Guest::System) {
            guest.reset();
            return;
        }
        button(false);
        for (uint16_t key = NRP_KEY_ESCAPE; key <= NRP_KEY_Z; ++key) {
            if (held[key] && key != NRP_KEY_CONTROL && key != NRP_KEY_SHIFT)
                apply(NRP_KEY_UP, key);
        }
        if (held[NRP_KEY_SHIFT])
            apply(NRP_KEY_UP, NRP_KEY_SHIFT);
        if (held[NRP_KEY_CONTROL])
            apply(NRP_KEY_UP, NRP_KEY_CONTROL);
    }

private:
    enum : uint8_t { shift = 3, control = 4, pressed = 0x80 };
    decltype(&send_key_event) send;
    void (*pad)(s_ns_event *, unsigned short, BOOL, BOOL, BOOL);
    decltype(&send_click_event) click;
    bool buttonDown;

    void button(bool down)
    {
        if (down == buttonDown)
            return;
        buttonDown = down;
        s_ns_event event = {};
        event.modifiers = modifiers();
        event.click = 8;
        event.key = 0x100ac;
        click(&event, 0xac00, down ? FALSE : TRUE, FALSE);
    }

    uint8_t held[NRP_KEY_Z + 1];

    uint8_t modifiers() const
    {
        return (held[NRP_KEY_SHIFT] ? shift : 0) | (held[NRP_KEY_CONTROL] ? control : 0);
    }

    struct Key {
        uint16_t plain, shifted, controlled;
        uint8_t scan;
    };

    static const Key &lookup(uint16_t key)
    {
        // CX II CAS 6.4.0.74: match SDK keys.h touchpad positions against
        // the scan map at 0x10af896c, then read its three packed codes at
        // 0x10af8c78 + 6 * scan. Home uses the OS's Home-screen event, not
        // the separate ON hardware signal. Click is the navigation key, not
        // a pointer event. No firmware addresses are used at runtime.
        static const Key keys[] = {
            {0, 0, 0, 0},
            {0x961b, 0xefef, 0xef00, 13}, // Escape
            {0x9509, 0x957c, 0xed00, 10}, // Tab
            {0x3600, 0x3600, 0xce00, 16}, // Menu
            {0xfe00, 0xfe00, 0x7e00, 91}, // Doc
            {0x100d, 0x100d, 0xa600, 12}, // Enter
            {0x000a, 0x000a, 0x000a, 11}, // Return
            {0x1508, 0x1508, 0xe300,  9}, // Delete
            {0xaa00, 0xaa00, 0xaa00, 15}, // Control
            {0xab00, 0xab00, 0xab00, 14}, // Shift
            {0xfd00, 0x7000, 0xf000, 18}, // Home
            {0x0100, 0x0100, 0x7d00, 92}, // Scratchpad
            {0x1700, 0xf300, 0xdc00,  0}, // Up
            {0x3700, 0xf400, 0xdd00,  4}, // Down
            {0x0700, 0xf100, 0xda00,  6}, // Left
            {0x2700, 0xf200, 0xdb00,  2}, // Right
            {0xfb00, 0xfb00, 0xfa00,  8}, // Click
            {0x5030, 0x5030, 0xd000, 50}, // 0
            {0x7331, 0x7331, 0xd100, 51},
            {0x5332, 0x5332, 0xd200, 52},
            {0x3333, 0x3333, 0xd300, 53},
            {0x7234, 0x7234, 0xd400, 54},
            {0x5235, 0x5235, 0xd500, 55},
            {0x3236, 0x3236, 0xd600, 56},
            {0x7137, 0x7137, 0xd700, 57},
            {0x5138, 0x5138, 0xd800, 58},
            {0x3139, 0x3139, 0xd900, 59}, // 9
            {0x702e, 0x702e, 0xfc00, 41}, // Dot
            {0x30b1, 0x30b1, 0xae00, 26}, // Negate
            {0x753d, 0x753d, 0x7800, 88}, // Equals
            {0x7600, 0x7600, 0x7b00, 93}, // Trig
            {0x935e, 0x935e, 0xeb00, 48}, // Power
            {0x9300, 0x9300, 0x9200, 25}, // Square
            {0xa500, 0xa500, 0xa900, 23}, // Exp
            {0xec00, 0xec00, 0x9400, 24}, // TenPower
            {0x5528, 0x5528, 0xe700, 36}, // LeftParen
            {0x3529, 0x3529, 0xe500, 35}, // RightParen
            {0xaf00, 0xaf00, 0xa800, 22}, // Variable
            {0xe100, 0xe100, 0x7c00, 90}, // Template
            {0x9100, 0x9100, 0xee00, 17}, // Catalog
            {0x132a, 0x132a, 0xa122, 37}, // Multiply
            {0x142f, 0xf578, 0xe200, 42}, // Divide
            {0x112b, 0xf600, 0xdf00, 38}, // Plus
            {0x122d, 0xf700, 0xe000, 40}, // Minus
            {0xa400, 0xa400, 0xa400, 31}, // EE
            {0x7900, 0x7900, 0x7b00, 89}, // Punctuation
            {0x7200, 0x7200, 0x7200, 30}, // Pi
            {0xa700, 0xa700, 0xf800, 27}, // Flag
            {0xa02c, 0xa02c, 0xa02c, 39}, // Comma
            {0x2020, 0x2020, 0xcd00, 32}, // Space
            {0x6661, 0x6641, 0xb001, 60}, // A
            {0x4662, 0x4642, 0xb102, 61},
            {0x2663, 0x2643, 0xb203, 62},
            {0x8564, 0x8544, 0xb304, 63},
            {0x6565, 0x6545, 0xb405, 64},
            {0x4566, 0x4546, 0xb506, 65},
            {0x2567, 0x2547, 0xb607, 66},
            {0x8468, 0x8448, 0xb708, 67},
            {0x6469, 0x6449, 0xb809, 68},
            {0x446a, 0x444a, 0xb90a, 69},
            {0x246b, 0x244b, 0xba0b, 70},
            {0x836c, 0x834c, 0xbb0c, 71},
            {0x636d, 0x634d, 0xbc0d, 72},
            {0x436e, 0x434e, 0xbd0e, 73},
            {0x236f, 0x234f, 0xbe0f, 74},
            {0x8270, 0x8250, 0xbf10, 75},
            {0x6271, 0x6251, 0xc011, 76},
            {0x4272, 0x4252, 0xc112, 77},
            {0x2273, 0x2253, 0xc213, 78},
            {0x8174, 0x8154, 0xc314, 79},
            {0x6275, 0x6155, 0xc415, 80}, // U/V/W share unshifted key IDs with Q/R/S.
            {0x4276, 0x4156, 0xc516, 81},
            {0x2277, 0x2157, 0xc617, 82},
            {0x8078, 0x8058, 0xc718, 83},
            {0x6079, 0x6059, 0xc819, 84},
            {0x407a, 0x405a, 0xc91a, 85}  // Z
        };
        static_assert(sizeof(keys) / sizeof(keys[0]) == NRP_KEY_Z + 1, "Missing native key");
        return keys[key];
    }
};

} // namespace nremote
