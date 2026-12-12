// SPDX-License-Identifier: GPL-3.0-only
#include "core/agentsession.h"
#include "headless.h"
#include "nrp_test.h"
#include "remote_keys.h"
#include "screen.h"

#include <QJsonDocument>
#include <QThread>
#include <QtTest>

#include <algorithm>
#include <array>
#include <cstring>
#include <deque>
#include <sstream>
#include <vector>

using namespace nremote;

namespace {

// A packet-level, two-way protocol fixture, not a device or USB emulator.
class ScriptedTransport : public ITransport {
public:
    enum Fault { None, WrongNonce, WrongSequence, ProtocolError, Timeout, BadCrc,
                 UnknownType, WrongPong, BadCapacity, BadVersion, ReservedHello,
                 FragmentGap, OversizedFrame, BadInfo, BadClose, TruncatedFrame,
                 WriteFailure };

    bool open(std::uint16_t, int, QString &error) override
    {
        error = QStringLiteral("AgentSession must not open the transport.");
        ++opens;
        return false;
    }

    int maxPayload() const override { return frameCapacity; }

    void close() override
    {
        ++closes;
        packets.clear();
    }

    bool write(std::span<const std::uint8_t> packet, int timeoutMs, QString &error) override
    {
        writeTimeouts.push_back(timeoutMs);
        if (!delay(writeDelay, timeoutMs)) {
            error = QStringLiteral("Scripted write timeout.");
            return false;
        }
        nrp_frame frame{};
        if (nrp_decode(&frame, packet.data(), packet.size()) != NRP_OK) {
            error = QStringLiteral("Scripted peer rejected a malformed request.");
            return false;
        }
        if (frame.type == NRP_CLOSE_CONFIRM) {
            confirms.push_back(frame.sequence);
            if (frame.type == faultType && fault == WriteFailure) {
                error = QStringLiteral("Scripted confirmation write failed.");
                return false;
            }
            if (closeSequence == 0 || frame.sequence != closeSequence || !packets.empty()
                || frame.total_size != 0 || frame.offset != 0 || frame.payload_size != 0) {
                error = QStringLiteral("Scripted peer rejected CLOSE confirmation.");
                return false;
            }
            closeSequence = 0;
            return true;
        }
        if (frame.type == NRP_HELLO && frame.offset == 0) {
            nextSequence = 1;
            nrp_reassembler_reset(&assembly);
            closeSequence = 0;
        }
        if (frame.sequence != nextSequence) {
            error = QStringLiteral("Scripted peer rejected the request sequence.");
            return false;
        }
        const int result = nrp_reassemble(&assembly, &frame);
        if (result == NRP_INCOMPLETE)
            return true;
        if (result != NRP_OK) {
            error = QStringLiteral("Scripted peer rejected request fragments.");
            return false;
        }
        requests.push_back(frame.type);
        sequences.push_back(frame.sequence);
        ++nextSequence;
        if (nextSequence == 0)
            nextSequence = 1;
        const QByteArray body(reinterpret_cast<const char *>(input.data()), assembly.total_size);
        const auto activeFault = frame.type == faultType ? fault : None;
        if (activeFault == Timeout)
            return true;
        std::uint8_t responseType = 0;
        QByteArray response;
        if (frame.type == NRP_HELLO) {
            const auto *bytes = reinterpret_cast<const std::uint8_t *>(body.constData());
            if (body.size() != NRP_HELLO_SIZE || bytes[0] != NRP_VERSION || bytes[1] != NRP_VERSION
                || nrp_get_u16(bytes + 2) != NRP_FRAME_CAPACITY
                || nrp_get_u32(bytes + 4) != NRP_MESSAGE_CAPACITY) {
                error = QStringLiteral("Scripted peer rejected HELLO.");
                return false;
            }
            nonces.push_back(body.sliced(8, 8));
            responseType = NRP_HELLO_REPLY;
            response.resize(NRP_HELLO_REPLY_SIZE);
            response.fill('\0');
            auto *out = reinterpret_cast<std::uint8_t *>(response.data());
            out[0] = activeFault == BadVersion ? 2 : NRP_VERSION;
            out[1] = activeFault == ReservedHello ? 1 : 0;
            nrp_put_u16(out + 2, activeFault == BadCapacity ? 51 : frameCapacity);
            nrp_put_u32(out + 4, messageCapacity);
            std::memcpy(out + 8, bytes + 8, 8);
            if (activeFault == WrongNonce)
                out[8] ^= 1;
            nrp_put_u32(out + 16, build);
            nrp_put_u32(out + 20, 0x12345678);
        } else if (frame.type == NRP_PING) {
            responseType = NRP_PONG;
            response = body;
            if (activeFault == WrongPong)
                response.append('!');
        } else if (frame.type == NRP_DEVICE_INFO) {
            responseType = NRP_DEVICE_INFO_REPLY;
            response.resize(NRP_DEVICE_INFO_SIZE);
            auto *out = reinterpret_cast<std::uint8_t *>(response.data());
            const std::uint32_t fields[] = {osId, 2026, 7, 4, 3, 15, deviceBuild};
            for (std::size_t i = 0; i < std::size(fields); ++i)
                nrp_put_u32(out + i * 4, fields[i]);
            if (activeFault == BadInfo)
                response.chop(1);
        } else if (frame.type == NRP_INPUT) {
            if (body.size() != 3 && body.size() != 5)
                return false;
            inputs.push_back(body);
            responseType = NRP_INPUT_ACK;
        } else if (frame.type == NRP_LAUNCH) {
            if (launchReplies.empty())
                return false;
            launches.push_back(body);
            responseType = NRP_LAUNCH_REPLY;
            response = launchReplies.front();
            launchReplies.pop_front();
        } else if (frame.type == NRP_SCREEN) {
            const bool packed = build >= NRP_PACKED_SCREEN_BUILD;
            if (body.size() != NRP_SCREEN_HEADER + int(packed)
                || (packed && body.back() != NRP_SCREEN_PACKED))
                return false;
            const auto *request = reinterpret_cast<const std::uint8_t *>(body.constData());
            if (!offset)
                snapshotId = frame.sequence;
            if (nrp_get_u32(request) != snapshotId || nrp_get_u32(request + 4) != offset)
                return false;
            responseType = NRP_SCREEN_REPLY;
            response.resize(messageCapacity);
            auto *out = reinterpret_cast<std::uint8_t *>(response.data());
            const auto encode = packed ? nrp_screen_encode_packed : nrp_screen_encode;
            const auto size = encode(out, messageCapacity, snapshotId, &offset,
                                     screen.data(), previous.empty() ? nullptr : previous.data());
            response.resize(size);
            if (offset == NRP_PIXELS) {
                previous = screen;
                offset = 0;
            }
            if (badOffset)
                out[7] ^= 1;
        } else if (frame.type == NRP_CLOSE) {
            closeSequence = frame.sequence;
            responseType = NRP_CLOSE_ACK;
            if (activeFault == BadClose)
                response = "x";
        } else {
            error = QStringLiteral("Scripted peer received an unknown request.");
            return false;
        }
        if (activeFault == ProtocolError) {
            responseType = NRP_ERROR;
            response.resize(2);
            nrp_put_u16(reinterpret_cast<std::uint8_t *>(response.data()), NRP_ERROR_OPERATION);
        }
        if (activeFault == UnknownType)
            responseType = 0x77;
        const auto sequence = frame.sequence + (activeFault == WrongSequence ? 1 : 0);
        qsizetype offset = 0;
        do {
            const auto count = std::min<qsizetype>(response.size() - offset,
                (frame.type == NRP_HELLO ? NRP_FRAME_CAPACITY : frameCapacity) - NRP_HEADER_SIZE);
            QByteArray packetBytes(NRP_FRAME_CAPACITY, Qt::Uninitialized);
            std::size_t size = 0;
            const auto wireOffset = offset + (activeFault == FragmentGap && offset != 0 ? 1 : 0);
            const int encoded = nrp_encode(reinterpret_cast<std::uint8_t *>(packetBytes.data()),
                packetBytes.size(), responseType, sequence, response.size(), offset,
                reinterpret_cast<const std::uint8_t *>(response.constData()) + offset, count, &size);
            if (encoded != NRP_OK) {
                error = QStringLiteral("Scripted peer could not encode its response.");
                return false;
            }
            packetBytes.resize(size);
            if (wireOffset != offset) {
                auto *out = reinterpret_cast<std::uint8_t *>(packetBytes.data());
                nrp_put_u32(out + 16, wireOffset);
                refreshCrc(packetBytes);
            }
            if (activeFault == BadCrc)
                packetBytes[24] ^= 1;
            if (activeFault == TruncatedFrame)
                packetBytes.chop(1);
            if (activeFault == OversizedFrame)
                packetBytes = QByteArray(frameCapacity + 1, 'x');
            packets.push_back(packetBytes);
            offset += count;
        } while (offset != response.size());
        return true;
    }

