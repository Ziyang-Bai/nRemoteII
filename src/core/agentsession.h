// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "transport/itransport.h"
#include "nrp.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QImage>

#include <array>
#include <cstdint>

namespace nremote {

struct PeerInfo {
    int version = 0;
    int frameCapacity = 0;
    int messageCapacity = 0;
    std::uint32_t agentBuild = 0;
    std::uint32_t sessionNonce = 0;
};

struct AgentInfo {
    std::uint32_t osId = 0;
    std::uint32_t ndlessRevision = 0;
    std::uint32_t hardwareSubtype = 0;
    std::uint32_t requests = 0;
    std::uint32_t responses = 0;
    std::uint32_t uptimeSeconds = 0;
    std::uint32_t agentBuild = 0;
};

class AgentSession
{
public:
    explicit AgentSession(ITransport &transport);

    bool hello(PeerInfo &peer, int timeoutMs, QString &error);
    bool deviceInfo(AgentInfo &info, int timeoutMs, QString &error);
    bool ping(QByteArrayView payload, QByteArray &pong, int timeoutMs, QString &error);
    bool input(std::uint8_t action, std::uint32_t value, int timeoutMs, QString &error);
    bool launch(QByteArrayView path, nrp_launch_status &status, int timeoutMs, QString &error);
    bool screen(QImage &frame, bool &complete, int timeoutMs, QString &error);
    bool waitingForScreen() const { return pendingScreen_ != 0; }
    bool close(int timeoutMs, QString &error);

private:
    bool requireHello(QString &error) const;
    bool request(std::uint8_t type, std::uint8_t replyType, QByteArrayView payload,
                 QByteArrayView &reply, int timeoutMs, QString &error);

    ITransport &transport_;
    std::array<std::uint8_t, NRP_FRAME_CAPACITY> outbound_{};
    std::array<std::uint8_t, NRP_FRAME_CAPACITY> inbound_{};
    std::array<std::uint8_t, NRP_MESSAGE_CAPACITY> message_{};
    nrp_reassembler assembly_{};
    std::uint32_t sequence_ = 1;
    QImage snapshot_;
    QImage previous_;
    std::uint32_t snapshotId_ = 0;
    std::uint32_t pendingScreen_ = 0;
    std::uint32_t pixelOffset_ = 0;
    bool screenChanged_ = false;
    bool packed_ = false;
    int frameCapacity_ = NRP_FRAME_CAPACITY;
    int messageCapacity_ = NRP_MESSAGE_CAPACITY;
    bool ready_ = false;
    bool busy_ = false;
};

} // namespace nremote
