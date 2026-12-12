// SPDX-License-Identifier: GPL-3.0-only
// Ndless additional permission: ../THIRD_PARTY_NOTICES.md
#include <os.h>
#include "picker.h"
#include "resident.h"
#include "display.h"
#include "sdk_bindings.h"
#include "zehn_image.h"

namespace nremote {
namespace {

const char title[] = "nRemote II - Ndless";
Guest *guest;

uint16_t ticks()
{
    // CX II SP804 second counter, free-running at 32768 Hz.
    return *reinterpret_cast<volatile uint32_t *>(0x900d0024);
}

uint16_t lastPoll;

void yieldIfBusy()
{
    if (uint16_t(lastPoll - ticks()) < 128)
        return;
    const int mask = TCT_Local_Control_Interrupts(0);
    TCT_Local_Control_Interrupts(mask);
    lastPoll = ticks();
}

unsigned guestSleep(unsigned ms)
{
    guest->finishPoll();
    const int mask = TCT_Local_Control_Interrupts(0);
    uint16_t start = ticks();
    uint64_t remaining = (uint64_t(ms) * 32768 + 999) / 1000;
    while (remaining) {
        __asm__ volatile ("mcr p15, 0, %0, c7, c0, 4" : : "r"(0) : "memory");
        const uint16_t now = ticks();
        const uint16_t elapsed = start - now;
        if (elapsed >= remaining)
            break;
        remaining -= elapsed;
        start = now;
    }
    TCT_Local_Control_Interrupts(mask);
    lastPoll = ticks();
    return 0;
}

void guestIdle()
{
    guestSleep(1);
}

BOOL guestKey(const t_key *key)
{
    static const t_key *const mapping[] = {
        nullptr, &KEY_NSPIRE_ESC, &KEY_NSPIRE_TAB, &KEY_NSPIRE_MENU, &KEY_NSPIRE_DOC,
        &KEY_NSPIRE_ENTER, &KEY_NSPIRE_RET, &KEY_NSPIRE_DEL, &KEY_NSPIRE_CTRL,
        &KEY_NSPIRE_SHIFT, &KEY_NSPIRE_HOME, &KEY_NSPIRE_SCRATCHPAD,
        &KEY_NSPIRE_UP, &KEY_NSPIRE_DOWN, &KEY_NSPIRE_LEFT, &KEY_NSPIRE_RIGHT, &KEY_NSPIRE_CLICK,
        &KEY_NSPIRE_0, &KEY_NSPIRE_1, &KEY_NSPIRE_2, &KEY_NSPIRE_3, &KEY_NSPIRE_4,
        &KEY_NSPIRE_5, &KEY_NSPIRE_6, &KEY_NSPIRE_7, &KEY_NSPIRE_8, &KEY_NSPIRE_9,
        &KEY_NSPIRE_PERIOD, &KEY_NSPIRE_NEGATIVE, &KEY_NSPIRE_EQU, &KEY_NSPIRE_TRIG,
        &KEY_NSPIRE_EXP, &KEY_NSPIRE_SQU, &KEY_NSPIRE_eEXP, &KEY_NSPIRE_TENX,
        &KEY_NSPIRE_LP, &KEY_NSPIRE_RP, &KEY_NSPIRE_VAR, &KEY_NSPIRE_FRAC,
        &KEY_NSPIRE_CAT, &KEY_NSPIRE_MULTIPLY, &KEY_NSPIRE_DIVIDE, &KEY_NSPIRE_PLUS, &KEY_NSPIRE_MINUS,
        &KEY_NSPIRE_EE, &KEY_NSPIRE_QUESEXCL, &KEY_NSPIRE_PI, &KEY_NSPIRE_FLAG, &KEY_NSPIRE_COMMA,
        &KEY_NSPIRE_SPACE, &KEY_NSPIRE_A, &KEY_NSPIRE_B, &KEY_NSPIRE_C, &KEY_NSPIRE_D, &KEY_NSPIRE_E,
        &KEY_NSPIRE_F, &KEY_NSPIRE_G, &KEY_NSPIRE_H, &KEY_NSPIRE_I, &KEY_NSPIRE_J, &KEY_NSPIRE_K,
        &KEY_NSPIRE_L, &KEY_NSPIRE_M, &KEY_NSPIRE_N, &KEY_NSPIRE_O, &KEY_NSPIRE_P, &KEY_NSPIRE_Q,
        &KEY_NSPIRE_R, &KEY_NSPIRE_S, &KEY_NSPIRE_T, &KEY_NSPIRE_U, &KEY_NSPIRE_V, &KEY_NSPIRE_W,
        &KEY_NSPIRE_X, &KEY_NSPIRE_Y, &KEY_NSPIRE_Z
    };
    static_assert(sizeof(mapping) / sizeof(*mapping) == NRP_KEY_Z + 1, "Ndless key table");
    yieldIfBusy();
    for (unsigned i = 1; i <= NRP_KEY_Z; ++i) {
        const auto &k = *mapping[i];
        if (key->tpad_arrow == k.tpad_arrow && key->tpad_row == k.tpad_row && key->tpad_col == k.tpad_col)
            return guest->pressed(i) ? TRUE : (isKeyPressed)(key);
    }
    return (isKeyPressed)(key);
}

BOOL guestAny()
{
    yieldIfBusy();
    return guest->any() ? TRUE : any_key_pressed();
}

int guestTouch(touchpad_report_t *report)
{
    yieldIfBusy();
    if (!guest->contact)
        return touchpad_scan(report);
    auto *info = touchpad_getinfo();
    if (!info)
        return touchpad_scan(report);
    *report = {};
    report->contact = report->proximity = 1;
    report->x = guest->x * info->width / (NRP_WIDTH - 1);
    report->y = (NRP_HEIGHT - 1 - guest->y) * info->height / (NRP_HEIGHT - 1);
    report->pressed = guest->pressed(NRP_KEY_CLICK);
    report->arrow = report->pressed ? TPAD_ARROW_CLICK : TPAD_ARROW_NONE;
    return 0;
}

void guestBlit(void *buffer, scr_type_t type)
{
    if (type == SCR_320x240_565) {
        memcpy(guest->pixels, buffer, sizeof(guest->pixels));
        lcd_blit(guest->pixels, type);
        guest->presented = true;
    } else {
        guest->presented = false;
        lcd_blit(buffer, type);
    }
    yieldIfBusy();
}

void guestGc(Gc gc)
{
    void **surface = *reinterpret_cast<void ***>(gc[9]);
    guestBlit(*static_cast<void **>(surface[8]), SCR_320x240_565);
}

void runDocument(char *path, Guest &state)
{
    ZehnImage image;
    if (!image.load(path, nl_ndless_rev())) {
        show_msgbox(title, "Select a compatible CX II Zehn program.");
        return;
    }
    const SdkCalls sdk = {uintptr_t(&isKeyPressed), uintptr_t(&any_key_pressed), uintptr_t(&msleep),
        uintptr_t(&idle), uintptr_t(&touchpad_scan), uintptr_t(&gui_gc_blit_to_screen),
        uintptr_t(&lcd_blit), uintptr_t(&nl_set_resident)};
    const SdkCalls remote = {uintptr_t(&guestKey), uintptr_t(&guestAny), uintptr_t(&guestSleep),
        uintptr_t(&guestIdle), uintptr_t(&guestTouch), uintptr_t(&guestGc), uintptr_t(&guestBlit), 0};
    if (!bindSdk(image.data, image.size, sdk, remote)) {
        show_msgbox(title, "Unsupported SDK, resident program or missing keyboard/display routines.");
        return;
    }
    wait_no_key_pressed();
    const int mask = TCT_Local_Control_Interrupts(-1);
    RefreshPause refresh;
    if (!Display::pauseRefresh(refresh)) {
        TCT_Local_Control_Interrupts(mask);
        show_msgbox(title, "Cannot acquire the display on this OS.");
        return;
    }
    auto &cursor = *reinterpret_cast<volatile uint32_t *>(0xc0000c00);
    const uint32_t savedCursor = cursor;
    cursor &= ~1u;
    // The application owns the keyboard and LCD. Leave USB and the Nucleus
    // scheduler available during cooperative waits, as in nKits nUSB.
    auto *vic = reinterpret_cast<volatile uint32_t *>(0xdc000010);
    const uint32_t owned = vic[0] & ((1u << 16) | (1u << 21));
    vic[1] = owned;
    guest = &state;
    state.reset();
    state.presented = false;
    state.mode = Guest::Application;
    lastPoll = ticks();
    char *args[] = {path, nullptr};
    clear_cache();
    using Entry = int (*)(int, char **);
    const int result = reinterpret_cast<Entry>(image.data + image.entry)(1, args);
    TCT_Local_Control_Interrupts(-1);
    state.mode = Guest::System;
    state.reset();
    guest = nullptr;
    vic[0] = owned;
    cursor = savedCursor;
    const bool restored = refresh.resume();
    TCT_Local_Control_Interrupts(mask);
    if (!restored)
        show_msgbox(title, "Could not restore the TI OS display timer.");
    else if (result)
        show_msgbox(title, "Application returned an error.");
}

} // namespace

void launch(Resident &resident)
{
    auto &input = resident.input;
    auto &launch = resident.launch;
    input.reset();
    for (;;) {
        launch.status = NRP_LAUNCH_READY;
        const unsigned choice = show_msgbox_2b(title, "Ready for PC launch. Close to return to TI OS.",
                                               "Browse", "Close");
        const int mask = TCT_Local_Control_Interrupts(-1);
        const bool queued = launch.status == NRP_LAUNCH_QUEUED;
        if (!queued)
            launch.status = NRP_LAUNCH_CLOSED;
        TCT_Local_Control_Interrupts(mask);
        if (!queued && choice != 1)
            break;
        if (queued || selectDocument(launch.path, sizeof(launch.path), input)) {
            input.reset();
            runDocument(launch.path, input.guest);
        }
    }
    input.reset();
}

} // namespace nremote
