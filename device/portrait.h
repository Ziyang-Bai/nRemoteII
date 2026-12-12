// SPDX-License-Identifier: GPL-3.0-only
// Ndless additional permission: ../THIRD_PARTY_NOTICES.md
#pragma once

#include <stdint.h>

namespace nremote {

inline uint16_t swapRedBlue(uint16_t color)
{
    return (color >> 11) | (color & 0x7e0) | ((color & 31) << 11);
}

inline void capturePortrait(uint16_t *pixels, const volatile uint16_t *source, bool swap)
{
    for (unsigned x = 0; x < 320; ++x) {
        for (unsigned y = 240; y; --y) {
            const uint16_t color = *source++;
            pixels[(y - 1) * 320 + x] = swap ? swapRedBlue(color) : color;
        }
    }
}

} // namespace nremote
