// SPDX-License-Identifier: GPL-3.0-only
#include "transport/nativeusbtransport.h"
#include "transport/usbpacket.h"

#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest>

using namespace nremote::usb;

class UsbPacketTest : public QObject {
    Q_OBJECT

private slots:
#ifdef Q_OS_WIN
    void missingInterface()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        nremote::NativeUsbTransport transport(dir.filePath("missing"));
        QString error;
        QVERIFY(!transport.open(1, 1000, error));
        QVERIFY(error.startsWith("Exclusive calculator interface open: "));
        QVERIFY2(error.endsWith(" (2)"), qPrintable(error));
    }
#endif

    void bootstrapAddresses()
    {
        NnsePacket request;
        request.service = 1;
        for (quint8 source : {quint8(0), quint8(1), quint8(0xff)}) {
            request.source = source;
            for (quint8 destination : {quint8(0xfe), quint8(0xff)}) {
                request.destination = destination;
                QVERIFY(isForHost(request));
                const NnsePacket ack = acknowledge(request);
                QCOMPARE(ack.destination, source);
            }
        }
        request.destination = 0x12;
        QVERIFY(!isForHost(request));
    }

    void forceRelease()
    {
        NnseLink link;
        QVERIFY(!link.ready());
        const QByteArray wire = QByteArray::fromHex("0001fe010000000d000000f001");
        QCOMPARE(encodeNnse(link.forceRelease()), wire);
        QCOMPARE(link.packet(4, {}, 1).sequence, quint16(1));
        QCOMPARE(encodeNnse(link.forceRelease()), wire);
        QCOMPARE(link.packet(4, {}, 1).sequence, quint16(2));
        link.reset();
        QVERIFY(!link.ready());
        QCOMPARE(link.packet(4, {}, 1).sequence, quint16(1));
    }

    void bootstrap()
    {
        NnseLink link;
        NnsePacket request;
        request.source = 0xff;
        request.destination = 0xfe;
        request.service = 1;
        request.payload = QByteArray(65, '\0');
        NnsePacket reply;
        QString error;
        QCOMPARE(link.receive(request, {0x12345678}, reply, error), 1);
        QCOMPARE(reply.source, quint8(0xfe));
        QCOMPARE(reply.destination, quint8(1));
        QCOMPARE(reply.service, quint8(1));
        QCOMPARE(reply.flags, quint8(0));
        QCOMPARE(reply.sequence, quint16(1));
        QCOMPARE(reply.payload, QByteArray::fromHex("80"));
        QVERIFY(!link.ready());

        request.source = 1;
        request.service = 2;
        request.payload = QByteArray(1, '\0');
        QCOMPARE(link.receive(request, {0x12345678}, reply, error), 1);
        QCOMPARE(reply.service, quint8(2));
        QCOMPARE(reply.sequence, quint16(2));
        QCOMPARE(reply.payload, QByteArray::fromHex("8012345678000000000000000000000000"));
        QVERIFY(!link.ready());

        request.service = 8;
        request.payload = QByteArray::fromHex("01");
        QCOMPARE(link.receive(request, {}, reply, error), 1);
        QCOMPARE(reply.service, quint8(8));
        QCOMPARE(reply.sequence, quint16(3));
        QCOMPARE(reply.payload, QByteArray::fromHex("8103"));
        QVERIFY(link.ready());

        const NnsePacket data = link.packet(4, QByteArrayLiteral("NI"), 1);
        QCOMPARE(data.sequence, quint16(4));
        QCOMPARE(data.destination, quint8(1));
        QCOMPARE(data.flags, quint8(1));
        QCOMPARE(data.payload, QByteArrayLiteral("NI"));
        request.service = 4;
        request.payload = QByteArrayLiteral("NI");
        QCOMPARE(link.receive(request, {}, reply, error), 2);
        request.service = 8;
        request.payload = QByteArray(1, '\0');
        QCOMPARE(link.receive(request, {}, reply, error), 1);
        QCOMPARE(reply.payload, QByteArray::fromHex("8001"));
        QCOMPARE(reply.sequence, quint16(5));
        QVERIFY(link.ready());
        const NnsePacket ack = acknowledge(request);
        QCOMPARE(ack.sequence, request.sequence);
        QCOMPARE(link.packet(4, {}, 1).sequence, quint16(6));
        request.payload = QByteArray::fromHex("8100");
        QCOMPARE(link.receive(request, {}, reply, error), 0);
        QVERIFY(link.ready());
        request.payload = QByteArray::fromHex("02");
        QCOMPARE(link.receive(request, {}, reply, error), 1);
        QCOMPARE(reply.sequence, quint16(7));
        QCOMPARE(reply.payload, QByteArray::fromHex("8204"));
        QVERIFY(!link.ready());
        request.service = 4;
        QCOMPARE(link.receive(request, {}, reply, error), 0);
        QVERIFY(!link.ready());
        request.service = 8;
        request.payload = QByteArray(1, '\0');
        QCOMPARE(link.receive(request, {}, reply, error), 1);
        QCOMPARE(reply.payload, QByteArray::fromHex("8000"));
        request.payload = QByteArray::fromHex("01");
        QCOMPARE(link.receive(request, {}, reply, error), 1);
        QCOMPARE(reply.payload, QByteArray::fromHex("8103"));
        QVERIFY(link.ready());
        link.reset();
        QVERIFY(!link.ready());
        QCOMPARE(link.packet(4, {}, 1).sequence, quint16(1));
    }

    void clockOffsets_data()
    {
        QTest::addColumn<qint32>("secondsWest");
        QTest::addColumn<quint32>("dst");
        QTest::addColumn<QByteArray>("wire");
        QTest::newRow("utc") << qint32(0) << quint32(0)
            << QByteArray::fromHex("8012345678000000000000000000000000");
        QTest::newRow("west") << qint32(28800) << quint32(0)
            << QByteArray::fromHex("8012345678000000000000708000000000");
        QTest::newRow("east") << qint32(-28800) << quint32(0)
            << QByteArray::fromHex("801234567800000000ffff8f8000000000");
        QTest::newRow("daylight") << qint32(28800) << quint32(1)
            << QByteArray::fromHex("8012345678000000000000708000000001");
    }

    void clockOffsets()
    {
        QFETCH(qint32, secondsWest);
        QFETCH(quint32, dst);
        QFETCH(QByteArray, wire);
        NnseLink link;
        NnsePacket request;
        request.source = 1;
        request.destination = 0xfe;
        request.service = 2;
        request.payload = QByteArray(1, '\0');
        const NnseClock clock{0x12345678, secondsWest, dst};
        NnsePacket reply;
        QString error;
        QCOMPARE(link.receive(request, clock, reply, error), 1);
        QCOMPARE(reply.payload, wire);
    }

    void streamControl()
    {
        NnseLink link;
        NnsePacket request;
        request.service = 8;
        request.source = 1;
        request.destination = 0xfe;
        request.payload = QByteArray::fromHex("02");
        NnsePacket reply;
        QString error;
        QCOMPARE(link.receive(request, {}, reply, error), 1);
        QCOMPARE(reply.payload, QByteArray::fromHex("8200"));
        request.payload = QByteArray(1, '\0');
        QCOMPARE(link.receive(request, {}, reply, error), 1);
        QCOMPARE(reply.payload, QByteArray::fromHex("8000"));
        request.payload = QByteArray::fromHex("01");
        QCOMPARE(link.receive(request, {}, reply, error), 1);
        QCOMPARE(reply.payload, QByteArray::fromHex("8103"));
        QCOMPARE(link.receive(request, {}, reply, error), 1);
        QCOMPARE(reply.payload, QByteArray::fromHex("8103"));
        QVERIFY(!link.ready());

        request.service = 4;
        QCOMPARE(link.receive(request, {}, reply, error), 2);
        request.service = 8;
        QCOMPARE(link.receive(request, {}, reply, error), 1);
        QCOMPARE(reply.payload, QByteArray::fromHex("8102"));
        request.payload = QByteArray(1, '\0');
        QCOMPARE(link.receive(request, {}, reply, error), 1);
        QCOMPARE(reply.payload, QByteArray::fromHex("8002"));
        request.service = 4;
        QCOMPARE(link.receive(request, {}, reply, error), 0);
        request.service = 8;
        request.payload = QByteArray::fromHex("02");
        QCOMPARE(link.receive(request, {}, reply, error), 1);
        QCOMPARE(reply.payload, QByteArray::fromHex("8204"));
        QVERIFY(!link.ready());
        request.payload = QByteArray(1, '\0');
        QCOMPARE(link.receive(request, {}, reply, error), 1);
        QCOMPARE(reply.payload, QByteArray::fromHex("8000"));
        request.payload = QByteArray::fromHex("01");
        QCOMPARE(link.receive(request, {}, reply, error), 1);
        QCOMPARE(reply.payload, QByteArray::fromHex("8103"));
    }

    void addressRebind_data()
    {
        QTest::addColumn<bool>("known");
        QTest::addColumn<int>("source");
        QTest::addColumn<int>("command");
        QTest::addColumn<int>("status");
        QTest::newRow("new") << false << 0xff << 0 << 0x80;
        QTest::newRow("new-reset") << false << 0xff << 3 << 0x80;
        QTest::newRow("requested") << false << 0x27 << 0 << 0x82;
        QTest::newRow("requested-reset") << false << 0xb4 << 3 << 0x82;
        QTest::newRow("known-new") << true << 0xff << 0 << 0x80;
        QTest::newRow("known-new-reset") << true << 0xff << 3 << 0x80;
        QTest::newRow("known-requested") << true << 0x27 << 0 << 0x80;
        QTest::newRow("known-reset") << true << 0x27 << 3 << 0x83;
    }

    void addressRebind()
    {
        QFETCH(bool, known);
        QFETCH(int, source);
        QFETCH(int, command);
        QFETCH(int, status);
        NnseLink link;
        NnsePacket request;
        request.service = 1;
        request.source = 0xff;
        request.destination = 0xff;
        request.payload = QByteArray(65, '\0');
        request.payload[64] = '\x7f';
        NnsePacket reply;
        QString error;
        QCOMPARE(link.receive(request, {}, reply, error), 1);
        const QByteArray identity = request.payload.sliced(1);
        request.source = 1;
        request.service = 8;
        request.payload = QByteArray::fromHex("01");
        QCOMPARE(link.receive(request, {}, reply, error), 1);
        request.service = 2;
        request.payload = QByteArray(1, '\0');
        QCOMPARE(link.receive(request, {}, reply, error), 1);
        QVERIFY(link.ready());

        request.service = 1;
        request.source = quint8(source);
        request.payload = QByteArray(1, char(command)) + identity;
        if (!known)
            request.payload[64] = '\x7e';
        QCOMPARE(link.receive(request, {}, reply, error), 1);
        QCOMPARE(reply.payload, QByteArray(1, char(status)));
        QCOMPARE(reply.destination, quint8(source == 0xff ? 1 : source));
        QCOMPARE(reply.sequence, quint16(4));
        QVERIFY(!link.ready());
        const NnsePacket data = link.packet(4, {}, 1);
        QCOMPARE(data.destination, reply.destination);
        QCOMPARE(data.sequence, quint16(5));

        link.reset();
        QCOMPARE(link.receive(request, {}, reply, error), 1);
        QCOMPARE(reply.payload, QByteArray(1, char(source == 0xff ? 0x80 : 0x82)));
        QCOMPARE(reply.sequence, quint16(1));
        QVERIFY(!link.ready());
    }

    void controlReplies()
    {
        NnseLink link;
        NnsePacket request;
        request.service = 8;
        request.source = 1;
        request.destination = 0xfe;
        NnsePacket reply;
        QString error;
        for (quint8 command : {quint8(0x80), quint8(0x81), quint8(0x82), quint8(0xff)}) {
            request.payload = QByteArray(1, char(command));
            QCOMPARE(link.receive(request, {}, reply, error), 0);
            request.payload.append('\x03');
            QCOMPARE(link.receive(request, {}, reply, error), 0);
        }
        request.service = 0x88;
        request.payload.clear();
        QCOMPARE(link.receive(request, {}, reply, error), 0);
        request.service = 3;
        QCOMPARE(link.receive(request, {}, reply, error), 0);
        request.service = 8;
        request.destination = 0x12;
        request.payload = QByteArray::fromHex("01");
        QCOMPARE(link.receive(request, {}, reply, error), 0);
        QVERIFY(!link.ready());
        QCOMPARE(link.packet(4, {}, 1).sequence, quint16(1));
    }

    void invalidControl_data()
    {
        QTest::addColumn<int>("service");
        QTest::addColumn<int>("source");
        QTest::addColumn<QByteArray>("payload");
        QTest::newRow("address-empty") << 1 << 1 << QByteArray();
        QTest::newRow("address-short") << 1 << 1 << QByteArray(64, '\0');
        QTest::newRow("address-long") << 1 << 1 << QByteArray(66, '\0');
        QTest::newRow("address-command") << 1 << 1 << (QByteArray(1, '\x01') + QByteArray(64, '\0'));
        QTest::newRow("address-zero") << 1 << 0 << QByteArray(65, '\0');
        QTest::newRow("address-high") << 1 << 0xb5 << QByteArray(65, '\0');
        QTest::newRow("address-host") << 1 << 0xfe << QByteArray(65, '\0');
        QTest::newRow("time-empty") << 2 << 1 << QByteArray();
        QTest::newRow("time-long") << 2 << 1 << QByteArray(2, '\0');
        QTest::newRow("time-command") << 2 << 1 << QByteArray(1, '\x01');
        QTest::newRow("stream-empty") << 8 << 1 << QByteArray();
        QTest::newRow("stream-long") << 8 << 1 << QByteArray(2, '\x01');
        QTest::newRow("stream-command") << 8 << 1 << QByteArray(1, '\x03');
        QTest::newRow("stream-command-high") << 8 << 1 << QByteArray(1, '\x7f');
    }

    void invalidControl()
    {
        QFETCH(int, service);
        QFETCH(int, source);
        QFETCH(QByteArray, payload);
        NnseLink link;
        NnsePacket request;
        request.service = quint8(service);
        request.source = quint8(source);
        request.destination = 0xfe;
        request.payload = payload;
        NnsePacket reply;
        QString error;
        QCOMPARE(link.receive(request, {}, reply, error), -1);
        QVERIFY(!error.isEmpty());
        QVERIFY(!link.ready());
        QCOMPARE(link.packet(4, {}, 1).sequence, quint16(1));
    }

    void duplicateUsbData()
    {
        NnseLink link;
        NnsePacket data;
        data.source = 1;
        data.destination = 0xfe;
        data.sequence = 65535;
        data.payload = QByteArrayLiteral("first");
        NnsePacket reply;
        QString error;
        QCOMPARE(link.receive(data, {}, reply, error), 2);
        data.flags |= 0x08;
        QCOMPARE(link.receive(data, {}, reply, error), 0);
        const NnsePacket ack = acknowledge(data);
        QCOMPARE(ack.service, quint8(0x84));
        QCOMPARE(ack.sequence, data.sequence);
        QCOMPARE(ack.flags, quint8(0x08));
        data.sequence = 0;
        data.payload = QByteArrayLiteral("next");
        QCOMPARE(link.receive(data, {}, reply, error), 2);
        QCOMPARE(link.receive(data, {}, reply, error), 0);
        link.reset();
        QCOMPARE(link.receive(data, {}, reply, error), 2);
    }

    void outerCounterWrap()
    {
        NnseLink link;
        for (quint32 sequence = 1; sequence <= 0xffff; ++sequence)
            QCOMPARE(link.packet(4, {}, 1).sequence, quint16(sequence));
        QCOMPARE(link.packet(4, {}, 1).sequence, quint16(0));
        QCOMPARE(link.packet(4, {}, 1).sequence, quint16(1));
    }

    void niAddressAssignment()
    {
        const NavPacket assignment = addressAssignment(quint16(MaxPayload));
        QCOMPARE(assignment.source, quint16(0x6400));
        QCOMPARE(assignment.destination, quint16(0x6401));
        QCOMPARE(assignment.sourceService, quint16(0x4003));
        QCOMPARE(assignment.destinationService, quint16(0x4003));
        QCOMPARE(assignment.sequence, quint8(1));
        QCOMPARE(assignment.ack, quint8(0));
        const QByteArray wire = QByteArray::fromHex(
            "54fd6400400364014003f98e080001306401ff00000005a0");
        QCOMPARE(encodeNavNet(assignment), wire);
        QString error;
        NavPacket decoded;
        QVERIFY2(decodeNavNet(wire, decoded, error), qPrintable(error));
        QCOMPARE(decoded.payload, QByteArray::fromHex("6401ff00000005a0"));
        for (quint16 max : {quint16(0), quint16(254), quint16(1440), quint16(65535)}) {
            const NavPacket packet = addressAssignment(max);
            QCOMPARE(qFromBigEndian<quint16>(packet.payload.constData() + 6), max);
        }
        QByteArray corrupt = wire;
        corrupt[6] = char(quint8(corrupt[6]) ^ 1);
        QVERIFY(!decodeNavNet(corrupt, decoded, error));
        QVERIFY(error.contains(QStringLiteral("header checksum")));
        corrupt = wire;
        corrupt[23] = char(quint8(corrupt[23]) ^ 1);
        QVERIFY(!decodeNavNet(corrupt, decoded, error));
        QVERIFY(error.contains(QStringLiteral("payload checksum")));
    }

    void knownVectors()
    {
        // Legacy libnspire-sys 0.3.4 frame; stream policy is separate from the codec.
        const QByteArray inner = QByteArray::fromHex("54fd64008000640140200100010000fc01");
        NavPacket request;
        request.destinationService = 0x4020;
        request.payload = QByteArray::fromHex("01");
        QCOMPARE(encodeNavNet(request), inner);
        QCOMPARE(navChecksum(QByteArrayView("123456789", 9)), quint16(0x507f));
        NnsePacket outer;
        outer.sequence = 0x1234;
        outer.payload = inner;
        QCOMPARE(encodeNnse(outer), QByteArray::fromHex(
            "0004fe010001001d12340e8c54fd64008000640140200100010000fc01"));
        const QByteArray odd = QByteArray::fromHex("000201ff0001000d0000fdf000");
        QCOMPARE(nnseChecksum(odd), quint16(0));
        NnseDecoder decoder;
        NnsePacket packet;
        QString error;
        QVERIFY(decoder.append(odd, error));
        QCOMPARE(decoder.next(packet, error), 1);
        QCOMPARE(packet.service, quint8(2));
        QCOMPARE(packet.payload, QByteArray(1, '\0'));
        QCOMPARE(encodeNnse(packet), odd);
    }

    void usbPadding_data()
    {
        QTest::addColumn<int>("length");
        QTest::newRow("64-byte") << 64;
        QTest::newRow("128-byte") << 128;
        QTest::newRow("512-byte") << 512;
    }

    void usbPadding()
    {
        QFETCH(int, length);
        NnsePacket first;
        first.sequence = 1;
        first.payload = QByteArray(length - 12, 'a');
        NnsePacket second = first;
        second.sequence = 2;
        second.payload.fill('b');
        const NnsePacket ack = acknowledge(second);
        const NnsePacket expected[] = {first, second, ack};
        QByteArray wire = encodeNnse(first);
        wire.append(char(0xa5));
        wire.append(encodeNnse(second));
        wire.append('\0');
        wire.append(encodeNnse(ack));
        const QByteArrayView all(wire);
        for (qsizetype split = 0; split <= all.size(); ++split) {
            NnseDecoder decoder;
            QString error;
            int count = 0;
            for (const QByteArrayView part : {all.first(split), all.sliced(split)}) {
                QVERIFY2(decoder.append(part, error), qPrintable(error));
                for (;;) {
                    NnsePacket packet;
                    const int result = decoder.next(packet, error);
                    QVERIFY2(result >= 0, qPrintable(error));
                    if (!result)
                        break;
                    QVERIFY(count < 3);
                    QCOMPARE(packet.service, expected[count].service);
                    QCOMPARE(packet.sequence, expected[count].sequence);
                    QCOMPARE(packet.payload, expected[count].payload);
                    ++count;
                }
            }
            QCOMPARE(count, 3);
        }
    }

    void clearAtUsbBoundary()
    {
        NnsePacket data;
        data.payload = QByteArray(52, 'a');
        NnseDecoder decoder;
        NnsePacket received;
        QString error;
        QVERIFY(decoder.append(encodeNnse(data), error));
        QCOMPARE(decoder.next(received, error), 1);
        decoder.clear();
        const NnsePacket ack = acknowledge(data);
        QVERIFY(decoder.append(encodeNnse(ack), error));
        QCOMPARE(decoder.next(received, error), 1);
        QCOMPARE(received.service, ack.service);
    }

    void partialPackets()
    {
        const QByteArray wire = QByteArray::fromHex(
            "000401fe0001001f0034066354fd6401402064008000128b0300009a010203");
        for (qsizetype split = 0; split < wire.size(); ++split) {
            NnseDecoder decoder;
            NnsePacket packet;
            QString error;
            QVERIFY(decoder.append(QByteArrayView(wire).first(split), error));
            QCOMPARE(decoder.next(packet, error), 0);
            QVERIFY(decoder.append(QByteArrayView(wire).sliced(split), error));
            QCOMPARE(decoder.next(packet, error), 1);
            NavPacket inner;
            QVERIFY2(decodeNavNet(packet.payload, inner, error), qPrintable(error));
            QCOMPARE(servicePacket(inner, 0x4020, error), 1);
            QCOMPARE(inner.payload, QByteArray::fromHex("010203"));
            QCOMPARE(decoder.next(packet, error), 0);
        }
    }

    void ackInterleaving()
    {
        const QByteArray incoming = QByteArray::fromHex(
            "000401fe0001001f0034066354fd6401402064008000128b0300009a010203");
        const QByteArray acknowledgment = QByteArray::fromHex("008401fe0000000c1234eb3d");
        NnsePacket outgoing;
        outgoing.sequence = 0x1234;
        NnseDecoder decoder;
        QString error;
        QVERIFY(decoder.append(incoming + acknowledgment, error));
        NnsePacket packet;
        QCOMPARE(decoder.next(packet, error), 1);
        QVERIFY(!matchesAck(outgoing, packet));
        const QByteArray retained = packet.payload;
        const NnsePacket ack = acknowledge(packet);
        QCOMPARE(ack.service, quint8(0x84));
        QCOMPARE(ack.source, quint8(0xfe));
        QCOMPARE(ack.destination, quint8(1));
        QCOMPARE(ack.sequence, quint16(0x34));
        QVERIFY(ack.payload.isEmpty());
        QCOMPARE(nnseChecksum(encodeNnse(ack)), quint16(0));
        QCOMPARE(decoder.next(packet, error), 1);
        QVERIFY(matchesAck(outgoing, packet));
        NavPacket response;
        QVERIFY(decodeNavNet(retained, response, error));
        QCOMPARE(response.payload, QByteArray::fromHex("010203"));
        packet.sequence++;
        QVERIFY(!matchesAck(outgoing, packet));
        packet.sequence--;
        packet.destination = 0xff;
        QVERIFY(!matchesAck(outgoing, packet));
    }

    void ackPreservesHeaderFields()
    {
        NnsePacket packet;
        packet.misc = 0x17;
        packet.unknown = 0x83;
        packet.flags = 9;
        packet.source = 1;
        packet.destination = 0xfe;
        packet.sequence = 0xffff;
        const NnsePacket ack = acknowledge(packet);
        QCOMPARE(ack.misc, packet.misc);
        QCOMPARE(ack.unknown, packet.unknown);
        QCOMPARE(ack.flags, quint8(8));
        QVERIFY(matchesAck(packet, ack));
    }

    void malformedNnse()
    {
        const QByteArray valid = QByteArray::fromHex("000201ff0001000d0000fdf000");
        for (quint16 length : {quint16(0), quint16(11), quint16(MaxNnseSize + 1), quint16(65535)}) {
            QByteArray wire = valid;
            qToBigEndian(length, wire.data() + 6);
            NnseDecoder decoder;
            NnsePacket packet;
            QString error;
            QVERIFY(decoder.append(wire, error));
            QCOMPARE(decoder.next(packet, error), -1);
            QVERIFY(error.contains(QStringLiteral("length")));
        }
        QByteArray corrupt = valid;
        corrupt[12] = 1;
        NnseDecoder decoder;
        NnsePacket packet;
        QString error;
        QVERIFY(decoder.append(QByteArrayView(corrupt).first(12), error));
        QCOMPARE(decoder.next(packet, error), 0);
        QVERIFY(decoder.append(QByteArrayView(corrupt).last(1), error));
        QCOMPARE(decoder.next(packet, error), -1);
        QVERIFY(error.contains(QStringLiteral("checksum")));
        decoder.clear();
        QVERIFY(!decoder.append(QByteArray(MaxNnseSize * 4 + 1, '\0'), error));
        NnsePacket invalidAck;
        invalidAck.service = 0x84;
        invalidAck.flags = 0;
        invalidAck.payload = QByteArray(1, '\0');
        QVERIFY(decoder.append(encodeNnse(invalidAck), error));
        QCOMPARE(decoder.next(packet, error), -1);
    }

    void navNetLengths()
    {
        QString error;
        for (qsizetype length : {qsizetype(0), qsizetype(1), qsizetype(254), qsizetype(255), MaxPayload}) {
            NavPacket original;
            original.destinationService = 0x5001;
            original.payload = QByteArray(length, char(0xa5));
            const QByteArray bytes = encodeNavNet(original);
            QCOMPARE(bytes.size(), length + (length >= 255 ? 20 : 16));
            QCOMPARE(quint8(bytes[12]), quint8(length >= 255 ? 255 : length));
            NavPacket decoded;
            QVERIFY2(decodeNavNet(bytes, decoded, error), qPrintable(error));
            QCOMPARE(decoded.payload, original.payload);
            QVERIFY(!decodeNavNet(QByteArrayView(bytes).chopped(1), decoded, error));
            QVERIFY(!decodeNavNet(bytes + QByteArray(1, '\0'), decoded, error));
        }
        NavPacket tooLarge;
        tooLarge.payload = QByteArray(MaxPayload + 1, '\0');
        QVERIFY(encodeNavNet(tooLarge).isEmpty());
        NavPacket extended;
        extended.payload = QByteArray(255, '\0');
        QByteArray corrupt = encodeNavNet(extended);
        corrupt[19] = char(0xfe);
        NavPacket decoded;
        QVERIFY(!decodeNavNet(corrupt, decoded, error));
        QVERIFY(error.contains(QStringLiteral("length")));
        corrupt = encodeNavNet(extended);
        qToBigEndian<quint32>(0xffffffff, corrupt.data() + 16);
        QVERIFY(!decodeNavNet(corrupt, decoded, error));
        corrupt = encodeNavNet(extended);
        corrupt[20] = 1;
        QVERIFY(!decodeNavNet(corrupt, decoded, error));
        QVERIFY(error.contains(QStringLiteral("payload checksum")));
        corrupt = encodeNavNet(extended);
        qToBigEndian<quint32>(256, corrupt.data() + 16);
        corrupt.append('\0');
        QVERIFY(!decodeNavNet(corrupt, decoded, error));
        QVERIFY(error.contains(QStringLiteral("payload checksum")));
    }

    void navNetChecksums()
    {
        const QByteArray valid = QByteArray::fromHex("54fd6401402064008000128b0300009a010203");
        for (int index : {0, 3, 8, 10, 12, 13, 14, 15, 16, 18}) {
            QByteArray corrupt = valid;
            corrupt[index] = char(quint8(corrupt[index]) ^ 1);
            NavPacket packet;
            QString error;
            QVERIFY(!decodeNavNet(corrupt, packet, error));
            QVERIFY(!error.isEmpty());
        }
    }

    void unavailableService()
    {
        const QByteArray nack = QByteArray::fromHex("54fd640100d3640080002040020a00d94020");
        NavPacket packet;
        QString error;
        QVERIFY(decodeNavNet(nack, packet, error));
        QCOMPARE(servicePacket(packet, 0x4020, error), -1);
        QVERIFY(error.contains(QStringLiteral("unavailable")));
        QVERIFY(error.contains(QStringLiteral("00D3")));
        packet.sourceService = 0x00fe;
        QCOMPARE(servicePacket(packet, 0x4020, error), -1);
        QVERIFY(error.contains(QStringLiteral("NAK 00FE")));
        packet.sourceService = 0x00ff;
        QCOMPARE(servicePacket(packet, 0x4020, error), 0);
        packet.payload[1] = 0x21;
        QCOMPARE(servicePacket(packet, 0x4020, error), -1);
        packet.payload = QByteArray::fromHex("00d3");
        QCOMPARE(servicePacket(packet, 0x4020, error), -1);
    }

    void unexpectedAddressOrService()
    {
        const QByteArray valid = QByteArray::fromHex("54fd6401402064008000128b0300009a010203");
        for (int field = 0; field < 6; ++field) {
            NavPacket packet;
            QString error;
            QVERIFY(decodeNavNet(valid, packet, error));
            switch (field) {
            case 0: packet.source = 0x6402; break;
            case 1: packet.destination = 0x6402; break;
            case 2: packet.sourceService = 0x5001; break;
            case 3: packet.destinationService = 0x8001; break;
            case 4: packet.ack = 0x0a; break;
            case 5: packet.payload.clear(); break;
            }
            QCOMPARE(servicePacket(packet, 0x4020, error), -1);
        }
    }

    void unsequencedUsbPackets()
    {
        NavStream stream;
        NavPacket packet;
        packet.source = 0x6401;
        packet.sourceService = 0x5014;
        packet.destination = 0x6400;
        packet.destinationService = 0x8000;
        packet.payload = QByteArrayLiteral("first");
        QString error;
        QCOMPARE(stream.receive(packet, 0x5014, error), 1);
        packet.payload = QByteArrayLiteral("second");
        QCOMPARE(stream.receive(packet, 0x5014, error), 1);
        packet.sequence = 1;
        QCOMPARE(stream.receive(packet, 0x5014, error), 1);
        packet.sequence = 0;
        packet.sourceService = 0x40de;
        packet.payload = QByteArray::fromHex("5014");
        QCOMPARE(stream.receive(packet, 0x5014, error), 2);
        QVERIFY(stream.isClosed());
        QCOMPARE(stream.receive(packet, 0x5014, error), 0);
        packet.sourceService = 0x5014;
        packet.payload = QByteArrayLiteral("late");
        QCOMPARE(stream.receive(packet, 0x5014, error), -1);
        QVERIFY(error.contains(QStringLiteral("after peer close")));
    }

    void streamSequences()
    {
        NavStream stream;
        NavPacket packet;
        packet.source = 0x6401;
        packet.sourceService = 0x4020;
        packet.destination = 0x6400;
        packet.destinationService = 0x8000;
        packet.payload = QByteArrayLiteral("response");
        QString error;
        for (int round = 0; round < 2; ++round) {
            for (int sequence = 1; sequence <= 255; ++sequence) {
                QCOMPARE(stream.nextSequence(), quint8(sequence));
                packet.sequence = quint8(sequence);
                QCOMPARE(stream.receive(packet, 0x4020, error), 1);
                QCOMPARE(stream.receive(packet, 0x4020, error), 0);
            }
        }
        QCOMPARE(stream.nextSequence(), quint8(1));
        packet.sequence = 0;
        QCOMPARE(stream.receive(packet, 0x4020, error), 1);
        packet.sequence = 2;
        QCOMPARE(stream.receive(packet, 0x4020, error), -1);
        QVERIFY(error.contains(QStringLiteral("ahead")));
        packet.sequence = 1;
        QCOMPARE(stream.receive(packet, 0x4020, error), 1);
        packet.sequence = 3;
        QCOMPARE(stream.receive(packet, 0x4020, error), -1);
        packet.sequence = 2;
        QCOMPARE(stream.receive(packet, 0x4020, error), 1);
        packet.sequence = 1;
        QCOMPARE(stream.receive(packet, 0x4020, error), 0);
        // The counter belongs to the device stream, not the selected service.
        packet.sourceService = 0x5014;
        packet.sequence = 3;
        QCOMPARE(stream.receive(packet, 0x5014, error), 1);
    }

    void streamAddressControl()
    {
        for (quint8 sequence : {quint8(0), quint8(1)}) {
            NavStream stream;
            QCOMPARE(stream.nextSequence(), quint8(1));
            QCOMPARE(stream.nextSequence(), quint8(2));
            NavPacket packet;
            packet.source = 0x6401;
            packet.destination = 0x6400;
            packet.sourceService = 0x4020;
            packet.destinationService = 0x8000;
            packet.sequence = 1;
            packet.payload = QByteArrayLiteral("response");
            QString error;
            QCOMPARE(stream.receive(packet, 0x4020, error), 1);
            NavPacket control = packet;
            control.sourceService = 0x4003;
            control.destinationService = 0x4003;
            control.sequence = sequence;
            QCOMPARE(stream.receive(control, 0x4020, error), 0);
            QCOMPARE(stream.nextSequence(), quint8(1));
            QCOMPARE(stream.receive(packet, 0x4020, error), 1);
            control.sequence = 2;
            QCOMPARE(stream.receive(control, 0x4020, error), -1);
        }
    }

    void streamAcknowledgments()
    {
        NavStream stream;
        NavPacket packet;
        packet.source = 0x6401;
        packet.destination = 0x6400;
        packet.sourceService = 0x00ff;
        packet.destinationService = 0x8000;
        packet.ack = 0x0a;
        packet.sequence = 81;
        packet.payload = QByteArray::fromHex("5014");
        QString error;
        QCOMPARE(stream.receive(packet, 0x5014, error), 0);
        packet.sourceService = 0x00fe;
        QCOMPARE(stream.receive(packet, 0x5014, error), -1);
        QVERIFY(error.contains(QStringLiteral("NAK 00FE")));
        packet.sourceService = 0x00d3;
        QCOMPARE(stream.receive(packet, 0x5014, error), -1);
        QVERIFY(error.contains(QStringLiteral("unavailable")));
        packet.destinationService = 0x8001;
        packet.sourceService = 0x00ff;
        QCOMPARE(stream.receive(packet, 0x5014, error), -1);
        packet.destinationService = 0x4003;
        packet.payload = QByteArray::fromHex("4003");
        QCOMPARE(stream.receive(packet, 0x5014, error), 0);
        packet.sourceService = 0x00fe;
        QCOMPARE(stream.receive(packet, 0x5014, error), -1);
        QVERIFY(error.contains(QStringLiteral("NAK 00FE")));
        packet.sourceService = 0x5014;
        packet.destinationService = 0x8000;
        packet.ack = 0;
        packet.sequence = 1;
        packet.payload = QByteArrayLiteral("response");
        QCOMPARE(stream.receive(packet, 0x5014, error), 1);
        QCOMPARE(stream.nextSequence(), quint8(1));
    }

    void streamPeerClose()
    {
        NavStream stream;
        NavPacket packet;
        packet.source = 0x6401;
        packet.destination = 0x6400;
        packet.sourceService = 0x5014;
        packet.destinationService = 0x8000;
        packet.sequence = 1;
        packet.payload = QByteArrayLiteral("last response");
        QString error;
        QCOMPARE(stream.receive(packet, 0x5014, error), 1);
        QVERIFY(!stream.isClosed());
        NavPacket close = packet;
        close.sourceService = 0x40de;
        close.sequence = 2;
        close.payload = QByteArray::fromHex("5014");
        NavPacket invalid = close;
        invalid.payload = QByteArray::fromHex("8000");
        QCOMPARE(stream.receive(invalid, 0x5014, error), -1);
        invalid = close;
        invalid.destinationService = 0x40de;
        QCOMPARE(stream.receive(invalid, 0x5014, error), -1);
        QCOMPARE(stream.receive(close, 0x5014, error), 2);
        QVERIFY(stream.isClosed());
        QCOMPARE(stream.receive(close, 0x5014, error), 0);
        NavPacket ack = close;
        ack.sourceService = 0x00ff;
        ack.ack = 0x0a;
        QCOMPARE(stream.receive(ack, 0x5014, error), 0);
        ack.destinationService = 0x40de;
        QCOMPARE(stream.receive(ack, 0x5014, error), -1);
        packet.sequence = 3;
        QCOMPARE(stream.receive(packet, 0x5014, error), -1);
        stream.reset();
        QVERIFY(!stream.isClosed());
    }
};

QTEST_GUILESS_MAIN(UsbPacketTest)
#include "tst_usbpacket.moc"
