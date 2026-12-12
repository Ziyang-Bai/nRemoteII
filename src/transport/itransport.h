// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>

#include <cstdint>
#include <span>

namespace nremote {

class ITransport {
public:
    virtual ~ITransport() = default;
    virtual bool open(std::uint16_t service, int timeoutMs, QString &error) = 0;
    virtual void close() = 0;
    // Transmit capacity. Incoming extended packets can be larger.
    virtual int maxPayload() const = 0;
    virtual bool write(std::span<const std::uint8_t> packet, int timeoutMs, QString &error) = 0;
    // A successful read preserves one service packet. Zero means timeout;
    // a negative result reports an error without truncating a packet.
    virtual qint64 read(std::span<std::uint8_t> packet, int timeoutMs, QString &error) = 0;
};

}
