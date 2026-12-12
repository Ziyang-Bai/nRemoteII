// SPDX-License-Identifier: GPL-3.0-only
// Ndless additional permission: ../THIRD_PARTY_NOTICES.md
#pragma once

#include "../shared/nrp.h"
#include <stdio.h>
#include <string.h>

namespace nremote {

struct LaunchRequest {
    volatile uint8_t status;
    char path[FILENAME_MAX];

    uint8_t request(const uint8_t *bytes, size_t size, bool running)
    {
        if (!size)
            return running ? uint8_t(NRP_LAUNCH_RUNNING) : status;
        if (running || status == NRP_LAUNCH_QUEUED)
            return NRP_LAUNCH_BUSY;
        if (status != NRP_LAUNCH_READY)
            return NRP_LAUNCH_CLOSED;

        constexpr char root[] = "/documents";
        if (size > sizeof(path) - sizeof(root) || size < 6 || bytes[0] != '/')
            return NRP_LAUNCH_INVALID;
        size_t start = 1;
        for (size_t i = 1; i < size; ++i) {
            if (bytes[i] < ' ' || bytes[i] == '\\' || bytes[i] == ':')
                return NRP_LAUNCH_INVALID;
            if (bytes[i] == '/') {
                if (i == start || (i - start == 1 && bytes[start] == '.')
                    || (i - start == 2 && bytes[start] == '.' && bytes[start + 1] == '.'))
                    return NRP_LAUNCH_INVALID;
                start = i + 1;
            }
        }
        const uint8_t *ext = bytes + size - 4;
        if (size - start <= 4 || ext[0] != '.' || (ext[1] | 32) != 't'
            || (ext[2] | 32) != 'n' || (ext[3] | 32) != 's')
            return NRP_LAUNCH_INVALID;
        memcpy(path, root, sizeof(root) - 1);
        memcpy(path + sizeof(root) - 1, bytes, size);
        path[sizeof(root) - 1 + size] = 0;
        status = NRP_LAUNCH_QUEUED;
        return NRP_LAUNCH_QUEUED;
    }
};

} // namespace nremote
