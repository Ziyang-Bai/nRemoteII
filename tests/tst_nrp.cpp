// SPDX-License-Identifier: GPL-3.0-only
#include "nrp_test.h"
#include "screen.h"

#include <QtTest>

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <vector>

namespace {

QByteArray encode(std::uint8_t type, std::uint32_t sequence, std::uint32_t total,
                  std::uint32_t offset, QByteArrayView payload)
{
    QByteArray bytes(NRP_FRAME_CAPACITY, Qt::Uninitialized);
    std::size_t size = 0;
    if (nrp_encode(reinterpret_cast<std::uint8_t *>(bytes.data()), bytes.size(), type,
                   sequence, total, offset,
                   reinterpret_cast<const std::uint8_t *>(payload.data()), payload.size(), &size) != NRP_OK)
        return {};
    bytes.resize(size);
    return bytes;
}

int decode(nrp_frame &frame, const QByteArray &bytes)
{
    return nrp_decode(&frame, reinterpret_cast<const std::uint8_t *>(bytes.constData()), bytes.size());
}

} // namespace

class NrpTest : public QObject {
    Q_OBJECT

private slots:
    void standardCrc()
    {
        const QByteArray bytes("123456789");
        QCOMPARE(nrp_crc32(reinterpret_cast<const std::uint8_t *>(bytes.constData()), bytes.size()),
                 UINT32_C(0xcbf43926));
        QCOMPARE(nrp_crc32(nullptr, 0), 0u);
    }

    void integerEncoding()
    {
        std::array<std::uint8_t, 6> bytes{};
        nrp_put_u16(bytes.data(), 0x1234);
        nrp_put_u32(bytes.data() + 2, 0x89abcdef);
        QCOMPARE(QByteArray(reinterpret_cast<const char *>(bytes.data()), bytes.size()).toHex(),
                 QByteArray("123489abcdef"));
        QCOMPARE(nrp_get_u16(bytes.data()), 0x1234);
        QCOMPARE(nrp_get_u32(bytes.data() + 2), UINT32_C(0x89abcdef));
    }

    void packedScreen()
    {
        using Screen = std::vector<std::uint16_t>;
        Screen base(NRP_PIXELS);
        for (unsigned i = 0; i < NRP_PIXELS; ++i)
            base[i] = static_cast<std::uint16_t>(i * 40503u);

        std::array<std::uint8_t, NRP_MESSAGE_CAPACITY> bytes;
        const auto roundTrip = [&](const Screen &frame, const Screen &previous, unsigned capacity,
                                   unsigned maxBytes) {
            Screen result = previous.empty() ? Screen(NRP_PIXELS) : previous;
            const auto *old = previous.empty() ? nullptr : previous.data();
            std::uint32_t sent = 0, received = 0;
            unsigned total = 0;
            while (sent < NRP_PIXELS) {
                const auto size = nrp_screen_encode_packed(bytes.data(), capacity, 7, &sent,
                                                          frame.data(), old);
                QVERIFY(size > NRP_SCREEN_HEADER && size <= capacity);
                QVERIFY(sent > received);
                QCOMPARE(nrp_screen_decode_packed(bytes.data(), size, 7, &received,
                                                  result.data(), old), NRP_OK);
                QCOMPARE(received, sent);
                total += size;
            }
            QVERIFY(result == frame);
            QVERIFY(total <= maxBytes);
        };

        Screen rows(NRP_PIXELS);
        for (unsigned i = 0; i < NRP_PIXELS; ++i)
            rows[i] = base[i % NRP_WIDTH];
        roundTrip(rows, {}, 4096, 1024);

        const unsigned line = 20 * NRP_WIDTH;
        auto moved = base;
        std::copy(base.begin() + line, base.end(), moved.begin());
        roundTrip(moved, base, 4096, NRP_PAYLOAD_CAPACITY);
        roundTrip(base, moved, 4096, 2 * line + 1024);

        auto highlight = rows;
        for (unsigned i = line; i < 2 * line; ++i)
            highlight[i] = (base[i] % 7 < 2) ? 0xffff : 0x2459;
        roundTrip(highlight, rows, 4096, 1024);
        roundTrip(highlight, rows, 25, 4096);
        roundTrip(rows, rows, 4096, NRP_PAYLOAD_CAPACITY);

        Screen blank(NRP_PIXELS, 0xffff);
        auto caret = blank;
        for (unsigned i = line; i < line + 32; i += 2)
            caret[i] = 0;
        roundTrip(caret, blank, 4096, NRP_PAYLOAD_CAPACITY);
    }

