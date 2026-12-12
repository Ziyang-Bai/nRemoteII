// SPDX-License-Identifier: GPL-3.0-only
#include "core/filesession.h"

#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QtTest>

#include <cstring>

using namespace nremote;

namespace {

const auto ok = QByteArray::fromHex("ff00");
const auto end = QByteArray::fromHex("ff11");
const auto listRoot = QByteArray::fromHex("0d 2f0000000000000000");
const auto listD = QByteArray::fromHex("0d 2f6400000000000000");
const auto folder = QByteArray::fromHex("100013 640000000000000000 00000000 00000001 01 00");
const auto document = QByteArray::fromHex("100015 e8af95e9aa8c2e746e7300 81234567 01112233 00 00");
const auto get = QByteArray::fromHex("0701 2f612e746e73000000");
const auto size3 = QByteArray::fromHex("0301 000000000000000000 00000003");

class ScriptedTransport : public ITransport {
public:
    bool open(std::uint16_t, int, QString &error) override
    {
        error = QStringLiteral("FileSession must not open the transport.");
        return false;
    }

    void close() override { replies.clear(); }
    int maxPayload() const override { return capacity; }

    bool write(std::span<const std::uint8_t> packet, int timeoutMs, QString &error) override
    {
        requests.emplaceBack(reinterpret_cast<const char *>(packet.data()), qsizetype(packet.size()));
        if (timeoutMs <= 0 || packet.size() > std::size_t(capacity) || requests.size() == failWrite) {
            error = QStringLiteral("Scripted write failed.");
            return false;
        }
        return true;
    }

    qint64 read(std::span<std::uint8_t> packet, int timeoutMs, QString &error) override
    {
        if (replies.isEmpty())
            return 0;
        const auto reply = replies.takeFirst();
        if (timeoutMs <= 0 || reply.size() > qsizetype(packet.size())) {
            error = QStringLiteral("Invalid read deadline or buffer.");
            return -1;
        }
        std::memcpy(packet.data(), reply.constData(), std::size_t(reply.size()));
        return reply.size();
    }

    int capacity = 1440;
    int failWrite = -1;
    QList<QByteArray> requests;
    QList<QByteArray> replies;
};

} // namespace

class FileSessionTest : public QObject {
    Q_OBJECT

private slots:
    void refreshDirectory()
    {
        ScriptedTransport transport;
        transport.replies = {ok, folder, document, end, end, ok, end, ok};
        FileSession session(transport);
        QString error;
        QList<FileEntry> entries;
        QVERIFY2(session.list("/", entries, error), qPrintable(error));
        QCOMPARE(entries.size(), 2);
        QCOMPARE(entries[0].name, QStringLiteral("d"));
        QVERIFY(entries[0].directory);
        QCOMPARE(entries[1].name, QStringLiteral("\u8bd5\u9a8c.tns"));
        QCOMPARE(entries[1].size, 0x81234567u);
        QVERIFY(!entries[1].directory);
        QVERIFY2(session.list("/d", entries, error), qPrintable(error));
        QVERIFY(entries.isEmpty());
        const QList<QByteArray> expected{listRoot, "\x0e", "\x0e", "\x0e", "\x0f", listD, "\x0e", "\x0f"};
        QCOMPARE(transport.requests, expected);
        QVERIFY(transport.replies.isEmpty());
    }

    void invalidListing_data()
    {
        QTest::addColumn<QByteArray>("reply");
        QTest::newRow("truncated") << document.left(15);
        QTest::newRow("bad UTF-8") << QByteArray(folder).replace(3, 1, "\xc0");
        QTest::newRow("traversal") << QByteArray(folder).replace(3, 2, "..");
        QTest::newRow("separator") << QByteArray(folder).replace(3, 3, "a/b");
        QTest::newRow("no terminator") << QByteArray(folder).replace(3, 9, "123456789");
        QTest::newRow("bad type") << QByteArray(folder).replace(20, 1, "\x02");
        QTest::newRow("error is not EOF") << QByteArray::fromHex("ff10");
        QTest::newRow("truncated status") << QByteArray::fromHex("ff");
    }