    qint64 read(std::span<std::uint8_t> packet, int timeoutMs, QString &error) override
    {
        ++reads;
        readTimeouts.push_back(timeoutMs);
        if (reads == pausedRead)
            return 0;
        if (!delay(readDelay, timeoutMs) || packets.empty())
            return 0;
        const auto &bytes = packets.front();
        if (bytes.size() > static_cast<qsizetype>(packet.size())) {
            error = QStringLiteral("Scripted read refuses truncation.");
            return -1;
        }
        std::memcpy(packet.data(), bytes.constData(), bytes.size());
        const auto size = bytes.size();
        packets.pop_front();
        return size;
    }

    ScriptedTransport()
    {
        nrp_reassembler_init(&assembly, input.data(), input.size());
    }

    Fault fault = None;
    int faultType = NRP_PING;
    std::uint32_t build = NRP_AGENT_BUILD;
    std::uint32_t deviceBuild = NRP_AGENT_BUILD;
    std::uint32_t osId = 49;
    int frameCapacity = NRP_FRAME_CAPACITY;
    int messageCapacity = NRP_MESSAGE_CAPACITY;
    int writeDelay = 0;
    int readDelay = 0;
    int opens = 0;
    int closes = 0;
    int reads = 0;
    int pausedRead = 0;
    std::vector<int> requests;
    std::vector<std::uint32_t> sequences;
    std::vector<std::uint32_t> confirms;
    std::vector<int> writeTimeouts;
    std::vector<int> readTimeouts;
    std::vector<QByteArray> nonces;
    std::vector<QByteArray> inputs;
    std::vector<QByteArray> launches;
    std::deque<QByteArray> launchReplies;
    std::vector<std::uint16_t> screen;
    std::vector<std::uint16_t> previous;
    std::uint32_t offset = 0;
    std::uint32_t snapshotId = 0;
    bool badOffset = false;

private:
    static bool delay(int milliseconds, int timeoutMs)
    {
        if (milliseconds != 0)
            QThread::msleep(std::min(milliseconds, timeoutMs));
        return timeoutMs > milliseconds;
    }

    std::array<std::uint8_t, NRP_MESSAGE_CAPACITY> input{};
    nrp_reassembler assembly{};
    std::uint32_t nextSequence = 1;
    std::uint32_t closeSequence = 0;
    std::deque<QByteArray> packets;
};

} // namespace

