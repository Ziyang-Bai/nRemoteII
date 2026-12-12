// SPDX-License-Identifier: GPL-3.0-only
#include "agentsession.h"
#include "remote_keys.h"
#include "screen.h"

#include <QDeadlineTimer>
#include <QRandomGenerator>
#include <QScopedValueRollback>

#include <algorithm>
#include <limits>

namespace nremote {

AgentSession::AgentSession(ITransport &transport)
    : transport_(transport)
{
    nrp_reassembler_init(&assembly_, message_.data(), message_.size());
}

bool AgentSession::hello(PeerInfo &peer, int timeoutMs, QString &error)
{
    if (busy_) {
        error = QStringLiteral("An agent request is already in progress.");
        return false;
    }
    ready_ = false;
    sequence_ = 1;
    pendingScreen_ = 0;
    pixelOffset_ = 0;
    previous_ = {};
    screenChanged_ = false;
    snapshot_ = {};
    frameCapacity_ = NRP_FRAME_CAPACITY;
    messageCapacity_ = NRP_MESSAGE_CAPACITY;
    nrp_reassembler_reset(&assembly_);

    std::array<std::uint8_t, NRP_HELLO_SIZE> payload{};
    payload[0] = payload[1] = NRP_VERSION;
    nrp_put_u16(payload.data() + 2, NRP_FRAME_CAPACITY);
    nrp_put_u32(payload.data() + 4, NRP_MESSAGE_CAPACITY);
    nrp_put_u32(payload.data() + 8, QRandomGenerator::system()->generate());
    nrp_put_u32(payload.data() + 12, QRandomGenerator::system()->generate());
    QByteArrayView reply;
    if (!request(NRP_HELLO, NRP_HELLO_REPLY,
                 QByteArrayView(reinterpret_cast<const char *>(payload.data()), payload.size()),
                 reply, timeoutMs, error))
        return false;
    const auto *bytes = reinterpret_cast<const std::uint8_t *>(reply.data());
    if (reply.size() != NRP_HELLO_REPLY_SIZE || bytes[0] != NRP_VERSION || bytes[1] != 0
        || nrp_get_u16(bytes + 2) < NRP_HEADER_SIZE + NRP_HELLO_REPLY_SIZE
        || nrp_get_u16(bytes + 2) > NRP_FRAME_CAPACITY
        || nrp_get_u32(bytes + 4) < NRP_HELLO_REPLY_SIZE
        || nrp_get_u32(bytes + 4) > NRP_MESSAGE_CAPACITY
        || reply.sliced(8, 8) != QByteArrayView(reinterpret_cast<const char *>(payload.data() + 8), 8)) {
        error = QStringLiteral("Invalid agent HELLO reply or nonce.");
        return false;
    }
    PeerInfo negotiated;
    negotiated.version = bytes[0];
    negotiated.frameCapacity = nrp_get_u16(bytes + 2);
    negotiated.messageCapacity = static_cast<int>(nrp_get_u32(bytes + 4));
    negotiated.agentBuild = nrp_get_u32(bytes + 16);
    negotiated.sessionNonce = nrp_get_u32(bytes + 20);
    frameCapacity_ = negotiated.frameCapacity;
    packed_ = negotiated.agentBuild >= NRP_PACKED_SCREEN_BUILD;
    messageCapacity_ = negotiated.messageCapacity;
    ready_ = true;
    peer = negotiated;
    return true;
}

bool AgentSession::requireHello(QString &error) const
{
    if (!ready_)
        error = QStringLiteral("Agent HELLO is required.");
    return ready_;
}

bool AgentSession::deviceInfo(AgentInfo &info, int timeoutMs, QString &error)
{
    if (!requireHello(error))
        return false;
    QByteArrayView reply;
    if (!request(NRP_DEVICE_INFO, NRP_DEVICE_INFO_REPLY, {}, reply, timeoutMs, error))
        return false;
    if (reply.size() != NRP_DEVICE_INFO_SIZE) {
        error = QStringLiteral("Invalid agent device information size.");
        return false;
    }
    const auto *bytes = reinterpret_cast<const std::uint8_t *>(reply.data());
    info = {nrp_get_u32(bytes), nrp_get_u32(bytes + 4), nrp_get_u32(bytes + 8),
            nrp_get_u32(bytes + 12), nrp_get_u32(bytes + 16), nrp_get_u32(bytes + 20),
            nrp_get_u32(bytes + 24)};
    return true;
}

bool AgentSession::ping(QByteArrayView payload, QByteArray &pong, int timeoutMs, QString &error)
{
    if (!requireHello(error))
        return false;
    QByteArrayView reply;
    if (!request(NRP_PING, NRP_PONG, payload, reply, timeoutMs, error))
        return false;
    if (reply != payload) {
        error = QStringLiteral("Agent PONG does not match PING.");
        return false;
    }
    pong = QByteArray(reply.data(), reply.size());
    return true;
}

bool AgentSession::input(std::uint8_t action, std::uint32_t value, int timeoutMs, QString &error)
{
    if (!requireHello(error))
        return false;
    const bool pointer = action >= NRP_POINTER_MOVE && action <= NRP_POINTER_UP;
    if (pointer ? (value >> 16) >= NRP_WIDTH || (value & 0xffff) >= NRP_HEIGHT
                : action < NRP_KEY_DOWN || action > NRP_INPUT_RESET || value > NRP_KEY_Z
                    || (action == NRP_INPUT_RESET) != (value == NRP_KEY_NONE)) {
        error = QStringLiteral("Invalid remote input event.");
        return false;
    }
    std::uint8_t payload[5] = {action};
    if (pointer)
        nrp_put_u32(payload + 1, value);
    else
        nrp_put_u16(payload + 1, std::uint16_t(value));
    QByteArrayView reply;
    if (!request(NRP_INPUT, NRP_INPUT_ACK,
                 {reinterpret_cast<const char *>(payload), pointer ? 5 : 3}, reply, timeoutMs, error))
        return false;
    if (!reply.isEmpty()) {
        error = QStringLiteral("Invalid input acknowledgement.");
        return false;
    }
    return true;
}

bool AgentSession::launch(QByteArrayView path, nrp_launch_status &status, int timeoutMs, QString &error)
{
    if (!requireHello(error))
        return false;
    QByteArrayView reply;
    if (!request(NRP_LAUNCH, NRP_LAUNCH_REPLY, path, reply, timeoutMs, error))
        return false;
    if (reply.size() != 1 || quint8(reply[0]) > NRP_LAUNCH_INVALID) {
        error = QStringLiteral("Invalid agent launch reply.");
        return false;
    }
    status = static_cast<nrp_launch_status>(reply[0]);
    return true;
}

bool AgentSession::screen(QImage &frame, bool &complete, int timeoutMs, QString &error)
{
    complete = false;
    if (!requireHello(error))
        return false;
    if (!waitingForScreen() && pixelOffset_ == 0)
        snapshotId_ = sequence_;
    std::uint8_t payload[NRP_SCREEN_HEADER + 1];
    payload[NRP_SCREEN_HEADER] = NRP_SCREEN_PACKED;
    nrp_put_u32(payload, snapshotId_);
    nrp_put_u32(payload + 4, pixelOffset_);
    QByteArrayView reply;
    if (!request(NRP_SCREEN, NRP_SCREEN_REPLY,
                 {reinterpret_cast<const char *>(payload), NRP_SCREEN_HEADER + int(packed_)},
                 reply, timeoutMs, error))
        return false;
    const auto *bytes = reinterpret_cast<const std::uint8_t *>(reply.data());
    // Delay QImage detachment until the first changed run in a snapshot.
    int result = NRP_NO_SPACE;
    const auto *base = reinterpret_cast<const std::uint16_t *>(previous_.constBits());
    if (!screenChanged_ && base)
        result = nrp_screen_decode_packed(bytes, reply.size(), snapshotId_, &pixelOffset_, nullptr, base);
    if (result == NRP_NO_SPACE) {
        if (snapshot_.isNull())
            snapshot_ = QImage(NRP_WIDTH, NRP_HEIGHT, QImage::Format_RGB16);
        result = nrp_screen_decode_packed(bytes, reply.size(), snapshotId_, &pixelOffset_,
                                          reinterpret_cast<std::uint16_t *>(snapshot_.bits()), base);
        screenChanged_ = true;
    }
    if (result != NRP_OK) {
        error = QStringLiteral("Invalid RGB565 snapshot or pixel offset.");
        ready_ = false;
        return false;
    }
    if (pixelOffset_ == NRP_PIXELS) {
        if (screenChanged_) {
            frame = snapshot_;
            previous_ = snapshot_;
        }
        complete = true;
        screenChanged_ = false;
        pixelOffset_ = 0;
    }
    return true;
}

bool AgentSession::close(int timeoutMs, QString &error)
{
    if (busy_) {
        transport_.close();
        ready_ = false;
        error = QStringLiteral("An agent request is already in progress.");
        return false;
    }
    QByteArrayView reply;
    bool result = false;
    if (waitingForScreen()) {
        // The peer still owes a reply. Sending CLOSE here would interleave requests.
        pendingScreen_ = 0;
        result = true;
    } else if (requireHello(error)) {
        const QDeadlineTimer deadline(timeoutMs, Qt::PreciseTimer);
        const auto sequence = sequence_;
        result = request(NRP_CLOSE, NRP_CLOSE_ACK, {}, reply,
                         static_cast<int>(deadline.remainingTime()), error);
        if (result && !reply.isEmpty()) {
            error = QStringLiteral("Invalid agent CLOSE acknowledgement.");
            result = false;
        }
        if (result) {
            QScopedValueRollback<bool> guard(busy_, true);
            std::size_t size = 0;
            const int encoded = nrp_encode(outbound_.data(), outbound_.size(), NRP_CLOSE_CONFIRM,
                                           sequence, 0, 0, nullptr, 0, &size);
            const int wait = static_cast<int>(std::min<qint64>(
                deadline.remainingTime(), std::numeric_limits<int>::max()));
            if (encoded != NRP_OK) {
                error = QStringLiteral("Cannot encode agent CLOSE confirmation (%1).").arg(encoded);
                result = false;
            } else if (wait <= 0) {
                error = QStringLiteral("Agent close timed out.");
                result = false;
            } else if (!transport_.write(std::span<const std::uint8_t>(outbound_.data(), size), wait, error)) {
                if (error.isEmpty())
                    error = QStringLiteral("Cannot write agent CLOSE confirmation.");
                result = false;
            } else if (deadline.hasExpired()) {
                error = QStringLiteral("Agent close timed out.");
                result = false;
            }
        }
    }
    transport_.close();
    ready_ = false;
    nrp_reassembler_reset(&assembly_);
    return result;
}

bool AgentSession::request(std::uint8_t type, std::uint8_t replyType, QByteArrayView payload,
                           QByteArrayView &reply, int timeoutMs, QString &error)
{
    error.clear();
    if (busy_) {
        error = QStringLiteral("An agent request is already in progress.");
        return false;
    }
    if (timeoutMs <= 0) {
        error = QStringLiteral("Agent request timeout must be positive.");
        return false;
    }
    if (payload.size() > messageCapacity_) {
        error = QStringLiteral("Agent message exceeds the negotiated capacity.");
        return false;
    }
    QScopedValueRollback<bool> guard(busy_, true);
    const QDeadlineTimer deadline(timeoutMs, Qt::PreciseTimer);
    const auto remaining = [&deadline]() {
        return static_cast<int>(std::min<qint64>(deadline.remainingTime(), std::numeric_limits<int>::max()));
    };
    if (waitingForScreen() && type != NRP_SCREEN) {
        error = QStringLiteral("Waiting for the previous screen reply.");
        return false;
    }
    const auto sequence = waitingForScreen() ? pendingScreen_ : sequence_;
    if (!waitingForScreen()) {
        sequence_ = sequence_ == std::numeric_limits<std::uint32_t>::max() ? 1 : sequence_ + 1;
        nrp_reassembler_init(&assembly_, message_.data(), static_cast<std::size_t>(messageCapacity_));
    }
    const auto total = static_cast<std::uint32_t>(payload.size());
    std::uint32_t offset = 0;
    while (!waitingForScreen()) {
        const auto count = std::min<std::uint32_t>(total - offset, frameCapacity_ - NRP_HEADER_SIZE);
        std::size_t size = 0;
        const auto *bytes = count == 0 ? nullptr
            : reinterpret_cast<const std::uint8_t *>(payload.data()) + offset;
        const int encoded = nrp_encode(outbound_.data(), outbound_.size(), type, sequence,
                                       total, offset, bytes, count, &size);
        if (encoded != NRP_OK) {
            error = QStringLiteral("Cannot encode agent frame (%1).").arg(encoded);
            return false;
        }
        const int wait = remaining();
        if (wait <= 0) {
            error = QStringLiteral("Agent request timed out.");
            return false;
        }
        if (!transport_.write(std::span<const std::uint8_t>(outbound_.data(), size), wait, error)) {
            if (error.isEmpty())
                error = QStringLiteral("Cannot write agent frame.");
            return false;
        }
        offset += count;
        if (offset == total)
            break;
    }

    pendingScreen_ = 0;
    for (;;) {
        const int wait = remaining();
        const auto size = wait > 0 ? transport_.read(inbound_, wait, error) : 0;
        if (size == 0) {
            // Preserve the sequence and any fragments. USB can pause for the
            // lifetime of an Ndless application, then deliver this same reply.
            if (type == NRP_SCREEN)
                pendingScreen_ = sequence;
            error = QStringLiteral("Agent request timed out.");
            return false;
        }
        if (size < 0) {
            if (error.isEmpty())
                error = QStringLiteral("Cannot read agent frame.");
            return false;
        }
        if (type != NRP_SCREEN && remaining() <= 0) {
            error = QStringLiteral("Agent request timed out.");
            return false;
        }
        if (size > frameCapacity_) {
            error = QStringLiteral("Agent frame exceeds the negotiated capacity.");
            return false;
        }
        nrp_frame frame{};
        const int decoded = nrp_decode(&frame, inbound_.data(), static_cast<std::size_t>(size));
        if (decoded != NRP_OK) {
            error = QStringLiteral("Invalid agent frame (%1).").arg(decoded);
            return false;
        }
        if (frame.sequence != sequence || (frame.type != replyType && frame.type != NRP_ERROR)) {
            error = QStringLiteral("Unexpected agent response sequence or type.");
            return false;
        }
        if (type == NRP_HELLO && frame.type == NRP_HELLO_REPLY
            && (frame.total_size != NRP_HELLO_REPLY_SIZE || frame.offset != 0
                || frame.payload_size != NRP_HELLO_REPLY_SIZE)) {
            error = QStringLiteral("Agent HELLO reply must be one complete frame.");
            return false;
        }
        const int assembled = nrp_reassemble(&assembly_, &frame);
        if (assembled != NRP_OK && assembled != NRP_INCOMPLETE) {
            error = QStringLiteral("Invalid agent message fragments (%1).").arg(assembled);
            return false;
        }
        if (assembled == NRP_INCOMPLETE)
            continue;
        if (frame.type == NRP_ERROR) {
            if (assembly_.total_size == 2)
                error = QStringLiteral("Agent returned protocol error %1.").arg(nrp_get_u16(message_.data()));
            else
                error = QStringLiteral("Invalid agent ERROR payload.");
            return false;
        }
        reply = QByteArrayView(reinterpret_cast<const char *>(message_.data()), assembly_.total_size);
        return true;
    }
}

} // namespace nremote
