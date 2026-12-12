// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "nrp.h"

#include <QByteArray>
#include <cstdint>

inline void refreshCrc(QByteArray &bytes)
{
    const QByteArray covered = bytes.first(24) + bytes.sliced(NRP_HEADER_SIZE);
    nrp_put_u32(reinterpret_cast<std::uint8_t *>(bytes.data()) + 24,
                nrp_crc32(reinterpret_cast<const std::uint8_t *>(covered.constData()), covered.size()));
}