    void packedScreenBoundaries()
    {
        std::vector<std::uint16_t> frame(NRP_PIXELS), decoded(NRP_PIXELS);
        for (unsigned i = 0; i < NRP_PIXELS; ++i)
            frame[i] = static_cast<std::uint16_t>((i * 13u % 7u) * 0x842u);
        std::array<std::uint8_t, 65> bytes;
        std::uint32_t sent = 0, received = 0;
        while (sent < NRP_PIXELS) {
            const auto size = nrp_screen_encode_packed(bytes.data(), bytes.size(), 1, &sent,
                                                      frame.data(), nullptr);
            QVERIFY(sent > received);
            QCOMPARE(nrp_screen_decode_packed(bytes.data(), size, 1, &received, nullptr, nullptr),
                     NRP_NO_SPACE);
            QCOMPARE(nrp_screen_decode_packed(bytes.data(), size, 1, &received, decoded.data(),
                                              nullptr), NRP_OK);
            QCOMPARE(received, sent);
        }
        QVERIFY(decoded == frame);
        sent = received = 0;
        const auto size = nrp_screen_encode_packed(bytes.data(), bytes.size(), 2, &sent,
                                                  frame.data(), frame.data());
        QCOMPARE(nrp_screen_decode_packed(bytes.data(), size, 2, &received, nullptr,
                                          frame.data()), NRP_OK);
        QCOMPARE(received, NRP_PIXELS);
    }

    void packedPalette()
    {
        const auto bytes = QByteArray::fromHex("0000000100000000e005ff123480c00400");
        const auto *data = reinterpret_cast<const quint8 *>(bytes.constData());
        std::array<std::uint16_t, 5> previous{1, 2, 3, 4, 5};
        auto pixels = previous;
        std::uint32_t offset = 0;
        QCOMPARE(nrp_screen_decode(data, bytes.size(), 1, &offset, pixels.data(), true),
                 NRP_INVALID);
        QCOMPARE(nrp_screen_decode_packed(data, bytes.size(), 1, &offset, pixels.data(),
                                          previous.data()), NRP_OK);
        QCOMPARE(offset, 5u);
        const std::array<std::uint16_t, 5> expected{0x1234, 0x1234, 3, 0x1234, 0};
        QVERIFY(pixels == expected);
    }

    void invalidPackedRuns()
    {
        for (const char *hex : {"c001", "c001f0", "c00100", "c001ff", "d009ffff000002",
                                "e001ff02", "e00180", "e001c0", "e0020081", "e000"}) {
            const auto bytes = QByteArray::fromHex("0000000100000000") + QByteArray::fromHex(hex);
            std::uint32_t offset = 0;
            std::array<std::uint16_t, 9> pixels{};
            QCOMPARE(nrp_screen_decode_packed(reinterpret_cast<const quint8 *>(bytes.constData()),
                                              bytes.size(), 1, &offset, pixels.data(), nullptr),
                     NRP_INVALID);
            QCOMPARE(offset, 0u);
        }
    }

    void frameRoundTrip_data()
    {
        QTest::addColumn<QByteArray>("payload");
        QTest::newRow("empty") << QByteArray();
        QByteArray binary(NRP_PAYLOAD_CAPACITY, Qt::Uninitialized);
        for (qsizetype i = 0; i < binary.size(); ++i)
            binary[i] = static_cast<char>(i);
        QTest::newRow("maximum") << binary;
    }

    void frameRoundTrip()
    {
        QFETCH(QByteArray, payload);
        const auto bytes = encode(0x7e, 0xfedcba98, payload.size(), 0, payload);
        QCOMPARE(bytes.size(), NRP_HEADER_SIZE + payload.size());
        QCOMPARE(bytes.first(4).toHex(), QByteArray("4e525001"));
        nrp_frame frame{};
        QCOMPARE(decode(frame, bytes), NRP_OK);
        QCOMPARE(frame.type, 0x7e);
        QCOMPARE(frame.sequence, UINT32_C(0xfedcba98));
        QCOMPARE(frame.total_size, payload.size());
        QCOMPARE(frame.offset, 0u);
        QCOMPARE(QByteArray(reinterpret_cast<const char *>(frame.payload), frame.payload_size), payload);
        const auto covered = bytes.first(24) + payload;
        QCOMPARE(nrp_get_u32(reinterpret_cast<const std::uint8_t *>(bytes.constData()) + 24),
                 nrp_crc32(reinterpret_cast<const std::uint8_t *>(covered.constData()), covered.size()));
    }

    void closeConfirmationFrame()
    {
        const auto bytes = encode(NRP_CLOSE_CONFIRM, 0xfedcba98, 0, 0, {});
        QCOMPARE(bytes.size(), NRP_HEADER_SIZE);
        QCOMPARE(bytes.first(8).toHex(), QByteArray("4e52500101090000"));
        nrp_frame frame{};
        QCOMPARE(decode(frame, bytes), NRP_OK);
        QCOMPARE(frame.sequence, UINT32_C(0xfedcba98));
        QCOMPARE(frame.total_size, 0u);
        QCOMPARE(frame.offset, 0u);
        QCOMPARE(frame.payload_size, 0);
    }

