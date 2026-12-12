// SPDX-License-Identifier: GPL-3.0-only
// Ndless additional permission: ../THIRD_PARTY_NOTICES.md
#pragma once

#include <stdint.h>

namespace nremote {

// Handheld NI uses signed statuses; successful calls may return 1.
constexpr bool niSucceeded(int16_t status)
{
    return status >= 0;
}

}