class AgentSessionTest : public QObject {
    Q_OBJECT

    struct HeadlessTransport : ScriptedTransport {
        bool open(std::uint16_t service, int, QString &) override
        {
            ++opens;
            previous.clear();
            offset = 0;
            return service == NRP_SERVICE_ID;
        }

        QList<QJsonObject> replies;

        void run(const char *script)
        {
            std::istringstream commands(script);
            std::ostringstream output;
            QCOMPARE(runHeadless(*this, commands, output), 0);
            std::istringstream lines(output.str());
            std::string line;
            while (std::getline(lines, line)) {
                const auto json = QJsonDocument::fromJson(QByteArray::fromStdString(line));
                QVERIFY(json.isObject());
                const auto reply = json.object();
                if (replies.isEmpty()) {
                    QCOMPARE(reply.value("event").toString(), QStringLiteral("ready"));
                } else {
                    QVERIFY(reply.value("ok").isBool());
                    if (!reply.value("ok").toBool())
                        QVERIFY(!reply.value("message").toString().isEmpty());
                }
                QVERIFY(reply.value("connected").isBool());
                replies.append(reply);
            }
        }
    };

private slots:
    void beforeHello()
    {
        ScriptedTransport transport;
        AgentSession session(transport);
        QString error;
        AgentInfo info;
        QByteArray pong;
        nrp_launch_status status = NRP_LAUNCH_CLOSED;
        QImage frame;
        bool complete = true;
        const auto expected = QStringLiteral("Agent HELLO is required.");
        QVERIFY(!session.deviceInfo(info, 0, error));
        QCOMPARE(error, expected);
        QVERIFY(!session.ping({}, pong, 0, error));
        QCOMPARE(error, expected);
        QVERIFY(!session.input(0, 0, 0, error));
        QCOMPARE(error, expected);
        QVERIFY(!session.launch({}, status, 0, error));
        QCOMPARE(error, expected);
        QVERIFY(!session.screen(frame, complete, 0, error));
        QCOMPARE(error, expected);
        QVERIFY(!complete);
        QVERIFY(!session.close(0, error));
        QCOMPARE(error, expected);
        QCOMPARE(transport.closes, 1);
        QVERIFY(transport.requests.empty());
    }

    void headlessCapabilities_data()
    {
        QTest::addColumn<quint32>("helloBuild");
        QTest::addColumn<quint32>("deviceBuild");
        QTest::addColumn<quint32>("os");
        QTest::addColumn<bool>("connected");
        QTest::addColumn<bool>("pointer");
        QTest::newRow("old-handshake") << 0x3ffffu << 0x40002u << 49u << false << false;
        QTest::newRow("first-remote") << 0x40000u << 0x40000u << 49u << true << false;
        QTest::newRow("keyboard") << 0x40002u << 0x40001u << 49u << true << false;
        QTest::newRow("first-os") << 0x40000u << 0x40002u << 47u << true << true;
        QTest::newRow("last-os") << 0x40002u << 0x40002u << 49u << true << true;
        QTest::newRow("older-os") << 0x40002u << 0x40002u << 46u << true << false;
        QTest::newRow("newer-os") << 0x40002u << 0x40002u << 50u << true << false;
    }

    void headlessCapabilities()
    {
        QFETCH(quint32, helloBuild);
        QFETCH(quint32, deviceBuild);
        QFETCH(quint32, os);
        QFETCH(bool, connected);
        QFETCH(bool, pointer);
        HeadlessTransport transport;
        transport.build = helloBuild;
        transport.deviceBuild = deviceBuild;
        transport.osId = os;
        transport.run(R"({"cmd":"connect"}
{"cmd":"pointer","x":0,"y":0}
{"cmd":"disconnect"}
{"cmd":"status"}
)");
        const auto &replies = transport.replies;
        QCOMPARE(replies.size(), 5);
        QCOMPARE(replies[1].value("connected").toBool(), connected);
        if (connected)
            QCOMPARE(replies[1].value("pointer"), QJsonValue(pointer));
        QCOMPARE(replies[2].value("ok").toBool(), pointer);
        QCOMPARE(replies[2].value("connected").toBool(), connected);
        QVERIFY(!replies[3].value("connected").toBool());
        QVERIFY(!replies[4].value("connected").toBool());
        QCOMPARE(transport.confirms.size(), connected ? 1u : 0u);
    }

    void headlessReconnect()
    {
        HeadlessTransport transport;
        transport.run(R"({"cmd":"connect"}
{"cmd":"key","key":"Shift","action":"down"}
{"cmd":"disconnect"}
{"cmd":"key","key":"a"}
{"cmd":"connect"}
{"cmd":"key","key":"sHiFt","ms":0}
{"cmd":"quit"}
)");
        const auto &replies = transport.replies;
        QCOMPARE(replies.size(), 8);
        QVERIFY(!replies[4].value("ok").toBool());
        QVERIFY(replies[5].value("connected").toBool());
        QVERIFY(replies[6].value("ok").toBool());
        QCOMPARE(transport.confirms.size(), 2u);
    }

    void headlessInputAndEof()
    {
        HeadlessTransport transport;
        transport.run(R"({"cmd":"connect"}
{"cmd":"key","key":"ctrl","action":"down"}
{"cmd":"key","key":"ctrl","action":"down","id":5}
{"cmd":"key","key":"Enter","ms":0}
{"cmd":"pointer","x":320,"y":1}
{"cmd":"pointer","x":319,"y":239,"action":"click","ms":0}
)");
        const auto &replies = transport.replies;
        QCOMPARE(replies.size(), 7);
        const auto &duplicate = replies[3];
        QCOMPARE(duplicate.value("id").toInt(), 5);
        QCOMPARE(duplicate.value("ok").toBool(), false);
        QVERIFY(!replies[5].value("ok").toBool());
        const std::vector<QByteArray> expected{
            QByteArray::fromHex("010008"), QByteArray::fromHex("010005"), QByteArray::fromHex("020005"),
            QByteArray::fromHex("06013f00ef"), QByteArray::fromHex("07013f00ef"), QByteArray::fromHex("040000")};
        QCOMPARE(transport.inputs, expected);
        QCOMPARE(transport.confirms.size(), 1u);
    }

