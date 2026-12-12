// SPDX-License-Identifier: GPL-3.0-only
#include "core/agentsession.h"
#include "core/filesession.h"
#include "headless.h"
#include "remote_keys.h"
#include "transport/deviceinfo.h"
#include "transport/nativeusbtransport.h"
#include "transport/tinavnettransport.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QTextStream>
#include <QThread>
#include <QtEndian>

#include <array>
#include <iostream>
#include <limits>
#include <memory>

namespace {

void report(const QString &event, QJsonObject details = {})
{
    details.insert(QStringLiteral("event"), event);
    details.insert(QStringLiteral("time"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    QTextStream(stdout) << QJsonDocument(details).toJson(QJsonDocument::Compact) << Qt::endl;
}

int changedPixels(const QImage &before, const QImage &down, const QImage &up = {})
{
    // Ignore the status bar clock. For Up, count only pixels restored after Down.
    int changed = 0;
    for (int y = 24; y < before.height(); ++y) {
        const auto *a = reinterpret_cast<const quint16 *>(before.constScanLine(y));
        const auto *b = reinterpret_cast<const quint16 *>(down.constScanLine(y));
        const auto *c = up.isNull() ? nullptr : reinterpret_cast<const quint16 *>(up.constScanLine(y));
        for (int x = 0; x < before.width(); ++x)
            changed += a[x] != b[x] && (!c || a[x] == c[x]);
    }
    return changed;
}

bool remoteTest(nremote::AgentSession &session, const QDir &output, QString &error)
{
    QImage before, down;
    int restored = 0;
    auto capture = [&](const QString &name, std::uint16_t key) {
        QElapsedTimer time;
        time.start();
        qint64 inputAckMs = 0;
        if (key != NRP_KEY_NONE) {
            if (!session.input(NRP_KEY_DOWN, key, 5000, error))
                return false;
            inputAckMs = time.elapsed();
            if (!session.input(NRP_KEY_UP, key, 5000, error))
                return false;
        }
        const auto releaseAckMs = time.elapsed();
        int polls = 0;
        qint64 firstFrameMs = 0;
        for (;;) {
            QImage frame;
            bool complete = false;
            const auto start = time.elapsed();
            do {
                const int remaining = 5000 - int(time.elapsed());
                if (remaining <= 0) {
                    error = QStringLiteral("Timed out waiting for %1 screen. Check list focus.").arg(name);
                    return false;
                }
                if (!session.screen(frame, complete, remaining, error))
                    return false;
            } while (!complete);
            const auto received = time.elapsed();
            if (++polls == 1)
                firstFrameMs = received;
            if (frame.isNull())
                continue;
            if (key == NRP_KEY_NONE) {
                before = frame;
            } else if (key == NRP_KEY_DOWN_ARROW) {
                if (!changedPixels(before, frame))
                    continue;
                down = frame;
            } else {
                restored = changedPixels(before, down, frame);
                if (!restored)
                    continue;
            }

            QFile image(output.filePath(name + QStringLiteral(".png")));
            if (!image.open(QIODevice::WriteOnly | QIODevice::NewOnly) || !frame.save(&image, "PNG")) {
                error = QStringLiteral("Cannot save new screenshot %1").arg(image.fileName());
                return false;
            }
            QJsonObject details{{QStringLiteral("path"), image.fileName()},
                                {QStringLiteral("elapsedMs"), received - start}};
            if (key != NRP_KEY_NONE) {
                details.insert(QStringLiteral("inputAckMs"), inputAckMs);
                details.insert(QStringLiteral("releaseAckMs"), releaseAckMs);
                details.insert(QStringLiteral("firstFrameMs"), firstFrameMs);
                details.insert(QStringLiteral("inputToFrameMs"), received);
                details.insert(QStringLiteral("polls"), polls);
            }
            report(QStringLiteral("screen"), details);
            return true;
        }
    };
    if (!output.mkpath(QStringLiteral("."))) {
        error = QStringLiteral("Cannot create screenshot directory.");
        return false;
    }
    if (!session.input(NRP_INPUT_RESET, NRP_KEY_NONE, 5000, error)
        || !capture(QStringLiteral("before"), NRP_KEY_NONE)
        || !capture(QStringLiteral("down"), NRP_KEY_DOWN_ARROW)
        || !capture(QStringLiteral("up"), NRP_KEY_UP_ARROW)
        || !session.input(NRP_INPUT_RESET, NRP_KEY_NONE, 5000, error))
        return false;

    report(QStringLiteral("screen_comparison"), {{QStringLiteral("restoredPixels"), restored}});
    return true;
}

bool fileOperation(nremote::FileSession &files, const QString &operation, const QStringList &paths,
                   QString &error)
{
    const auto &path = paths.first();
    if (operation == "list") {
        QList<nremote::FileEntry> entries;
        if (!files.list(path, entries, error))
            return false;
        QJsonArray items;
        for (const auto &entry : entries)
            items.append(QJsonObject{{"name", entry.name}, {"directory", entry.directory}, {"bytes", qint64(entry.size)}});
        report("directory", {{"path", path}, {"entries", items}});
        return true;
    }
    if (operation == "get")
        return files.download(path, paths.last(), error);
    if (operation == "put")
        return files.upload(path, paths.last(), error);
    if (operation == "mkdir")
        return files.mkdir(path, error);
    if (operation == "rename")
        return files.rename(path, paths.last(), error);
    if (operation == "rm" || operation == "rmdir")
        return files.remove(path, operation == "rmdir", error);
    error = QStringLiteral("Unknown file operation: %1").arg(operation);
    return false;
}

QByteArray payload(int size, quint64 sequence)
{
    QByteArray bytes(size, Qt::Uninitialized);
    for (int i = 0; i < size; ++i)
        bytes[i] = static_cast<char>((i ^ sequence) & 0xff);
    if (size >= 8)
        qToBigEndian(sequence, reinterpret_cast<uchar *>(bytes.data()));
    if (size >= 16)
        qToBigEndian(QRandomGenerator::global()->generate64(), reinterpret_cast<uchar *>(bytes.data() + 8));
    return bytes;
}

}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("nRemoteII-cli"));
    QCoreApplication::setApplicationVersion(QStringLiteral(NREMOTE_VERSION));
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("CX II USB diagnostics and real NRP Agent acceptance"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOptions({
        {QStringLiteral("list"), QStringLiteral("Read USB descriptors without claiming calculator interfaces")},
        {QStringList{"headlessmode", "headless"}, QStringLiteral("Interactive UTF-8 JSON lines over stdin/stdout. Send {\"cmd\":\"help\"} or {\"cmd\":\"connect\"}.")},
        {QStringLiteral("files"), QStringLiteral("TI documents: list DIR, get REMOTE LOCAL, put LOCAL REMOTE, mkdir DIR, rename OLD NEW, rm FILE, rmdir EMPTY_DIR"), QStringLiteral("operation")},
        {QStringLiteral("device-info"), QStringLiteral("Query native TI device-info service 0x4020")},
        {QStringLiteral("probe"), QStringLiteral("HELLO, DEVICE_INFO, empty/fragmented PING/PONG, CLOSE")},
        {QStringLiteral("remote-test"), QStringLiteral("On a focused list with a following item, capture before/Down/Up to a new directory"), QStringLiteral("directory")},
        {QStringLiteral("soak-seconds"), QStringLiteral("Keep one real Agent session for the specified duration"), QStringLiteral("seconds")},
        {QStringLiteral("interval-ms"), QStringLiteral("Soak PING interval"), QStringLiteral("milliseconds"), QStringLiteral("1000")},
        {QStringLiteral("backend"), QStringLiteral("navnet or usb; USB needs exclusive access and may synchronize device time"), QStringLiteral("backend"), QStringLiteral("navnet")},
        {QStringLiteral("device"), QStringLiteral("USB interface path; auto-selects when exactly one is found"), QStringLiteral("path")},
        {QStringLiteral("ti-dir"), QStringLiteral("TI student software installation directory"), QStringLiteral("directory"), nremote::tiInstallationDirectory()},
        {QStringLiteral("bridge-jar"), QStringLiteral("Absolute path of this project's optional NavNet bridge"), QStringLiteral("path"), nremote::navNetBridgeJar()}
    });
    parser.process(app);
    const bool list = parser.isSet(QStringLiteral("list"));
    const bool nativeInfo = parser.isSet(QStringLiteral("device-info"));
    const bool probe = parser.isSet(QStringLiteral("probe"));
    const bool soak = parser.isSet(QStringLiteral("soak-seconds"));
    const bool remote = parser.isSet(QStringLiteral("remote-test"));
    const bool files = parser.isSet("files");
    const bool headless = parser.isSet("headlessmode");
    const QString operation = parser.value("files");
    const auto paths = parser.positionalArguments();
    if (int(list) + int(nativeInfo) + int(probe) + int(soak) + int(remote) + int(files) + int(headless) != 1)
        parser.showHelp(2);
    if (files) {
        const bool pair = operation == "get" || operation == "put" || operation == "rename";
        const bool single = operation == "list" || operation == "mkdir" || operation == "rm" || operation == "rmdir";
        if ((!pair && !single) || paths.size() != (pair ? 2 : 1))
            parser.showHelp(2);
    } else if (!paths.empty())
        parser.showHelp(2);

    if (list) {
        QJsonArray devices;
        for (const auto &device : nremote::UsbDiscovery::scan())
            devices.append(nremote::deviceJson(device));
        report(QStringLiteral("usb_devices"), {{QStringLiteral("devices"), devices}});
        return 0;
    }
    const QString backend = parser.value(QStringLiteral("backend"));
    if (backend != QStringLiteral("usb") && backend != QStringLiteral("navnet")) {
        report(QStringLiteral("error"), {{QStringLiteral("message"), QStringLiteral("Backend must be navnet or usb")}});
        return 2;
    }
    bool secondsOk = false;
    const qint64 seconds = parser.value(QStringLiteral("soak-seconds")).toLongLong(&secondsOk);
    bool intervalOk = false;
    const int interval = parser.value(QStringLiteral("interval-ms")).toInt(&intervalOk);
    if (soak && (!secondsOk || seconds <= 0 || seconds > std::numeric_limits<qint64>::max() / 1000
                 || !intervalOk || interval <= 0)) {
        report(QStringLiteral("error"), {{QStringLiteral("message"), QStringLiteral("Soak duration and interval must be positive and representable")}});
        return 2;
    }
    std::unique_ptr<nremote::ITransport> transport;
    if (backend == QStringLiteral("usb")) {
        QString path = parser.value(QStringLiteral("device"));
        if (path.isEmpty()) {
            const auto devices = nremote::UsbDiscovery::scan();
            if (devices.size() != 1 || devices.first().interfacePath.isEmpty()) {
                report(QStringLiteral("error"), {{QStringLiteral("message"), QStringLiteral("Select a usable USB interface with --list and --device")}});
                return 2;
            }
            path = devices.first().interfacePath;
        }
        transport = std::make_unique<nremote::NativeUsbTransport>(path);
    } else {
        transport = std::make_unique<nremote::TiNavNetTransport>(parser.value(QStringLiteral("ti-dir")),
                                                               parser.value(QStringLiteral("bridge-jar")));
    }
    if (headless)
        return nremote::runHeadless(*transport, std::cin, std::cout);
    auto fail = [&transport](const QString &error) {
        transport->close();
        report(QStringLiteral("error"), {{QStringLiteral("message"), error}});
        return 1;
    };
    QString error;
    if (files) {
        if (!transport->open(nremote::FileSession::service, 5000, error))
            return fail(error);
        nremote::FileSession session(*transport);
        if (!fileOperation(session, operation, paths, error))
            return fail(error);
        transport->close();
        report("file_complete", {{"operation", operation}});
        return 0;
    }
    if (!transport->open(nativeInfo ? 0x4020 : NRP_SERVICE_ID, 5000, error))
        return fail(error);
    if (nativeInfo) {
        const std::array<std::uint8_t, 1> query{1};
        std::array<std::uint8_t, 240> reply{};
        if (!transport->write(query, 5000, error))
            return fail(error);
        const auto count = transport->read(reply, 5000, error);
        if (count <= 1 || reply[0] != query[0])
            return fail(error.isEmpty() ? QStringLiteral("TI device-info response is missing or malformed") : error);
        transport->close();
        report(QStringLiteral("device_info_response"), {{QStringLiteral("backend"), backend},
               {QStringLiteral("service"), 0x4020}, {QStringLiteral("responseBytes"), count}});
        return 0;
    }

    nremote::AgentSession session(*transport);
    nremote::PeerInfo peer;
    nremote::AgentInfo initial;
    if (!session.hello(peer, 5000, error) || !session.deviceInfo(initial, 5000, error))
        return fail(error);
    report(QStringLiteral("agent_hello"), {{QStringLiteral("backend"), backend},
           {QStringLiteral("version"), peer.version}, {QStringLiteral("frameCapacity"), peer.frameCapacity},
           {QStringLiteral("messageCapacity"), peer.messageCapacity}, {QStringLiteral("sessionNonce"), qint64(peer.sessionNonce)},
           {QStringLiteral("device"), agentJson(initial)}});
    if (remote) {
        if (peer.agentBuild < NRP_REMOTE_BUILD)
            return fail(QStringLiteral("Launch the resident nRemote II 0.4 Agent first."));
        const bool ok = remoteTest(session, QDir(parser.value(QStringLiteral("remote-test"))), error);
        QString closeError;
        const bool closed = session.close(3000, closeError);
        if (!ok || !closed)
            return fail(ok ? closeError : error);
        report(QStringLiteral("remote_test_complete"));
        return 0;
    }
    quint64 pings = 0;
    auto ping = [&](int size) {
        const QByteArray request = payload(size, pings + 1);
        QByteArray reply;
        if (!session.ping(request, reply, 5000, error))
            return false;
        ++pings;
        return true;
    };
    QElapsedTimer elapsed;
    elapsed.start();
    for (const int size : {0, 8, 32, peer.frameCapacity - int(NRP_HEADER_SIZE), peer.messageCapacity}) {
        QElapsedTimer pingElapsed;
        pingElapsed.start();
        if (!ping(size))
            return fail(error);
        report(QStringLiteral("probe_pong"), {{QStringLiteral("bytes"), size}, {QStringLiteral("elapsedMs"), pingElapsed.elapsed()}});
    }
    if (soak)
        elapsed.restart();
    qint64 nextReport = 15000;
    nremote::AgentInfo latest = initial;
    if (soak) {
        const qint64 duration = seconds * 1000;
        while (elapsed.elapsed() < duration) {
            const qint64 started = elapsed.elapsed();
            if (!ping(32))
                return fail(error);
            if (elapsed.elapsed() >= nextReport) {
                if (!session.deviceInfo(latest, 5000, error))
                    return fail(error);
                if (latest.uptimeSeconds < initial.uptimeSeconds || latest.requests < initial.requests
                    || latest.responses < initial.responses || latest.agentBuild != initial.agentBuild)
                    return fail(QStringLiteral("Agent identity, uptime or counters changed during the session"));
                report(QStringLiteral("soak_progress"), {{QStringLiteral("elapsedMs"), elapsed.elapsed()},
                       {QStringLiteral("pings"), qint64(pings)}, {QStringLiteral("device"), agentJson(latest)}});
                nextReport = elapsed.elapsed() + 15000;
            }
            const qint64 sleep = qMin<qint64>(interval - (elapsed.elapsed() - started), duration - elapsed.elapsed());
            if (sleep > 0)
                QThread::msleep(static_cast<unsigned long>(sleep));
        }
    }
    const qint64 elapsedMs = elapsed.elapsed();
    if (!session.deviceInfo(latest, 5000, error))
        return fail(error);
    if (latest.requests <= initial.requests || latest.responses <= initial.responses
        || latest.uptimeSeconds < initial.uptimeSeconds)
        return fail(QStringLiteral("Device counters or uptime do not show continued execution"));
    if (!session.close(3000, error))
        return fail(error);
    report(soak ? QStringLiteral("soak_complete") : QStringLiteral("probe_complete"),
           {{QStringLiteral("elapsedMs"), elapsedMs}, {QStringLiteral("pings"), qint64(pings)},
            {QStringLiteral("device"), agentJson(latest)}});
    return 0;
}