    void malformedFrame_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<int>("result");
        const auto valid = encode(NRP_PING, 7, 3, 0, QByteArray("abc"));
        auto changed = valid;
        changed[28] ^= 1;
        QTest::newRow("payload-crc") << changed << int(NRP_BAD_CRC);
        changed = valid;
        changed[8] ^= 1;
        QTest::newRow("header-crc") << changed << int(NRP_BAD_CRC);
        changed = valid;
        changed[27] ^= 1;
        QTest::newRow("stored-crc") << changed << int(NRP_BAD_CRC);
        QTest::newRow("truncated-header") << valid.first(27) << int(NRP_INVALID);
        QTest::newRow("truncated-payload") << valid.first(30) << int(NRP_INVALID);
        QTest::newRow("extra-byte") << (valid + 'x') << int(NRP_INVALID);
        QTest::newRow("oversized") << QByteArray(241, '\0') << int(NRP_NO_SPACE);
        for (const int offset : {6, 7, 22, 23}) {
            changed = valid;
            changed[offset] = 1;
            refreshCrc(changed);
            QTest::newRow(qPrintable(QStringLiteral("reserved-%1").arg(offset))) << changed << int(NRP_INVALID);
        }
        changed = valid;
        changed[3] = '1';
        refreshCrc(changed);
        QTest::newRow("ascii-magic") << changed << int(NRP_INVALID);
        changed = valid;
        changed[4] = 2;
        refreshCrc(changed);
        QTest::newRow("version") << changed << int(NRP_UNSUPPORTED_VERSION);
        changed = valid;
        nrp_put_u32(reinterpret_cast<std::uint8_t *>(changed.data()) + 8, 0);
        refreshCrc(changed);
        QTest::newRow("zero-sequence") << changed << int(NRP_INVALID);
        changed = valid;
        nrp_put_u32(reinterpret_cast<std::uint8_t *>(changed.data()) + 12, NRP_MESSAGE_CAPACITY + 1);
        refreshCrc(changed);
        QTest::newRow("message-capacity") << changed << int(NRP_NO_SPACE);
        changed = valid;
        nrp_put_u32(reinterpret_cast<std::uint8_t *>(changed.data()) + 16, UINT32_MAX);
        refreshCrc(changed);
        QTest::newRow("offset-overflow") << changed << int(NRP_INVALID);
        changed = valid;
        nrp_put_u32(reinterpret_cast<std::uint8_t *>(changed.data()) + 16, 2);
        refreshCrc(changed);
        QTest::newRow("past-total") << changed << int(NRP_INVALID);
        changed = encode(NRP_PING, 7, 0, 0, {});
        nrp_put_u32(reinterpret_cast<std::uint8_t *>(changed.data()) + 12, 1);
        refreshCrc(changed);
        QTest::newRow("no-progress") << changed << int(NRP_INVALID);
    }

    void malformedFrame()
    {
        QFETCH(QByteArray, bytes);
        QFETCH(int, result);
        const std::uint8_t sentinel = 42;
        nrp_frame frame{19, 20, 21, 22, &sentinel, 23};
        QCOMPARE(decode(frame, bytes), result);
        QCOMPARE(frame.type, 19);
        QCOMPARE(frame.sequence, 20u);
        QCOMPARE(frame.total_size, 21u);
        QCOMPARE(frame.offset, 22u);
        QCOMPARE(frame.payload, &sentinel);
        QCOMPARE(frame.payload_size, 23);
    }

    void encodeRejectsWithoutWriting()
    {
        std::array<std::uint8_t, NRP_FRAME_CAPACITY> bytes;
        bytes.fill(0xa5);
        const auto before = bytes;
        std::size_t size = 123;
        const std::uint8_t payload = 1;
        QCOMPARE(nrp_encode(bytes.data(), 28, NRP_PING, 1, 1, 0, &payload, 1, &size), NRP_NO_SPACE);
        QCOMPARE(nrp_encode(bytes.data(), bytes.size(), NRP_PING, 0, 1, 0, &payload, 1, &size), NRP_INVALID);
        QCOMPARE(nrp_encode(bytes.data(), bytes.size(), NRP_PING, 1, 1, UINT32_MAX, &payload, 1, &size), NRP_INVALID);
        QCOMPARE(nrp_encode(bytes.data(), bytes.size(), NRP_PING, 1, 1, 0, &payload,
                            std::numeric_limits<std::size_t>::max(), &size), NRP_NO_SPACE);
        QVERIFY(bytes == before);
        QCOMPARE(size, std::size_t(123));
    }

    void maximumMessageAndIndependentBuffers()
    {
        QByteArray payload(NRP_MESSAGE_CAPACITY, Qt::Uninitialized);
        for (qsizetype i = 0; i < payload.size(); ++i)
            payload[i] = static_cast<char>(i * 17);
        std::array<std::uint8_t, NRP_MESSAGE_CAPACITY> first{}, second{};
        nrp_reassembler a{}, b{};
        nrp_reassembler_init(&a, first.data(), first.size());
        nrp_reassembler_init(&b, second.data(), second.size());
        for (qsizetype offset = 0; offset < payload.size(); offset += NRP_PAYLOAD_CAPACITY) {
            const auto part = QByteArrayView(payload).sliced(offset, std::min<qsizetype>(NRP_PAYLOAD_CAPACITY, payload.size() - offset));
            auto bytes = encode(NRP_PING, 1, payload.size(), offset, part);
            nrp_frame frame{};
            QCOMPARE(decode(frame, bytes), NRP_OK);
            const auto expected = offset + part.size() == payload.size() ? NRP_OK : NRP_INCOMPLETE;
            QCOMPARE(nrp_reassemble(&a, &frame), expected);
            frame.sequence = 2;
            QCOMPARE(nrp_reassemble(&b, &frame), expected);
            bytes.fill('\0');
        }
        QCOMPARE(a.active, 0);
        QCOMPARE(a.received, NRP_MESSAGE_CAPACITY);
        QCOMPARE(a.sequence, 1u);
        QCOMPARE(b.sequence, 2u);
        QCOMPARE(QByteArray(reinterpret_cast<const char *>(first.data()), first.size()), payload);
        QCOMPARE(QByteArray(reinterpret_cast<const char *>(second.data()), second.size()), payload);
        first.fill(0);
        QCOMPARE(QByteArray(reinterpret_cast<const char *>(second.data()), second.size()), payload);
        nrp_reassembler_reset(&b);
        QCOMPARE(b.received, 0u);
        QCOMPARE(b.capacity, second.size());
        QCOMPARE(b.buffer, second.data());
    }

    void rejectionPreservesAssembly()
    {
        std::array<std::uint8_t, 8> buffer{};
        nrp_reassembler state{};
        nrp_reassembler_init(&state, buffer.data(), buffer.size());
        const std::uint8_t first[] = {'a', 'b'};
        const std::uint8_t last[] = {'c', 'd'};
        nrp_frame frame{NRP_PING, 9, 4, 0, first, 2};
        QCOMPARE(nrp_reassemble(&state, &frame), NRP_INCOMPLETE);
        const auto before = state;
        const auto data = buffer;
        const auto unchanged = [&]() {
            return state.buffer == before.buffer && state.capacity == before.capacity
                && state.sequence == before.sequence && state.total_size == before.total_size
                && state.received == before.received && state.type == before.type
                && state.active == before.active && buffer == data;
        };
        const nrp_frame rejected[] = {
            {NRP_PING, 10, 4, 2, last, 2},
            {NRP_PONG, 9, 4, 2, last, 2},
            {NRP_PING, 9, 5, 2, last, 2},
            {NRP_PING, 9, 4, 1, last, 2},
            {NRP_PING, 9, 4, 3, last, 1},
            {NRP_PING, 9, 4, UINT32_MAX, last, 2},
            {NRP_PING, 9, UINT32_MAX, UINT32_MAX - 1, last, 2},
            {NRP_PING, 9, 9, 2, last, 2},
            {NRP_PING, 9, 4, 2, nullptr, 0}
        };
        for (const auto &bad : rejected) {
            QVERIFY(nrp_reassemble(&state, &bad) < 0);
            QVERIFY(unchanged());
        }
        frame = {NRP_PING, 9, 4, 2, last, 2};
        QCOMPARE(nrp_reassemble(&state, &frame), NRP_OK);
        QCOMPARE(QByteArray(reinterpret_cast<const char *>(buffer.data()), 4), QByteArray("abcd"));
        const auto complete = buffer;
        frame = {NRP_PING, 10, 4, 2, last, 2};
        QCOMPARE(nrp_reassemble(&state, &frame), NRP_OUT_OF_ORDER);
        QVERIFY(buffer == complete);
        QCOMPARE(state.sequence, 9u);
        frame = {0x70, 10, 0, 0, nullptr, 0};
        QCOMPARE(nrp_reassemble(&state, &frame), NRP_OK);
        QCOMPARE(state.type, 0x70);
        QCOMPARE(state.sequence, 10u);
        QCOMPARE(state.total_size, 0u);
        QCOMPARE(state.received, 0u);
        QCOMPARE(state.active, 0);
    }
};

QTEST_GUILESS_MAIN(NrpTest)
#include "tst_nrp.moc"