    void headlessLaunch()
    {
        HeadlessTransport transport;
        for (auto status : {NRP_LAUNCH_CLOSED, NRP_LAUNCH_CLOSED, NRP_LAUNCH_READY, NRP_LAUNCH_INVALID,
                            NRP_LAUNCH_QUEUED, NRP_LAUNCH_QUEUED, NRP_LAUNCH_BUSY, NRP_LAUNCH_RUNNING})
            transport.launchReplies.emplace_back(1, char(status));
        transport.run(R"({"cmd":"connect"}
{"cmd":"launch"}
{"cmd":"launch","path":"/Apps/app.tns"}
{"cmd":"launch"}
{"cmd":"launch","path":"/Apps/../app.tns"}
{"cmd":"launch","path":"/Apps/\u6d4b\u8bd5.tns"}
{"cmd":"launch"}
{"cmd":"launch","path":"/Apps/app.tns"}
{"cmd":"launch"}
)");
        const auto &replies = transport.replies;
        const char *states[] = {"closed", "closed", "ready", "invalid", "queued", "queued", "busy", "running"};
        QCOMPARE(replies.size(), 10);
        for (int i = 0; i < 8; ++i) {
            const auto &reply = replies[i + 2];
            const bool ok = i != 1 && i != 3 && i != 6;
            QCOMPARE(reply.value("launchState").toString(), QString::fromLatin1(states[i]));
            QCOMPARE(reply.value("connected").toBool(), true);
            QCOMPARE(reply.value("ok").toBool(), ok);
            if (i == 1)
                QVERIFY(reply.value("message").toString().contains("Remote"));
        }
        const std::vector<QByteArray> expected{
            {}, "/Apps/app.tns", {}, "/Apps/../app.tns", "/Apps/\xe6\xb5\x8b\xe8\xaf\x95.tns", {}, "/Apps/app.tns", {}};
        QCOMPARE(transport.launches, expected);
    }

    void headlessInvalidLaunch()
    {
        HeadlessTransport transport;
        transport.messageCapacity = 32;
        transport.run(R"({"cmd":"connect"}
{"cmd":"launch","path":""}
{"cmd":"launch","path":null}
{"cmd":"launch","path":12}
{"cmd":"launch","path":"app.tns"}
{"cmd":"launch","path":"/Apps/a\u0000b.tns"}
{"cmd":"launch","path":"/documents/Apps/app.tns"}
{"cmd":"launch","path":"/Apps/longer-than-the-message-limit.tns"}
{"cmd":"status"}
)");
        const auto &replies = transport.replies;
        QCOMPARE(replies.size(), 10);
        for (int i = 2; i < 9; ++i) {
            const auto &reply = replies[i];
            QVERIFY(!reply.value("ok").toBool());
            QVERIFY(reply.value("connected").toBool());
        }
        QVERIFY(replies.back().value("ok").toBool());
        QCOMPARE(std::count(transport.requests.begin(), transport.requests.end(), NRP_LAUNCH), 0);
    }

    void headlessLegacyLaunch()
    {
        HeadlessTransport transport;
        transport.build = NRP_LAUNCH_BUILD - 1;
        transport.run(R"({"cmd":"connect"}
{"cmd":"launch"}
{"cmd":"launch","path":"/Apps/app.tns"}
)");
        const auto &replies = transport.replies;
        QCOMPARE(replies.size(), 4);
        for (int i : {2, 3}) {
            const auto &reply = replies[i];
            QVERIFY(!reply.value("ok").toBool());
            QVERIFY(reply.value("connected").toBool());
        }
        QCOMPARE(std::count(transport.requests.begin(), transport.requests.end(), NRP_LAUNCH), 0);
        QCOMPARE(transport.confirms.size(), 1u);
    }

    void headlessLaunchFailure_data()
    {
        QTest::addColumn<int>("fault");
        QTest::addColumn<QByteArray>("payload");
        QTest::newRow("timeout") << int(ScriptedTransport::Timeout) << QByteArray();
        QTest::newRow("empty") << int(ScriptedTransport::None) << QByteArray();
        QTest::newRow("extra-byte") << int(ScriptedTransport::None) << QByteArray(2, NRP_LAUNCH_QUEUED);
        QTest::newRow("unknown-status") << int(ScriptedTransport::None) << QByteArray(1, '\xff');
    }

    void headlessLaunchFailure()
    {
        QFETCH(int, fault);
        QFETCH(QByteArray, payload);
        HeadlessTransport transport;
        transport.faultType = NRP_LAUNCH;
        transport.fault = static_cast<ScriptedTransport::Fault>(fault);
        transport.launchReplies.push_back(payload);
        transport.run(R"({"cmd":"connect"}
{"cmd":"launch","path":"/Apps/app.tns"}
{"cmd":"launch","path":"/Apps/app.tns"}
)");
        const auto &replies = transport.replies;
        QCOMPARE(replies.size(), 4);
        for (int i : {2, 3}) {
            const auto &reply = replies[i];
            QVERIFY(!reply.value("ok").toBool());
            QVERIFY(!reply.value("connected").toBool());
            QVERIFY(!reply.contains("launchState"));
        }
        QCOMPARE(std::count(transport.requests.begin(), transport.requests.end(), NRP_LAUNCH), 1);
    }

