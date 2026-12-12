// SPDX-License-Identifier: GPL-3.0-only
// Ndless additional permission: ../THIRD_PARTY_NOTICES.md
#pragma once

#include <os.h>
#include "../shared/nrp.h"
#include "input.h"
#include "launch_request.h"

namespace nremote {

// The stop dialog can encounter a stale locator left by a previous boot.
const char locatorPath[] = "/documents/ndless/nremoteii.dat";
const uint32_t residentTag = 0x4e524949u;

struct Locator {
    uint32_t tag;
    uint32_t build;
    uintptr_t address;
};

struct Resident {
    Locator identity;
    volatile unsigned callbacks;
    volatile bool accepting;
    Input input;
    LaunchRequest launch;
};

void launch(Resident &resident);

inline Resident *findResident()
{
    NUC_FILE *file = nuc_fopen(locatorPath, "rb");
    if (!file)
        return nullptr;
    Locator id;
    const bool read = nuc_fread(&id, sizeof(id), 1, file) == 1;
    nuc_fclose(file);
    if (!read || id.tag != residentTag
        || (id.address & 3) || id.address < 0x10000000u
        || id.address > 0x14000000u - (id.build == NRP_AGENT_BUILD ? sizeof(Resident) : sizeof(Locator)))
        return nullptr;
    Resident *resident = reinterpret_cast<Resident *>(id.address);
    const volatile Locator &live = resident->identity;
    return live.tag == id.tag && live.build == id.build && live.address == id.address
        ? resident : nullptr;
}

} // namespace nremote
