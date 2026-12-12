// SPDX-License-Identifier: GPL-3.0-only
// Ndless additional permission: ../THIRD_PARTY_NOTICES.md
#pragma once

#include <os.h>
#include "refresh.h"
#include "portrait.h"

namespace nremote {

struct Display {
    bool init()
    {
        if (!is_cx2)
            return false;

        // Ndless temporarily unmaps the LCD controller for legacy programs.
        // Reading the unmapped address would consume its data-abort handler.
        uintptr_t table;
        __asm__ volatile ("mrc p15, 0, %0, c2, c0, 0" : "=r" (table));
        table &= 0xffffc000u;
        if (!(table >= 0xa4000000u && table < 0xa4040000u)
            && !(table >= 0x10000000u && table < 0x14000000u))
            return false;
        sections = reinterpret_cast<const volatile uint32_t *>(table);
        canvas = osCanvas();
        return controller() != nullptr;
    }

    static bool pauseRefresh(RefreshPause &pause)
    {
        // Same 6.4 CAS/non-CAS display driver as osCanvas(). Follow its
        // TMS_Control_Timer call only after validating the DISPCPY context.
        const auto *slot = osCanvas();
        if (!slot)
            return false;
        const uint32_t call = *reinterpret_cast<const uint32_t *>(0x10006e90u);
        if ((call >> 24) != 0xeb)
            return false;
        const uintptr_t target = 0x10006e98u + (int32_t(call << 8) >> 6);
        if (!ram(target, 4))
            return false;
        auto *timer = reinterpret_cast<void *>(uintptr_t(slot) + 0x0c);
        return pause.pause(timer, reinterpret_cast<RefreshPause::Control>(target));
    }

    bool capture(uint16_t *pixels, bool application)
    {
        const volatile uint32_t *lcd = controller();
        if (!lcd)
            return false;
        const uint32_t control = lcd[6];
        const unsigned mode = (control >> 1) & 7;
        // Powered, enabled, single TFT, little-endian bytes. Ndless uses
        // indexed pixels, 1:5:5:5 or 5:6:5, not the PL111's 888/444 modes.
        if ((control & 0xaa1) != 0x821 || mode == 5 || mode == 7)
            return false;

        const uint32_t timing0 = lcd[0];
        const uint32_t timing1 = lcd[1];
        const uint32_t timing2 = lcd[2];
        const unsigned width = (((timing0 >> 2) & 63) + 1) * 16;
        const unsigned height = (timing1 & 1023) + 1;
        // CX II rotating SRAM has a logical 320x240 canvas. Direct RAM
        // scanout below also needs the panel's clocks-per-line field.
        const bool portrait = width == 240 && height == 320;
        if (!portrait && !(width == 320 && (height == 240 || height == 320)))
            return false;

        const uintptr_t base = lcd[4];
        const unsigned bits = mode < 4 ? 1u << mode : 16;
        const unsigned bytes = 320 * 240 * bits / 8;
        if (base != 0xa8000000u && ((base & 7) || base < 0x10000000u
                                   || base > 0x14000000u - bytes))
            return false;

        const bool swap = !(control & 0x100);
        if (mode == 6 && base == 0xa8000000u && canvas) {
            // The panel's rotating SRAM aliases adjacent scan lines on read.
            // DISPCPY's source is the original 320x240 logical image.
            const uintptr_t source = *canvas;
            if (!ram(source, bytes))
                return false;
            memcpy(pixels, reinterpret_cast<const void *>(source), bytes);
        } else if (mode == 6 && base != 0xa8000000u && height == 320
                   && ((timing2 >> 16) & 1023) == 239) {
            // Direct RAM scanout follows PL111 CPL, even when PPL is 320.
            capturePortrait(pixels, reinterpret_cast<const volatile uint16_t *>(base), swap);
            // Write-only scanout buffers rely on ARM926 no-write-allocate.
            // Drop the cache lines populated by this capture before reuse.
            for (uintptr_t p = base & ~uintptr_t(31); p < base + bytes; p += 32)
                __asm__ volatile ("mcr p15, 0, %0, c7, c14, 1" : : "r"(p) : "memory");
            __asm__ volatile ("mcr p15, 0, %0, c7, c10, 4" : : "r"(0) : "memory");
        } else if (mode == 6 && !portrait && !swap) {
            memcpy(pixels, reinterpret_cast<const void *>(base), bytes);
        } else {
            const volatile uint32_t *source = reinterpret_cast<const volatile uint32_t *>(base);
            const unsigned mask = (1u << bits) - 1;
            if (mode < 4) {
                for (unsigned i = 0; i <= mask; i += 2) {
                    const uint32_t pair = lcd[0x200 / 4 + i / 2];
                    palette[i] = rgb555(pair);
                    palette[i + 1] = rgb555(pair >> 16);
                }
            }
            const unsigned reverse = bits < 8 && (control & 0x400) ? 8 - bits : 0;
            unsigned out = 0;
            for (unsigned i = 0; i < bytes / 4; ++i) {
                const uint32_t word = source[i];
                for (unsigned shift = 0; shift < 32; shift += bits) {
                    uint16_t color = (word >> (shift ^ reverse)) & mask;
                    if (mode < 4)
                        color = palette[color];
                    else if (mode == 4)
                        color = rgb555(color);
                    pixels[out] = swap ? swapRedBlue(color) : color;
                    out += portrait ? 320 : 1;
                    if (out >= 320 * 240)
                        out -= 320 * 240 - 1;
                }
            }
        }
        if (!application)
            drawCursor(lcd, pixels, swap);
        return controller() == lcd && lcd[4] == base && lcd[6] == control
            && lcd[0] == timing0 && lcd[1] == timing1 && lcd[2] == timing2;
    }

private:
    const volatile uint32_t *sections;
    const volatile uint32_t *canvas;
    uint16_t palette[256];