    void headlessUnchangedScreen()
    {
        HeadlessTransport transport;
        transport.screen.resize(NRP_PIXELS);
        for (unsigned i = 0; i < NRP_PIXELS; ++i)
            transport.screen[i] = static_cast<std::uint16_t>(i);
        transport.run(R"({"cmd":"connect"}
{"cmd":"screen"}
{"cmd":"screen","waitMs":1}
{"cmd":"quit"}
{"cmd":"key","key":"Home"}
)");
        const auto &replies = transport.replies;
        QCOMPARE(replies.size(), 5);
        for (int i : {2, 3}) {
            const auto &reply = replies[i];
            QVERIFY2(reply.value("ok").toBool(), qPrintable(reply.value("message").toString()));
            QCOMPARE(reply.value("changed").toBool(), i == 2);
            const auto png = QByteArray::fromBase64(reply.value("pngBase64").toString().toLatin1());
            const auto image = QImage::fromData(png, "PNG").convertToFormat(QImage::Format_RGB16);
            QCOMPARE(image.size(), QSize(320, 240));
            QCOMPARE(memcmp(image.constBits(), transport.screen.data(), NRP_PIXELS * 2), 0);
        }
        QCOMPARE(transport.inputs, std::vector<QByteArray>{QByteArray::fromHex("040000")});
        QCOMPARE(transport.confirms.size(), 1u);
    }

    void headlessLostReply()
    {
        HeadlessTransport transport;
        transport.fault = ScriptedTransport::Timeout;
        transport.faultType = NRP_INPUT;
        transport.run(R"({"cmd":"connect"}
{"cmd":"key","key":"0"}
{"cmd":"key","key":"1"}
{"cmd":"quit"}
)");
        const auto &replies = transport.replies;
        QCOMPARE(replies.size(), 5);
        for (int i : {2, 3}) {
            const auto &reply = replies[i];
            QCOMPARE(reply.value("ok").toBool(), false);
            QCOMPARE(reply.value("connected").toBool(), false);
        }
        QCOMPARE(std::count(transport.requests.begin(), transport.requests.end(), NRP_INPUT), 1);
    }

    void fullExchange()
    {
        ScriptedTransport transport;
        AgentSession session(transport);
        QString error;
        PeerInfo peer;
        QVERIFY2(session.hello(peer, 1000, error), qPrintable(error));
        QCOMPARE(peer.version, 1);
        QCOMPARE(peer.frameCapacity, int(NRP_FRAME_CAPACITY));
        QCOMPARE(peer.messageCapacity, int(NRP_MESSAGE_CAPACITY));
        QCOMPARE(peer.agentBuild, NRP_AGENT_BUILD);
        QCOMPARE(peer.sessionNonce, UINT32_C(0x12345678));
        AgentInfo info;
        QVERIFY2(session.deviceInfo(info, 1000, error), qPrintable(error));
        QCOMPARE(info.osId, 49u);
        QCOMPARE(info.ndlessRevision, 2026u);
        QCOMPARE(info.hardwareSubtype, 7u);
        QCOMPARE(info.requests, 4u);
        QCOMPARE(info.responses, 3u);
        QCOMPARE(info.uptimeSeconds, 15u);
        QCOMPARE(info.agentBuild, NRP_AGENT_BUILD);
        QByteArray payload(NRP_MESSAGE_CAPACITY, Qt::Uninitialized);
        for (qsizetype i = 0; i < payload.size(); ++i)
            payload[i] = static_cast<char>(i);
        QByteArray pong;
        QVERIFY2(session.ping(payload, pong, 1000, error), qPrintable(error));
        QCOMPARE(pong, payload);
        payload.fill('z');
        QVERIFY(pong != payload);
        QVERIFY2(session.ping({}, pong, 1000, error), qPrintable(error));
        QVERIFY(pong.isEmpty());
        QVERIFY2(session.close(1000, error), qPrintable(error));
        QCOMPARE(transport.closes, 1);
        QCOMPARE(transport.opens, 0);
        QVERIFY((transport.requests == std::vector<int>{NRP_HELLO, NRP_DEVICE_INFO, NRP_PING, NRP_PING, NRP_CLOSE}));
        QVERIFY((transport.sequences == std::vector<std::uint32_t>{1, 2, 3, 4, 5}));
        QVERIFY((transport.confirms == std::vector<std::uint32_t>{5}));
    }

    void screenAndInput_data()
    {
        QTest::addColumn<quint32>("build");
        QTest::newRow("legacy") << 0x00040002u;
        QTest::newRow("packed") << quint32(NRP_AGENT_BUILD);
    }

