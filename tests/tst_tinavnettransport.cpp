// SPDX-License-Identifier: GPL-3.0-only
#include "core/connectionworker.h"
#include "transport/tinavnettransport.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include <array>

namespace nremote {

class TiNavNetTransportTest : public QObject {
    Q_OBJECT

private slots:
    void connectionFailure()
    {
        ConnectionWorker worker;
        QSignalSpy states(&worker, &ConnectionWorker::stateChanged);
        worker.connectAgent(false, {}, QStringLiteral("relative"), {});
        QCOMPARE(states.size(), 1);
        QVERIFY(!states.front()[0].toBool());
        QVERIFY(!states.front()[1].toString().isEmpty());
        QCOMPARE(states.front()[2].toString(), QStringLiteral("The TI installation directory must be an absolute path."));
        worker.disconnectAgent();
        QCOMPARE(states.size(), 1);
    }

    void missingRuntime()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        TiNavNetTransport transport(dir.path(), dir.filePath("bridge.jar"));
        QString error;
        QVERIFY(!transport.open(0x5014, 100, error));
        QVERIFY(error.contains("runtime is missing"));
    }

    void missingSdk()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(QDir(dir.path()).mkpath("jre/bin"));
        QFile java(dir.filePath("jre/bin/java.exe"));
        QVERIFY(java.open(QIODevice::WriteOnly));
        java.close();
        TiNavNetTransport transport(dir.path(), dir.filePath("bridge.jar"));
        QString error;
        QVERIFY(!transport.open(0x5014, 100, error));
        QVERIFY(error.contains("SDK is missing"));
    }

    void missingBridge()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(QDir(dir.path()).mkpath("jre/bin"));
        QVERIFY(QDir(dir.path()).mkpath("lib"));
        for (const QString &name : {QStringLiteral("jre/bin/java.exe"), QStringLiteral("lib/navnet.jar")}) {
            QFile file(dir.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
        }
        TiNavNetTransport transport(dir.path(), dir.filePath("absent.jar"));
        QString error;
        QVERIFY(!transport.open(0x5014, 100, error));
        QVERIFY(error.contains("bridge jar is missing"));
    }

    void rejectPackets_data()
    {
        QTest::addColumn<QByteArray>("line");
        QTest::newRow("wrong-id") << QByteArray("NNB1 9 DATA 1 AA==");
        QTest::newRow("partial") << QByteArray("NNB1 7 DATA 2 AA==");
        QTest::newRow("empty") << QByteArray("NNB1 7 DATA 0 ");
        QTest::newRow("invalid-base64") << QByteArray("NNB1 7 DATA 1 %%%%");
        QTest::newRow("noncanonical-base64") << QByteArray("NNB1 7 DATA 1 AB==");
        QTest::newRow("missing-padding") << QByteArray("NNB1 7 DATA 1 AA");
        QTest::newRow("extra-field") << QByteArray("NNB1 7 DATA 1 AA== extra");
        QTest::newRow("leading-zero-id") << QByteArray("NNB1 07 DATA 1 AA==");
        QTest::newRow("id-overflow") << QByteArray("NNB1 4294967296 DATA 1 AA==");
        QTest::newRow("oversized") << QByteArray("NNB1 7 DATA 1441 ") + QByteArray(1441, 'x').toBase64();
    }

    void rejectPackets()
    {
        QFETCH(QByteArray, line);
        TiNavNetTransport transport({}, {});
        transport.m_readId = 7;
        QString error;
        QVERIFY(!transport.parseLine(line, error));
        QVERIFY(!error.isEmpty());
        QVERIFY(transport.m_packet.isEmpty());
    }

    void retainPacketForLargerBuffer()
    {
        TiNavNetTransport transport({}, {});
        transport.m_open = true;
        transport.m_readId = 7;
        QString error;
        QVERIFY(transport.parseLine("NNB1 7 DATA 3 AQID", error));
        std::array<std::uint8_t, 2> small{0xaa, 0xbb};
        QCOMPARE(transport.read(small, 0, error), -1);
        QCOMPARE(small[0], 0xaa);
        QCOMPARE(small[1], 0xbb);
        QVERIFY(error.contains("retained"));
        std::array<std::uint8_t, 3> large{};
        QCOMPARE(transport.read(large, 0, error), 3);
        QVERIFY(error.isEmpty());
        QCOMPARE(large[0], 1);
        QCOMPARE(large[1], 2);
        QCOMPARE(large[2], 3);
        QCOMPARE(transport.m_readId, 0u);
    }

    void readArrivesDuringWrite()
    {
        TiNavNetTransport transport({}, {});
        transport.m_open = true;
        transport.m_readId = 7;
        transport.m_controlId = 8;
        transport.m_replyTag = "WROTE";
        transport.m_writeSize = 4;
        QString error;
        QVERIFY(transport.parseLine("NNB1 7 DATA 2 Bwg=", error));
        QVERIFY(!transport.m_reply);
        QVERIFY(transport.parseLine("NNB1 8 WROTE 4", error));
        QVERIFY(transport.m_reply);
        std::array<std::uint8_t, 2> bytes{};
        QCOMPARE(transport.read(bytes, 0, error), 2);
        QCOMPARE(bytes[0], 7);
        QCOMPARE(bytes[1], 8);
    }

    void rejectDuplicateRead()
    {
        TiNavNetTransport transport({}, {});
        transport.m_readId = 7;
        QString error;
        QVERIFY(transport.parseLine("NNB1 7 DATA 1 AQ==", error));
        QVERIFY(!transport.parseLine("NNB1 7 DATA 1 Ag==", error));
        QCOMPARE(transport.m_packet, QByteArray(1, '\1'));
    }

    void rejectPartialWrite()
    {
        TiNavNetTransport transport({}, {});
        transport.m_controlId = 8;
        transport.m_replyTag = "WROTE";
        transport.m_writeSize = 4;
        QString error;
        QVERIFY(!transport.parseLine("NNB1 8 WROTE 3", error));
        QVERIFY(error.contains("partial write"));
    }

    void rejectAmbiguousNode()
    {
        TiNavNetTransport transport({}, {});
        transport.m_replyTag = "OPEN";
        QString error;
        QVERIFY(!transport.parseLine("NNB1 0 OPEN 2 1 254", error));
        QVERIFY(error.contains("exactly one node"));
    }

    void fileServicePackets()
    {
        TiNavNetTransport transport({}, {});
        transport.m_replyTag = "OPEN";
        QString error;
        QVERIFY(!transport.parseLine("NNB1 0 OPEN 1 1 0", error));
        QVERIFY(transport.parseLine("NNB1 0 OPEN 1 1 1440", error));
        QCOMPARE(transport.maxPayload(), 1440);
        transport.m_readId = 7;
        const QByteArray contents(1440, 'x');
        QVERIFY(transport.parseLine("NNB1 7 DATA 1440 " + contents.toBase64(), error));
        QCOMPARE(transport.m_packet, contents);
    }

    void reportNodeFailure()
    {
        TiNavNetTransport transport({}, {});
        QString error;
        const QByteArray message("The existing TI server has no connected calculator.");
        QVERIFY(!transport.parseLine("NNB1 0 ERROR NODE " + message.toBase64(), error));
        QVERIFY(error.contains("NODE"));
        QVERIFY(error.contains("no connected calculator"));
    }
};

}

using nremote::TiNavNetTransportTest;
QTEST_GUILESS_MAIN(TiNavNetTransportTest)
#include "tst_tinavnettransport.moc"
