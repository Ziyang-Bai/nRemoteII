// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "itransport.h"

#include <memory>

namespace nremote {

class NativeUsbTransport final : public ITransport {
public:
    explicit NativeUsbTransport(QString interfacePath);
    ~NativeUsbTransport() override;
    bool open(std::uint16_t service, int timeoutMs, QString &error) override;
    void close() override;
    int maxPayload() const override;
    bool write(std::span<const std::uint8_t> packet, int timeoutMs, QString &error) override;
    qint64 read(std::span<std::uint8_t> packet, int timeoutMs, QString &error) override;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

}