    void screenAndInput()
    {
        QFETCH(quint32, build);
        ScriptedTransport transport;
        transport.build = build;
        transport.screen.resize(NRP_PIXELS);
        for (unsigned i = 0; i < NRP_PIXELS; ++i)
            transport.screen[i] = static_cast<std::uint16_t>(i);
        AgentSession session(transport);
        PeerInfo peer;
        QString error;
        QVERIFY(session.hello(peer, 1000, error));
        bool complete = false;
        QImage frame;
        QVERIFY(session.screen(frame, complete, 1000, error));
        QVERIFY(!complete);
        QVERIFY(frame.isNull());
        QVERIFY(session.input(NRP_KEY_DOWN, NRP_KEY_DOWN_ARROW, 1000, error));
        QVERIFY(session.input(NRP_KEY_REPEAT, NRP_KEY_DOWN_ARROW, 1000, error));
        QVERIFY(session.input(NRP_KEY_UP, NRP_KEY_DOWN_ARROW, 1000, error));
        QVERIFY(session.input(NRP_INPUT_RESET, NRP_KEY_NONE, 1000, error));
        QVERIFY(!session.input(NRP_INPUT_RESET, NRP_KEY_A, 1000, error));
        QVERIFY(!session.input(NRP_KEY_DOWN, NRP_KEY_NONE, 1000, error));
        QCOMPARE(transport.inputs.size(), 4u);
        QCOMPARE(transport.inputs[0], QByteArray::fromHex("01000d"));
        QCOMPARE(transport.inputs[1], QByteArray::fromHex("03000d"));
        QCOMPARE(transport.inputs[2], QByteArray::fromHex("02000d"));
        QCOMPARE(transport.inputs[3], QByteArray::fromHex("040000"));
        while (!complete)
            QVERIFY2(session.screen(frame, complete, 1000, error), qPrintable(error));
        QCOMPARE(frame.size(), QSize(320, 240));
        QCOMPARE(frame.format(), QImage::Format_RGB16);
        const auto *pixels = reinterpret_cast<const quint16 *>(frame.constBits());
        QVERIFY(std::equal(transport.screen.begin(), transport.screen.end(), pixels));
        QImage next;
        QVERIFY(session.screen(next, complete, 1000, error));
        QVERIFY(complete);
        QVERIFY(next.isNull());
        std::fill(transport.screen.begin() + 310, transport.screen.begin() + 410, 0xf800);
        transport.screen.back() = 0x07e0;
        QVERIFY(session.screen(next, complete, 1000, error));
        QVERIFY(complete);
        QCOMPARE(next.pixelColor(319, 0), QColor(Qt::red));
        QCOMPARE(next.pixelColor(0, 1), QColor(Qt::red));
        QCOMPARE(next.pixelColor(319, 239), QColor(Qt::green));
        QCOMPARE(pixels[319], 319);
        QVERIFY(session.close(1000, error));
    }

    void absolutePointer()
    {
        ScriptedTransport transport;
        AgentSession session(transport);
        PeerInfo peer;
        QString error;
        QVERIFY(session.hello(peer, 1000, error));
        QVERIFY(session.input(NRP_POINTER_MOVE, 0, 1000, error));
        QVERIFY(session.input(NRP_POINTER_DOWN, (319u << 16) | 239, 1000, error));
        QVERIFY(session.input(NRP_POINTER_UP, (110u << 16) | 98, 1000, error));
        QVERIFY(!session.input(NRP_POINTER_MOVE, 320u << 16, 1000, error));
        QVERIFY(!session.input(NRP_POINTER_DOWN, 240, 1000, error));
        QCOMPARE(transport.inputs.size(), 3u);
        QCOMPARE(transport.inputs[0], QByteArray::fromHex("0500000000"));
        QCOMPARE(transport.inputs[1], QByteArray::fromHex("06013f00ef"));
        QCOMPARE(transport.inputs[2], QByteArray::fromHex("07006e0062"));
    }

    void resumeInterruptedScreen()
    {
        ScriptedTransport transport;
        transport.screen.resize(NRP_PIXELS);
        for (unsigned i = 0; i < NRP_PIXELS; ++i)
            transport.screen[i] = std::uint16_t(i);
        AgentSession session(transport);
        PeerInfo peer;
        QString error;
        QVERIFY(session.hello(peer, 1000, error));
        transport.pausedRead = transport.reads + 2;
        QImage frame;
        bool complete = false;
        QVERIFY(!session.screen(frame, complete, 1000, error));
        QVERIFY(session.waitingForScreen());
        QVERIFY(!session.input(NRP_KEY_DOWN, NRP_KEY_A, 1000, error));
        QVERIFY(session.screen(frame, complete, 1000, error));
        QVERIFY(!session.waitingForScreen());
        QCOMPARE(transport.requests.size(), 2u);
        QVERIFY(transport.inputs.empty());
        QVERIFY(session.input(NRP_INPUT_RESET, NRP_KEY_NONE, 1000, error));
        while (!complete)
            QVERIFY(session.screen(frame, complete, 1000, error));
        QCOMPARE(memcmp(frame.constBits(), transport.screen.data(), NRP_PIXELS * 2), 0);

        transport.pausedRead = transport.reads + 1;
        QVERIFY(!session.screen(frame, complete, 1000, error));
        QVERIFY(session.waitingForScreen());
        const auto requests = transport.requests.size();
        QVERIFY(session.close(1000, error));
        QCOMPARE(transport.requests.size(), requests);
        QCOMPARE(transport.closes, 1);
    }

    void invalidSnapshots()
    {
        ScriptedTransport transport;
        transport.screen.resize(NRP_PIXELS, 0xffff);
        AgentSession session(transport);
        PeerInfo peer;
        QString error;
        QVERIFY(session.hello(peer, 1000, error));
        QImage frame;
        bool complete = false;
        QVERIFY(session.screen(frame, complete, 1000, error));
        QVERIFY(complete);
        transport.screen[0] = 0;
        transport.badOffset = true;
        QVERIFY(!session.screen(frame, complete, 1000, error));
        QVERIFY(!complete);
        QCOMPARE(frame.pixelColor(0, 0), QColor(Qt::white));

        for (const char *hex : {"8001", "4000ffff", "4001ff", "00021122", "c001", "00"}) {
            const QByteArray bytes = QByteArray::fromHex("0000000100000000") + QByteArray::fromHex(hex);
            std::uint32_t offset = 0;
            quint16 pixel = 0;
            QCOMPARE(nrp_screen_decode(reinterpret_cast<const quint8 *>(bytes.constData()),
                                       bytes.size(), 1, &offset, &pixel, false), int(NRP_INVALID));
            QCOMPARE(offset, 0u);
        }
        const auto last = QByteArray::fromHex("0000000100012bff4002ffff");
        std::uint32_t offset = NRP_PIXELS - 1;
        QCOMPARE(nrp_screen_decode(reinterpret_cast<const quint8 *>(last.constData()), last.size(),
                                   1, &offset, nullptr, true), int(NRP_INVALID));
    }

