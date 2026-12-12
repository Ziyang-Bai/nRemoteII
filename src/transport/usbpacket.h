// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QString>

namespace nremote::usb {

constexpr qsizetype MaxPayload = 1440;
constexpr qsizetype MaxNnseSize = 1484;

struct NnsePacket {
    quint8 misc = 0;
    quint8 service = 4;
    quint8 source = 0xfe;
    quint8 destination = 1;
    quint8 unknown = 0;
    quint8 flags = 1;
    quint16 sequence = 0;
    QByteArray payload;
};

quint16 nnseChecksum(QByteArrayView data);
QByteArray encodeNnse(const NnsePacket &packet);
bool isForHost(const NnsePacket &packet);
NnsePacket acknowledge(const NnsePacket &packet);
bool matchesAck(const NnsePacket &sent, const NnsePacket &received);

struct NnseClock {
    quint32 unixSeconds = 0;
    qint32 standardSecondsWest = 0;
    quint32 daylightSaving = 0;
};

class NnseLink {
public:
    void reset();
    NnsePacket forceRelease() const;
    NnsePacket packet(quint8 service, QByteArray payload, quint8 flags = 0);
    // Control reply (1), new data (2), no delivery (0), or invalid input (-1).
    int receive(const NnsePacket &packet, const NnseClock &clock, NnsePacket &reply, QString &error);
    bool ready() const { return addressed && streamStarted && clockReplied; }

private:
    quint16 sequence = 1;
    quint8 peer = 1;
    quint8 state = 0;
    QByteArray identity;
    bool addressed = false;
    bool streamCreated = false;
    bool streamStarted = false;
    bool clockReplied = false;
    quint16 receivedSequence = 0;
    bool receivedData = false;
};

class NnseDecoder {
public:
    bool append(QByteArrayView data, QString &error);
    // One packet, incomplete input, or invalid input. Invalid input is fatal.
    int next(NnsePacket &packet, QString &error);
    void clear();

private:
    QByteArray buffer;
    bool paddingPending = false;
};

struct NavPacket {
    quint16 source = 0x6400;
    quint16 sourceService = 0x8000;
    quint16 destination = 0x6401;
    quint16 destinationService = 0;
    quint8 ack = 0;
    quint8 sequence = 0;
    QByteArray payload;
};

NavPacket addressAssignment(quint16 maxPayload);
quint16 navChecksum(QByteArrayView data);
QByteArray encodeNavNet(const NavPacket &packet);
bool decodeNavNet(QByteArrayView bytes, NavPacket &packet, QString &error);
// 1: application, 0: ACK, 2: peer close, -1: service/address error.
int servicePacket(const NavPacket &packet, quint16 service, QString &error);

class NavStream {
public:
    void reset();
    quint8 nextSequence();
    // As servicePacket; duplicates and address control also return zero.
    int receive(const NavPacket &packet, quint16 service, QString &error);
    bool isClosed() const { return closed; }

private:
    quint8 tx = 1;
    quint8 rx = 1;
    bool closed = false;
};

}