    void invalidListing()
    {
        QFETCH(QByteArray, reply);
        ScriptedTransport transport;
        transport.replies = {ok, document, reply, ok};
        FileSession session(transport);
        QString error;
        QList<FileEntry> entries{{QStringLiteral("previous"), 0, true}};
        QVERIFY(!session.list("/", entries, error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(entries.size(), 1);
        QCOMPARE(entries.front().name, QStringLiteral("previous"));
    }

    void mutations()
    {
        ScriptedTransport transport;
        transport.replies = {ok, end, ok, ok, ok, end, ok, ok, ok, ok, end, ok, ok};
        FileSession session(transport);
        QString error;
        QVERIFY2(session.mkdir("/d", error), qPrintable(error));
        QVERIFY2(session.rename("/d/a", "/d/b", error), qPrintable(error));
        QVERIFY2(session.remove("/d/b", false, error), qPrintable(error));
        QVERIFY2(session.remove("/d", true, error), qPrintable(error));
        const QList<QByteArray> expected{
            listRoot, "\x0e", "\x0f", QByteArray::fromHex("0a03 2f6400000000000000"),
            listD, "\x0e", "\x0f", QByteArray::fromHex("2101 2f642f610000000000 2f642f620000000000"),
            QByteArray::fromHex("0901 2f642f620000000000"),
            listD, "\x0e", "\x0f", QByteArray::fromHex("0b03 2f6400000000000000")};
        QCOMPARE(transport.requests, expected);
    }

    void unsafePaths()
    {
        ScriptedTransport transport;
        transport.capacity = 254;
        FileSession session(transport);
        QString error;
        const QStringList paths{"", "/", "relative", "/a/../b", "/.", "/a//b", "/a/", "/a\\b",
                                QStringLiteral("/a\0b"), u'/' + QString(84, u'\u8bd5')};
        for (const auto &path : paths) {
            QVERIFY(!session.remove(path, false, error));
            QVERIFY(!error.isEmpty());
        }
        QVERIFY(transport.requests.isEmpty());
    }

    void documentNames()
    {
        QVERIFY(validDocumentName(u"\u8d44\u6599 1.tns"));
        for (const auto name : {u"", u".", u"..", u"a/b", u"a\\b", u" a", u"a ", u"a:b", u"a\tb"})
            QVERIFY(!validDocumentName(name));
        QVERIFY(!validDocumentName(QStringLiteral("a\0b")));

        ScriptedTransport transport;
        transport.replies = {ok, QByteArray(folder).replace(3, 3, " a:"), end, ok};
        FileSession session(transport);
        QList<FileEntry> entries;
        QString error;
        QVERIFY2(session.list("/", entries, error), qPrintable(error));
        QCOMPARE(entries.size(), 1);
        QCOMPARE(entries.front().name, QStringLiteral(" a:"));
        QVERIFY(!validDocumentName(entries.front().name));
    }

    void protectCalculatorFiles()
    {
        QTemporaryFile local;
        QVERIFY(local.open());
        const QString source = local.fileName();
        local.close();
        ScriptedTransport transport;
        FileSession session(transport);
        QString error;
        const QString target = QStringLiteral("/\u8bd5\u9a8c.TNS");
        transport.replies = {ok, document, end, ok};
        QVERIFY(!session.upload(source, target, error));
        QVERIFY(error.contains(target));
        transport.replies = {ok, document, end, ok};
        QVERIFY(!session.rename("/a.tns", target, error));
        transport.replies = {ok, document, end, ok};
        QVERIFY(!session.remove("/d", true, error));
        const QList<QByteArray> expected{listRoot, "\x0e", "\x0e", "\x0f", listRoot, "\x0e", "\x0e", "\x0f",
                                         listD, "\x0e", "\x0e", "\x0f"};
        QCOMPARE(transport.requests, expected);
    }

    void upload_data()
    {
        QTest::addColumn<int>("capacity");
        QTest::addColumn<QByteArray>("length");
        QTest::newRow("small packets") << 254 << QByteArray::fromHex("00000100");
        QTest::newRow("large packets") << 1440 << QByteArray::fromHex("000005a2");
    }

    void upload()
    {
        QFETCH(int, capacity);
        QFETCH(QByteArray, length);
        const QByteArray data(capacity - 1, '\0');
        QTemporaryFile local;
        QVERIFY(local.open());
        QCOMPARE(local.write(data), data.size());
        QCOMPARE(local.write("abc"), 3);
        const QString source = local.fileName();
        local.close();
        ScriptedTransport transport;
        transport.capacity = capacity;
        transport.replies = {ok, end, ok, "\x04", ok};
        FileSession session(transport);
        QList<qint64> progress;
        session.progress = [&](qint64 done, qint64 total) {
            progress.append(done);
            return total == data.size() + 3;
        };
        QString error;
        QVERIFY2(session.upload(source, QStringLiteral("/\u8bd5.tns"), error), qPrintable(error));
        const QList<QByteArray> expected{listRoot, "\x0e", "\x0f", QByteArray::fromHex("0301 2fe8af952e746e7300") + length,
                                         '\x05' + data, "\x05" "abc"};
        QCOMPARE(transport.requests, expected);
        QCOMPARE(progress, QList<qint64>({0, capacity - 1, capacity + 2}));
        QVERIFY(transport.replies.isEmpty());
    }

    void uploadFailure()
    {
        QTemporaryFile local;
        QVERIFY(local.open());
        QCOMPARE(local.write(QByteArray(300, 'x')), 300);
        const QString source = local.fileName();
        local.close();
        ScriptedTransport transport;
        transport.capacity = 254;
        transport.replies = {ok, end, ok, "\x04", QByteArray::fromHex("ff14")};
        FileSession session(transport);
        QString error;
        QVERIFY(!session.upload(source, "/a.tns", error));
        QVERIFY(error.contains("FF14"));
        transport.requests.clear();
        transport.replies = {ok, end, ok, "\x04", ok};
        session.progress = [](qint64 done, qint64) { return done == 0; };
        QVERIFY(!session.upload(source, "/b.tns", error));
        QCOMPARE(transport.requests.size(), 5);
        QCOMPARE(transport.requests.back(), '\x05' + QByteArray(253, 'x'));
    }

    void download()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QByteArray data(1439, '\0');
        ScriptedTransport transport;
        transport.capacity = 254;
        transport.replies = {QByteArray::fromHex("0301 000000000000000000 000005a1"),
                             QByteArray::fromHex("056162"), '\x05' + data, ok, end, ok};
        FileSession session(transport);
        QString error;
        QFile local(dir.filePath("received"));
        QVERIFY2(session.download("/a.tns", local.fileName(), error), qPrintable(error));
        QVERIFY(local.open(QIODevice::ReadOnly));
        QCOMPARE(local.readAll(), "ab" + data);
        QList<FileEntry> entries;
        QVERIFY2(session.list("/", entries, error), qPrintable(error));
        const QList<QByteArray> expected{get, "\x04", ok, listRoot, "\x0e", "\x0f"};
        QCOMPARE(transport.requests, expected);
    }

    void emptyFiles()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        ScriptedTransport transport;
        transport.replies = {QByteArray::fromHex("0301 000000000000000000 00000000"), ok, end, ok, "\x04", ok};
        FileSession session(transport);
        QString error;
        const QString local = dir.filePath("empty");
        QVERIFY2(session.download("/a.tns", local, error), qPrintable(error));
        QVERIFY(QFileInfo::exists(local));
        QCOMPARE(QFileInfo(local).size(), 0);
        QVERIFY2(session.upload(local, "/a.tns", error), qPrintable(error));
        const QList<QByteArray> expected{get, "\x04", ok, listRoot, "\x0e", "\x0f",
                                         QByteArray::fromHex("0301 2f612e746e73000000 00000000")};
        QCOMPARE(transport.requests, expected);
    }