    void negotiatedLimits()
    {
        ScriptedTransport transport;
        transport.frameCapacity = 52;
        transport.messageCapacity = 256;
        AgentSession session(transport);
        PeerInfo peer;
        QString error;
        QVERIFY2(session.hello(peer, 1000, error), qPrintable(error));
        QCOMPARE(peer.frameCapacity, 52);
        QCOMPARE(peer.messageCapacity, 256);
        const QByteArray payload(256, '\x81');
        QByteArray pong;
        QVERIFY2(session.ping(payload, pong, 1000, error), qPrintable(error));
        QCOMPARE(pong, payload);
        const auto writes = transport.writeTimeouts.size();
        QVERIFY(!session.ping(QByteArray(257, 'x'), pong, 1000, error));
        QCOMPARE(transport.writeTimeouts.size(), writes);
        QCOMPARE(pong, payload);
        QVERIFY(session.close(1000, error));
    }

    void invalidNegotiatedLimits_data()
    {
        QTest::addColumn<int>("frameCapacity");
        QTest::addColumn<int>("messageCapacity");
        QTest::newRow("frame-too-small") << 51 << 4096;
        QTest::newRow("frame-too-large") << 241 << 4096;
        QTest::newRow("message-too-small") << 240 << 23;
        QTest::newRow("message-too-large") << 240 << 4097;
    }

