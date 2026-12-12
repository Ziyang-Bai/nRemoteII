// SPDX-License-Identifier: GPL-3.0-only
// Ndless additional permission: ../THIRD_PARTY_NOTICES.md
#pragma once

#include <cstdint>
#include <cstring>
#include "sdk_9484d8d.h"

namespace nremote {

// Zehn omits symbol names. The pinned ARM SDK places each libndls routine in
// its own .text section. Compare the entire section except linker operands.
struct SdkRoutine {
    const uint32_t *reference;
    unsigned bytes;
    unsigned calls[4];   // R_ARM_CALL / R_ARM_JUMP24 byte offsets
    unsigned pointers[5]; // R_ARM_ABS32 byte offsets

    bool matches(const uint32_t *code) const
    {
        for (unsigned i = 0; i < bytes / 4; ++i) {
            const uint32_t diff = code[i] ^ reference[i];
            if (!diff)
                continue;
            if (!i)
                return false;
            bool relocated = false;
            for (auto offset : calls)
                if (offset == 4 * i && !(diff & 0xff000000u))
                    relocated = true;
            for (auto offset : pointers)
                if (offset == 4 * i)
                    relocated = true;
            if (!relocated)
                return false;
        }
        return true;
    }

    bool locate(uint8_t *data, unsigned size, uint32_t *&found) const
    {
        found = nullptr;
        for (unsigned i = 0; i + bytes <= size; i += 4) {
            auto *candidate = reinterpret_cast<uint32_t *>(data + i);
            if (*candidate != *reference || !matches(candidate))
                continue;
            if (found)
                return false;
            found = candidate;
        }
        return true;
    }
};

struct SdkCalls {
    uintptr_t key, any, sleep, idle, touch, gc, blit, resident;
};

inline bool sdkReferenced(const uint8_t *data, unsigned size, const uint32_t *routine)
{
    const uint32_t address = uint32_t(uintptr_t(routine));
    const unsigned target = reinterpret_cast<const uint8_t *>(routine) - data;
    for (unsigned i = 0; i + 4 <= size; i += 2) {
        uint32_t word;
        memcpy(&word, data + i, sizeof(word));
        if (!(i & 3)) {
            if (word == address || word == (address | 1u))
                return true;
            if ((word & 0x0e000000u) == 0x0a000000u
                && i + 8 + (int32_t(word << 8) >> 6) == target)
                return true;
        }
        const unsigned second = (word >> 16) & 0xf800u;
        if ((word & 0xf800u) == 0xf000u && (second == 0xf800u || second == 0xe800u)) {
            unsigned branch = i + 4 + (int32_t(word << 21) >> 9) + ((word >> 15) & 0xffeu);
            if (second == 0xe800u)
                branch &= ~3u;
            if (branch == target)
                return true;
        }
    }
    return false;
}

inline bool bindSdk(uint8_t *data, unsigned size, const SdkCalls &sdk, const SdkCalls &remote)
{
    // Sizes and relocation fields from arm-none-eabi-readelf -SWr on
    // libndls.a and libsyscalls.a, Ndless SDK 37d61aa2 (GCC 14.2).
    const SdkRoutine routines[] = {
        {reinterpret_cast<const uint32_t *>(sdk.key),   116, {8, 32, 44, 112}, {}},
        {reinterpret_cast<const uint32_t *>(sdk.any),   116, {12, 36}, {}},
        {reinterpret_cast<const uint32_t *>(sdk.sleep), 300, {16, 64, 172}, {}},
        {reinterpret_cast<const uint32_t *>(sdk.idle),  136, {20, 64, 84}, {}},
        {reinterpret_cast<const uint32_t *>(sdk.touch), 296, {20, 52, 96}, {288}},
        {reinterpret_cast<const uint32_t *>(sdk.gc),     52, {28, 48}, {}},
        {reinterpret_cast<const uint32_t *>(sdk.blit),  192, {36}, {168, 176, 180, 184, 188}},
        {reinterpret_cast<const uint32_t *>(sdk.resident), 12, {}, {}}
    };
    const SdkRoutine compatible[] = {
        {sdk9484d8d::isKeyPressed, sizeof(sdk9484d8d::isKeyPressed), {12, 36, 52, 132}, {}},
        {}, {sdk9484d8d::msleep, sizeof(sdk9484d8d::msleep), {16, 64, 172}, {}},
        {}, {sdk9484d8d::touchpad_scan, sizeof(sdk9484d8d::touchpad_scan), {20, 52, 96}, {284}},
        {}, {sdk9484d8d::lcd_blit, sizeof(sdk9484d8d::lcd_blit), {40}, {172, 180, 184, 188, 192}},
        {}
    };
    const uintptr_t targets[] = {remote.key, remote.any, remote.sleep, remote.idle,
                                 remote.touch, remote.gc, remote.blit};
    uint32_t *sites[sizeof(routines) / sizeof(*routines)];
    for (unsigned i = 0; i < sizeof(routines) / sizeof(*routines); ++i) {
        if (!routines[i].locate(data, size, sites[i]))
            return false;
        if (compatible[i].reference) {
            uint32_t *other;
            if (!compatible[i].locate(data, size, other) || (sites[i] && other))
                return false;
            if (other)
                sites[i] = other;
        }
    }
    // Static SDK libraries can include an unused resident stub. Calls and
    // function pointers keep the resident-child lifetime check effective.
    if (!sites[0] || (!sites[5] && !sites[6])
        || (sites[7] && sdkReferenced(data, size, sites[7])))
        return false;
    for (unsigned i = 0; i < sizeof(targets) / sizeof(*targets); ++i) {
        if (!sites[i])
            continue;
        // ARM absolute veneer as in the SDK's hook.h. The replacement calls
        // our separately linked SDK, so no trampoline into the guest is needed.
        sites[i][0] = 0xe51ff004;
        sites[i][1] = uint32_t(targets[i]);
    }
    return true;
}

} // namespace nremote
