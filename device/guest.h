// SPDX-License-Identifier: GPL-3.0-only
// Ndless additional permission: ../THIRD_PARTY_NOTICES.md
#pragma once

#include "../shared/remote_keys.h"
#include "../shared/screen.h"

namespace nremote {

// The NI callback runs in the OS time slices ceded by the foreground program.
struct Guest {
    enum Mode { System, Application };
    volatile Mode mode;
    volatile bool presented;
    uint16_t pixels[NRP_PIXELS];
    volatile uint16_t x, y;
    volatile bool contact;

    void reset()
    {
        for (auto &key : keys)
            key = 0;
        contact = false;
    }

    bool apply(uint8_t action, uint16_t key)
    {
        if (action < NRP_KEY_DOWN || action > NRP_KEY_REPEAT || !key || key > NRP_KEY_Z)
            return false;
        if (mode == Application) {
            if (action == NRP_KEY_DOWN)
                keys[key] = held | pending;
            else if (action == NRP_KEY_UP)
                keys[key] &= pending | lastPoll;
        }
        return true;
    }

    bool pointer(uint8_t action, uint16_t px, uint16_t py)
    {
        if (mode == Application) {
            x = px;
            y = py;
            contact = action != NRP_POINTER_UP;
            if (action != NRP_POINTER_MOVE)
                apply(action == NRP_POINTER_DOWN ? NRP_KEY_DOWN : NRP_KEY_UP, NRP_KEY_CLICK);
        }
        return true;
    }

    bool pressed(unsigned id)
    {
        // A press and release can both arrive during one msleep(). Deliver
        // that tap once; held keys remain down until the real release.
        if (!keys[id])
            return false;
        keys[id] &= held;
        return true;
    }

    bool any() const
    {
        for (const auto &key : keys)
            if (key & held)
                return true;
        return false;
    }

    void finishPoll()
    {
        // A USB callback may have run between reading this key and sleeping.
        // Keep unobserved taps for one complete pass through the next scan.
        for (auto &key : keys)
            key = (key & held) | ((key & pending) ? lastPoll : 0);
    }

private:
    enum { held = 1, pending = 2, lastPoll = 4 };
    volatile uint8_t keys[NRP_KEY_Z + 1];
};

} // namespace nremote