    void incompleteDownload_data()
    {
        QTest::addColumn<QList<QByteArray>>("replies");
        QTest::addColumn<int>("failWrite");
        QTest::addColumn<bool>("cancel");
        QTest::newRow("timeout") << QList<QByteArray>{size3, "\x05x"} << -1 << false;
        QTest::newRow("bad header") << QList<QByteArray>{size3.left(14)} << -1 << false;
        QTest::newRow("empty packet") << QList<QByteArray>{size3, "\x05"} << -1 << false;
        QTest::newRow("overshoot") << QList<QByteArray>{size3, "\x05xxxx"} << -1 << false;
        QTest::newRow("wrong opcode") << QList<QByteArray>{size3, "\x04xyz"} << -1 << false;
        QTest::newRow("device error") << QList<QByteArray>{size3, QByteArray::fromHex("ff0a")} << -1 << false;
        QTest::newRow("final write") << QList<QByteArray>{size3, "\x05xyz"} << 3 << false;
        QTest::newRow("cancelled") << QList<QByteArray>{size3, "\x05xy", "\x05z"} << -1 << true;
    }

    void incompleteDownload()
    {
        QFETCH(QList<QByteArray>, replies);
        QFETCH(int, failWrite);
        QFETCH(bool, cancel);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        ScriptedTransport transport;
        transport.replies = replies;
        transport.failWrite = failWrite;
        FileSession session(transport);
        if (cancel)
            session.progress = [](qint64 done, qint64) { return done == 0; };
        QString error;
        QVERIFY(!session.download("/a.tns", dir.filePath("received"), error));
        QVERIFY(!error.isEmpty());
        QVERIFY(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden).isEmpty());
        QCOMPARE(transport.requests.count(ok), failWrite == 3 ? 1 : 0);
    }

    void protectLocalFiles()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        ScriptedTransport transport;
        transport.replies = {size3, "\x05xyz"};
        FileSession session(transport);
        QFile local(dir.filePath("received"));
        session.progress = [&](qint64 done, qint64) {
            if (done) {
                if (!local.open(QIODevice::NewOnly | QIODevice::WriteOnly) || local.write("original") != 8)
                    return false;
                local.close();
            }
            return true;
        };
        QString error;
        QVERIFY(!session.download("/a.tns", local.fileName(), error));
        QVERIFY(local.open(QIODevice::ReadOnly));
        QCOMPARE(local.readAll(), QByteArray("original"));
        transport.requests.clear();
        QVERIFY(!session.download("/a.tns", local.fileName(), error));
        QVERIFY(transport.requests.isEmpty());
    }
};

QTEST_GUILESS_MAIN(FileSessionTest)
#include "tst_filesession.moc"