    void invalidNegotiatedLimits()
    {
        QFETCH(int, frameCapacity);
        QFETCH(int, messageCapacity);
        ScriptedTransport transport;
        transport.frameCapacity = frameCapacity;
        transport.messageCapacity = messageCapacity;
        AgentSession session(transport);
        PeerInfo peer;
        QString error;
        QVERIFY(!session.hello(peer, 100, error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(peer.version, 0);
        QVERIFY(!session.close(100, error));
        QCOMPARE(transport.closes, 1);
    }

    void rejectedHello_data()
    {
        QTest::addColumn<int>("fault");
        QTest::newRow("nonce") << int(ScriptedTransport::WrongNonce);
        QTest::newRow("version") << int(ScriptedTransport::BadVersion);
        QTest::newRow("reserved") << int(ScriptedTransport::ReservedHello);
        QTest::newRow("frame-capacity") << int(ScriptedTransport::BadCapacity);
        QTest::newRow("sequence") << int(ScriptedTransport::WrongSequence);
        QTest::newRow("error") << int(ScriptedTransport::ProtocolError);
        QTest::newRow("timeout") << int(ScriptedTransport::Timeout);
    }

    void rejectedHello()
    {
        QFETCH(int, fault);
        ScriptedTransport transport;
        transport.faultType = NRP_HELLO;
        transport.fault = static_cast<ScriptedTransport::Fault>(fault);
        AgentSession session(transport);
        PeerInfo peer{9, 8, 7, 6, 5};
        QString error;
        QVERIFY(!session.hello(peer, 100, error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(peer.version, 9);
        QCOMPARE(peer.sessionNonce, 5u);
        QByteArray pong("unchanged");
        QVERIFY(!session.ping("x", pong, 100, error));
        QCOMPARE(pong, QByteArray("unchanged"));
        QVERIFY(!session.close(100, error));
        QCOMPARE(transport.closes, 1);
    }

    void responseFailures_data()
    {
        QTest::addColumn<int>("fault");
        QTest::newRow("sequence") << int(ScriptedTransport::WrongSequence);
        QTest::newRow("error") << int(ScriptedTransport::ProtocolError);
        QTest::newRow("timeout") << int(ScriptedTransport::Timeout);
        QTest::newRow("crc") << int(ScriptedTransport::BadCrc);
        QTest::newRow("unknown-type") << int(ScriptedTransport::UnknownType);
        QTest::newRow("wrong-echo") << int(ScriptedTransport::WrongPong);
        QTest::newRow("fragment-gap") << int(ScriptedTransport::FragmentGap);
        QTest::newRow("frame-capacity") << int(ScriptedTransport::OversizedFrame);
        QTest::newRow("truncated") << int(ScriptedTransport::TruncatedFrame);
    }

    void responseFailures()
    {
        QFETCH(int, fault);
        ScriptedTransport transport;
        transport.frameCapacity = 64;
        AgentSession session(transport);
        PeerInfo peer;
        QString error;
        QVERIFY(session.hello(peer, 100, error));
        transport.fault = static_cast<ScriptedTransport::Fault>(fault);
        QByteArray pong("unchanged");
        const auto before = transport.reads;
        QVERIFY(!session.ping(QByteArray(100, 'x'), pong, 100, error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(pong, QByteArray("unchanged"));
        QCOMPARE(transport.requests.size(), std::size_t(2));
        if (fault == ScriptedTransport::WrongSequence || fault == ScriptedTransport::UnknownType
            || fault == ScriptedTransport::ProtocolError || fault == ScriptedTransport::BadCrc)
            QCOMPARE(transport.reads - before, 1);
        session.close(100, error);
        QCOMPARE(transport.closes, 1);
    }

    void responseExceedsMessageCapacity()
    {
        ScriptedTransport transport;
        transport.messageCapacity = NRP_HELLO_REPLY_SIZE;
        AgentSession session(transport);
        PeerInfo peer;
        QString error;
        QVERIFY(session.hello(peer, 100, error));
        AgentInfo info;
        info.osId = 123;
        QVERIFY(!session.deviceInfo(info, 100, error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(info.osId, 123u);
        QVERIFY(session.close(100, error));
        QCOMPARE(transport.closes, 1);
    }

    void invalidReplyPayloads()
    {
        ScriptedTransport transport;
        AgentSession session(transport);
        PeerInfo peer;
        QString error;
        QVERIFY(session.hello(peer, 100, error));
        transport.fault = ScriptedTransport::BadInfo;
        transport.faultType = NRP_DEVICE_INFO;
        AgentInfo info;
        info.osId = 123;
        QVERIFY(!session.deviceInfo(info, 100, error));
        QCOMPARE(info.osId, 123u);
        transport.fault = ScriptedTransport::BadClose;
        transport.faultType = NRP_CLOSE;
        QVERIFY(!session.close(100, error));
        QCOMPARE(transport.closes, 1);
        QVERIFY(transport.confirms.empty());
    }

    void closeTimeoutStillCloses()
    {
        ScriptedTransport transport;
        AgentSession session(transport);
        PeerInfo peer;
        QString error;
        QVERIFY(session.hello(peer, 100, error));
        transport.fault = ScriptedTransport::Timeout;
        transport.faultType = NRP_CLOSE;
        QVERIFY(!session.close(50, error));
        QCOMPARE(transport.requests.back(), int(NRP_CLOSE));
        QCOMPARE(transport.closes, 1);
        QVERIFY(transport.confirms.empty());
        QByteArray pong;
        QVERIFY(!session.ping({}, pong, 50, error));
    }

    void rejectedClose_data()
    {
        QTest::addColumn<int>("fault");
        QTest::newRow("sequence") << int(ScriptedTransport::WrongSequence);
        QTest::newRow("error") << int(ScriptedTransport::ProtocolError);
        QTest::newRow("crc") << int(ScriptedTransport::BadCrc);
        QTest::newRow("type") << int(ScriptedTransport::UnknownType);
        QTest::newRow("payload") << int(ScriptedTransport::BadClose);
        QTest::newRow("truncated") << int(ScriptedTransport::TruncatedFrame);
    }

    void rejectedClose()
    {
        QFETCH(int, fault);
        ScriptedTransport transport;
        AgentSession session(transport);
        PeerInfo peer;
        QString error;
        QVERIFY(session.hello(peer, 100, error));
        transport.fault = static_cast<ScriptedTransport::Fault>(fault);
        transport.faultType = NRP_CLOSE;
        QVERIFY(!session.close(100, error));
        QVERIFY(!error.isEmpty());
        QVERIFY(transport.confirms.empty());
        QCOMPARE(transport.closes, 1);
        QByteArray pong;
        QVERIFY(!session.ping({}, pong, 100, error));
    }

    void confirmWriteFailureStillCloses()
    {
        ScriptedTransport transport;
        AgentSession session(transport);
        PeerInfo peer;
        QString error;
        QVERIFY(session.hello(peer, 100, error));
        transport.fault = ScriptedTransport::WriteFailure;
        transport.faultType = NRP_CLOSE_CONFIRM;
        QVERIFY(!session.close(100, error));
        QCOMPARE(error, QStringLiteral("Scripted confirmation write failed."));
        QVERIFY((transport.confirms == std::vector<std::uint32_t>{2}));
        QCOMPARE(transport.closes, 1);
        QByteArray pong;
        QVERIFY(!session.ping({}, pong, 100, error));
    }

    void wholeCloseDeadline()
    {
        ScriptedTransport transport;
        AgentSession session(transport);
        PeerInfo peer;
        QString error;
        QVERIFY(session.hello(peer, 100, error));
        transport.writeDelay = 100;
        transport.readDelay = 10;
        QVERIFY(!session.close(180, error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(transport.closes, 1);
        QCOMPARE(transport.writeTimeouts.size(), std::size_t(3));
        QVERIFY(transport.writeTimeouts.back() < 100);
        QVERIFY(transport.confirms.empty());
    }

    void freshHelloResetsSession()
    {
        ScriptedTransport transport;
        AgentSession session(transport);
        PeerInfo peer;
        QString error;
        QVERIFY(session.hello(peer, 100, error));
        QByteArray pong;
        QVERIFY(session.ping("first", pong, 100, error));
        QVERIFY(session.close(100, error));
        QVERIFY(session.hello(peer, 100, error));
        QCOMPARE(transport.sequences.back(), 1u);
        QCOMPARE(transport.nonces.size(), std::size_t(2));
        QVERIFY(session.ping("second", pong, 100, error));
        QCOMPARE(transport.sequences.back(), 2u);
        QCOMPARE(pong, QByteArray("second"));
        QVERIFY(session.close(100, error));
    }

    void wholeRequestDeadline()
    {
        ScriptedTransport transport;
        transport.frameCapacity = 64;
        AgentSession session(transport);
        PeerInfo peer;
        QString error;
        QVERIFY(session.hello(peer, 1000, error));
        transport.writeDelay = 10;
        transport.readDelay = 10;
        QByteArray pong("unchanged");
        QVERIFY(!session.ping(QByteArray(100, 'x'), pong, 45, error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(pong, QByteArray("unchanged"));
        for (std::size_t i = 1; i < transport.writeTimeouts.size(); ++i)
            QVERIFY(transport.writeTimeouts[i] <= 45);
        for (std::size_t i = 1; i < transport.readTimeouts.size(); ++i)
            QVERIFY(transport.readTimeouts[i] <= 45);
        session.close(100, error);
        QCOMPARE(transport.closes, 1);
    }
};

QTEST_GUILESS_MAIN(AgentSessionTest)
#include "tst_agentsession.moc"