    static bool ram(uintptr_t address, unsigned size)
    {
        return !(address & 3) && address >= 0x10000000u && address <= 0x14000000u - size;
    }

    static const volatile uint32_t *osCanvas()
    {
        // CX II / CAS OS 6.4: validate the same HAL literal and display
        // timer as nKits common/resident.c before following the canvas slot.
        const uint32_t marker = *reinterpret_cast<const volatile uint32_t *>(0x10000020u);
        if ((marker != 0x1042aee0u && marker != 0x10429ec0u)
            || *reinterpret_cast<const uint32_t *>(0x10006c94u) != 0xe59f406cu)
            return nullptr;
        const uintptr_t slot = *reinterpret_cast<const uint32_t *>(0x10006d08u);
        if (!ram(slot, 4))
            return nullptr;
        const uintptr_t address = *reinterpret_cast<const volatile uint32_t *>(slot);
        if (!ram(address, 0x84))
            return nullptr;
        const auto *context = reinterpret_cast<const volatile uint32_t *>(address);
        if (context[7] != 0x54494d45u
            || memcmp(reinterpret_cast<const void *>(address + 0x20), "DISPCPY", 8))
            return nullptr;
        return context + 1;
    }

    const volatile uint32_t *controller() const
    {
        const unsigned index = sections[0xc00] ? 0xc00 : 0xe00;
        if ((sections[index] & 0xfff00003u) != 0xc0000002u)
            return nullptr;
        return reinterpret_cast<const volatile uint32_t *>(index << 20);
    }

    static uint16_t rgb555(uint16_t value)
    {
        return ((value & 0x7fe0) << 1) | ((value >> 10) & 0x20) | (value & 31);
    }

    static void drawCursor(const volatile uint32_t *lcd, uint16_t *pixels, bool swap)
    {
        const volatile uint32_t *cursor = lcd + 0xc00 / 4;
        const uint32_t control = cursor[0];
        if (!(control & 1))
            return;
        const unsigned size = (cursor[1] & 1) ? 64 : 32;
        const unsigned image = size == 32 ? (control >> 4) & 3 : 0;
        const volatile uint32_t *bitmap = lcd + 0x800 / 4 + image * 64;
        uint16_t colors[2];
        for (unsigned i = 0; i < 2; ++i) {
            const uint32_t rgb = cursor[2 + i];
            const uint16_t color = ((rgb >> 8) & 0xf800) | ((rgb >> 5) & 0x7e0)
                | ((rgb >> 3) & 31);
            colors[i] = swap ? swapRedBlue(color) : color;
        }

        // The cursor is downstream of the CX II's VRAM rotation. PL111
        // packs its two-bit pixels most significant first within each byte.
        const uint32_t xy = cursor[4];
        const uint32_t clip = cursor[5];
        unsigned x = (xy >> 16) & 0xfff;
        for (unsigned row = (clip >> 8) & 63; row < size && x < 320; ++row, ++x) {
            unsigned panelX = xy & 0xfff;
            uint32_t word = 0;
            for (unsigned col = clip & 63; col < size && panelX < 240; ++col, ++panelX) {
                if (col == (clip & 63) || !(col & 15))
                    word = bitmap[(row * size + col) / 16];
                const unsigned code = (word >> (((col & 15) ^ 3) * 2)) & 3;
                uint16_t &pixel = pixels[(239 - panelX) * 320 + x];
                if (code < 2)
                    pixel = colors[code];
                else if (code == 3)
                    pixel = ~pixel;
            }
        }
    }
};

}
