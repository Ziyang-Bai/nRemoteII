// SPDX-License-Identifier: GPL-3.0-only
// Adapted from libnspire-sys 0.3.4 (Daniel Tang and contributors).
// Upstream GPL-3.0-or-later; GPLv3 selected. See THIRD_PARTY_NOTICES.md.
#include "usbpacket.h"

#include <QtEndian>

#include <algorithm>
#include <utility>

namespace nremote::usb {

quint16 nnseChecksum(QByteArrayView data)
{
    quint32 sum = 0;
    qsizetype i = 0;
    for (; i + 1 < data.size(); i += 2)
        sum += qFromBigEndian<quint16>(data.data() + i);
    if (i < data.size())
        sum += quint32(quint8(data[i])) << 8;
    while (sum >> 16)
        sum = (sum & 0xffff) + (sum >> 16);
    return quint16(~sum);
}

QByteArray encodeNnse(const NnsePacket &packet)
{
    if (packet.payload.size() > MaxNnseSize - 12)
        return {};
    QByteArray bytes(12 + packet.payload.size(), '\0');
    bytes[0] = char(packet.misc);
    bytes[1] = char(packet.service);
    bytes[2] = char(packet.source);
    bytes[3] = char(packet.destination);
    bytes[4] = char(packet.unknown);
    bytes[5] = char(packet.flags);
    qToBigEndian<quint16>(quint16(bytes.size()), bytes.data() + 6);
    qToBigEndian(packet.sequence, bytes.data() + 8);
    if (!packet.payload.isEmpty())
        std::copy(packet.payload.cbegin(), packet.payload.cend(), bytes.begin() + 12);
    qToBigEndian(nnseChecksum(bytes), bytes.data() + 10);
    return bytes;
}

NnsePacket acknowledge(const NnsePacket &packet)
{
    NnsePacket ack = packet;
    ack.service |= 0x80;
    ack.source = packet.destination;
    ack.destination = packet.source;
    ack.flags &= ~quint8(1);
    ack.payload.clear();
    return ack;
}

bool isForHost(const NnsePacket &packet)
{
    return packet.destination == 0xfe || packet.destination == 0xff;
}

bool matchesAck(const NnsePacket &sent, const NnsePacket &received)
{
    return received.service == (sent.service | 0x80)
        && received.source == sent.destination && received.destination == sent.source
        && received.sequence == sent.sequence && received.payload.isEmpty()
        && !(received.flags & 1);
}

void NnseLink::reset()
{
    sequence = 1;
    peer = 1;
    state = 0;
    identity.clear();
    addressed = false;
    streamCreated = false;
    streamStarted = false;
    clockReplied = false;
    receivedData = false;
}

NnsePacket NnseLink::forceRelease() const
{
    NnsePacket release;
    release.service = 1;
    release.flags = 0;
    release.payload = QByteArray(1, '\x01');
    return release;
}

NnsePacket NnseLink::packet(quint8 service, QByteArray payload, quint8 flags)
{
    NnsePacket outgoing;
    outgoing.service = service;
    outgoing.destination = peer;
    outgoing.flags = flags;
    outgoing.sequence = sequence++;
    outgoing.payload = std::move(payload);
    return outgoing;
}

int NnseLink::receive(const NnsePacket &incoming, const NnseClock &clock,
                      NnsePacket &reply, QString &error)
{
    // A stopped stream has settled by the next receive, without a worker thread.
    if (state == 4)
        state = 0;
    if (!isForHost(incoming))
        return 0;
    switch (incoming.service) {
    case 1: {
        if (incoming.payload.size() != 65
            || (incoming.payload[0] != 0 && incoming.payload[0] != 3)
            || (incoming.source != 0xff && (incoming.source < 1 || incoming.source > 0xb4))) {
            error = QStringLiteral("Invalid NNSE address request");
            return -1;
        }
        const bool known = addressed && QByteArrayView(identity) == QByteArrayView(incoming.payload).sliced(1);
        quint8 status = 0x80;
        if (incoming.source != 0xff)
            status = known ? (incoming.payload[0] == 3 ? 0x83 : 0x80) : 0x82;
        peer = incoming.source == 0xff ? 1 : incoming.source;
        identity = incoming.payload.sliced(1);
        addressed = true;
        receivedData = false;
        streamCreated = false;
        streamStarted = false;
        clockReplied = false;
        state = 0;
        reply = packet(1, QByteArray(1, char(status)));
        return 1;
    }
    case 2: {
        if (incoming.payload != QByteArray(1, '\0')) {
            error = QStringLiteral("Invalid NNSE time request");
            return -1;
        }
        QByteArray time(17, '\0');
        time[0] = '\x80';
        qToBigEndian(clock.unixSeconds, time.data() + 1);
        qToBigEndian(clock.standardSecondsWest, time.data() + 9);
        qToBigEndian(clock.daylightSaving, time.data() + 13);
        reply = packet(2, std::move(time));
        clockReplied = true;
        return 1;
    }
    case 4:
        if (receivedData && incoming.sequence == receivedSequence)
            return 0;
        receivedSequence = incoming.sequence;
        receivedData = true;
        if (streamCreated && streamStarted)
            state = 1;
        return 2;
    case 8: {
        if (incoming.payload.isEmpty()) {
            error = QStringLiteral("Invalid NNSE service 08 request");
            return -1;
        }
        const quint8 command = quint8(incoming.payload[0]);
        if (command >= 0x80)
            return 0;
        if (incoming.payload.size() != 1 || command > 2) {
            error = QStringLiteral("Invalid NNSE service 08 request");
            return -1;
        }
        if (command == 1) {
            state = state == 0 || state == 3 ? 3 : 2;
            streamCreated = true;
            streamStarted = true;
        } else if (command == 2) {
            state = streamCreated ? 4 : 0;
            streamStarted = false;
        }
        QByteArray status(2, '\0');
        status[0] = char(command | 0x80);
        status[1] = char(state);
        reply = packet(8, std::move(status));
        return 1;
    }
    default:
        return 0;
    }
}

bool NnseDecoder::append(QByteArrayView data, QString &error)
{
    if (data.size() > MaxNnseSize * 4 - buffer.size()) {
        error = QStringLiteral("NNSE receive buffer limit exceeded");
        return false;
    }
    buffer.append(data.data(), data.size());
    return true;
}

int NnseDecoder::next(NnsePacket &packet, QString &error)
{
    if (paddingPending) {
        if (buffer.isEmpty())
            return 0;
        buffer.remove(0, 1);
        paddingPending = false;
    }
    if (buffer.size() < 12)
        return 0;
    const auto length = qFromBigEndian<quint16>(buffer.constData() + 6);
    if (length < 12 || length > MaxNnseSize) {
        error = QStringLiteral("Invalid NNSE packet length %1").arg(length);
        return -1;
    }
    if (buffer.size() < length)
        return 0;
    const QByteArrayView bytes(buffer.constData(), length);
    if (nnseChecksum(bytes) != 0) {
        error = QStringLiteral("NNSE checksum mismatch");
        return -1;
    }
    const quint8 service = quint8(bytes[1]);
    if ((service & 0x7f) < 1 || (service & 0x7f) > 8
        || ((service & 0x80) && (length != 12 || (quint8(bytes[5]) & 1)))) {
        error = QStringLiteral("Invalid NNSE service or acknowledgment");
        return -1;
    }
    packet.misc = quint8(bytes[0]);
    packet.service = service;
    packet.source = quint8(bytes[2]);
    packet.destination = quint8(bytes[3]);
    packet.unknown = quint8(bytes[4]);
    packet.flags = quint8(bytes[5]);
    packet.sequence = qFromBigEndian<quint16>(bytes.data() + 8);
    packet.payload = QByteArray(bytes.data() + 12, length - 12);
    buffer.remove(0, length);
    paddingPending = length % 64 == 0;
    return 1;
}

void NnseDecoder::clear()
{
    buffer.clear();
    paddingPending = false;
}

NavPacket addressAssignment(quint16 maxPayload)
{
    NavPacket packet;
    packet.sourceService = 0x4003;
    packet.destinationService = 0x4003;
    packet.sequence = 1;
    packet.payload = QByteArray::fromHex("6401ff0000000000");
    qToBigEndian(maxPayload, packet.payload.data() + 6);
    return packet;
}

quint16 navChecksum(QByteArrayView data)
{
    quint16 crc = 0;
    for (char byte : data) {
        const quint16 a = (quint16(quint8(byte)) << 8) | (crc >> 8);
        crc &= 0xff;
        const quint16 t = quint16((((crc & 0x0f) << 4) ^ crc) << 8);
        const quint16 u = t >> 5;
        crc = (u >> 7) ^ a ^ t ^ u;
    }
    return crc;
}

QByteArray encodeNavNet(const NavPacket &packet)
{
    if (packet.payload.size() > MaxPayload)
        return {};
    const bool extended = packet.payload.size() >= 255;
    const qsizetype offset = extended ? 20 : 16;
    QByteArray bytes(offset + packet.payload.size(), '\0');
    qToBigEndian<quint16>(0x54fd, bytes.data());
    qToBigEndian(packet.source, bytes.data() + 2);
    qToBigEndian(packet.sourceService, bytes.data() + 4);
    qToBigEndian(packet.destination, bytes.data() + 6);
    qToBigEndian(packet.destinationService, bytes.data() + 8);
    bytes[12] = extended ? '\xff' : char(packet.payload.size());
    bytes[13] = char(packet.ack);
    bytes[14] = char(packet.sequence);
    if (extended)
        qToBigEndian<quint32>(quint32(packet.payload.size()), bytes.data() + 16);
    if (!packet.payload.isEmpty())
        std::copy(packet.payload.cbegin(), packet.payload.cend(), bytes.begin() + offset);
    qToBigEndian(navChecksum(QByteArrayView(bytes).sliced(16)), bytes.data() + 10);
    quint8 sum = 0;
    for (int i = 0; i < 15; ++i)
        sum += quint8(bytes[i]);
    bytes[15] = char(sum);
    return bytes;
}

bool decodeNavNet(QByteArrayView bytes, NavPacket &packet, QString &error)
{
    if (bytes.size() < 16 || qFromBigEndian<quint16>(bytes.data()) != 0x54fd) {
        error = QStringLiteral("Invalid NavNet header");
        return false;
    }
    quint8 sum = 0;
    for (int i = 0; i < 15; ++i)
        sum += quint8(bytes[i]);
    if (sum != quint8(bytes[15])) {
        error = QStringLiteral("NavNet header checksum mismatch");
        return false;
    }
    quint32 length = quint8(bytes[12]);
    qsizetype offset = 16;
    if (length == 255) {
        if (bytes.size() < 20) {
            error = QStringLiteral("Incomplete NavNet extended header");
            return false;
        }
        length = qFromBigEndian<quint32>(bytes.data() + 16);
        offset = 20;
        if (length < 255) {
            error = QStringLiteral("Noncanonical NavNet extended length");
            return false;
        }
    }
    if (length > MaxPayload || bytes.size() != offset + length) {
        error = QStringLiteral("Invalid NavNet payload length %1").arg(length);
        return false;
    }
    if (navChecksum(bytes.sliced(16)) != qFromBigEndian<quint16>(bytes.data() + 10)) {
        error = QStringLiteral("NavNet payload checksum mismatch");
        return false;
    }
    packet.source = qFromBigEndian<quint16>(bytes.data() + 2);
    packet.sourceService = qFromBigEndian<quint16>(bytes.data() + 4);
    packet.destination = qFromBigEndian<quint16>(bytes.data() + 6);
    packet.destinationService = qFromBigEndian<quint16>(bytes.data() + 8);
    packet.ack = quint8(bytes[13]);
    packet.sequence = quint8(bytes[14]);
    packet.payload = QByteArray(bytes.data() + offset, length);
    return true;
}

int servicePacket(const NavPacket &packet, quint16 service, QString &error)
{
    if (packet.source != 0x6401 || packet.destination != 0x6400) {
        error = QStringLiteral("Unexpected NavNet address");
        return -1;
    }
    if (packet.sourceService == 0x00d3 || packet.sourceService == 0x00fe
        || packet.sourceService == 0x00ff) {
        if (packet.ack != 0x0a || packet.payload.size() != 2) {
            error = QStringLiteral("Invalid NavNet acknowledgment");
            return -1;
        }
        const quint16 acknowledged = qFromBigEndian<quint16>(packet.payload.constData());
        const bool addressControl = packet.destinationService == 0x4003 && acknowledged == 0x4003;
        if ((!addressControl && packet.destinationService != 0x8000)
            || (acknowledged != service && !addressControl)) {
            error = QStringLiteral("NavNet acknowledgment service mismatch");
            return -1;
        }
        if (packet.sourceService == 0x00d3) {
            error = QStringLiteral("Calculator service %1 is unavailable (NavNet 00D3)")
                .arg(acknowledged, 4, 16, QChar('0'));
            return -1;
        }
        if (packet.sourceService == 0x00fe) {
            error = QStringLiteral("Calculator rejected service %1 packet (NavNet NAK 00FE)")
                .arg(acknowledged, 4, 16, QChar('0'));
            return -1;
        }
        return 0;
    }
    if (packet.destinationService != 0x8000) {
        error = QStringLiteral("Unexpected NavNet local service");
        return -1;
    }
    if (packet.sourceService == 0x40de) {
        if (packet.ack != 0 || packet.payload.size() != 2
            || qFromBigEndian<quint16>(packet.payload.constData()) != service) {
            error = QStringLiteral("Invalid NavNet peer close");
            return -1;
        }
        return 2;
    }
    if (packet.sourceService != service || packet.ack != 0 || packet.payload.isEmpty()) {
        error = QStringLiteral("Unexpected NavNet service, flags, or empty application packet");
        return -1;
    }
    return 1;
}

void NavStream::reset()
{
    tx = 1;
    rx = 1;
    closed = false;
}

quint8 NavStream::nextSequence()
{
    const quint8 sequence = tx;
    tx = tx == 255 ? 1 : tx + 1;
    return sequence;
}

int NavStream::receive(const NavPacket &packet, quint16 service, QString &error)
{
    if (packet.source == 0x6401 && packet.destination == 0x6400
        && packet.sourceService == 0x4003 && packet.destinationService == 0x4003) {
        if (packet.ack != 0 || packet.sequence > 1) {
            error = QStringLiteral("Invalid NavNet address control");
            return -1;
        }
        reset();
        return 0;
    }
    const int kind = servicePacket(packet, service, error);
    if (kind <= 0)
        return kind;
    // CX II USB also carries unsequenced NI data, ordered by the NNSE transport.
    if (packet.sequence != 0 && packet.sequence != rx) {
        if (packet.sequence < rx || (rx == 1 && packet.sequence == 255))
            return 0;
        error = QStringLiteral("NavNet stream sequence %1 is ahead of expected %2")
            .arg(packet.sequence).arg(rx);
        return -1;
    }
    if (closed) {
        if (kind == 2)
            return 0;
        error = QStringLiteral("NavNet application packet after peer close");
        return -1;
    }
    if (packet.sequence != 0)
        rx = rx == 255 ? 1 : rx + 1;
    closed = kind == 2;
    return kind;
}

}
