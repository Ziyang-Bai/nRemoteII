// SPDX-License-Identifier: GPL-3.0-only
// Ndless additional permission: ../THIRD_PARTY_NOTICES.md
#pragma once

#include <stdint.h>

namespace nremote {

// CX II's OS screen copier and the foreground LCD blitter share the same
// panel. Only restart a timer that this launch actually stopped.
class RefreshPause {
public:
    using Control = int (*)(void *, unsigned);
    RefreshPause() = default;
    RefreshPause(const RefreshPause &) = delete;
    RefreshPause &operator=(const RefreshPause &) = delete;

    bool pause(void *timer, Control control)
    {
        if (!static_cast<volatile uint8_t *>(timer)[0x20])
            return true;
        if (control(timer, 4))
            return false;
        m_timer = timer;
        m_control = control;
        return true;
    }

    bool resume()
    {
        void *timer = m_timer;
        m_timer = nullptr;
        return !timer || m_control(timer, 5) == 0;
    }

    ~RefreshPause() { resume(); }

private:
    void *m_timer = nullptr;
    Control m_control = nullptr;
};

} // namespace nremote
