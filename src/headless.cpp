// SPDX-License-Identifier: GPL-3.0-only
#include "headless.h"
#include "core/agentsession.h"
#include "core/remote_key.h"
#include "screen.h"

#include <QBuffer>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QList>
#include <QMetaEnum>
#include <QThread>
#include <QTimer>

#include <bitset>
#include <istream>
#include <ostream>
#include <thread>

namespace nremote {

QJsonObject agentJson(const AgentInfo &info)
{
    return {{QStringLiteral("osId"), qint64(info.osId)},
            {QStringLiteral("ndlessRevision"), qint64(info.ndlessRevision)},
            {QStringLiteral("hardwareSubtype"), qint64(info.hardwareSubtype)},
            {QStringLiteral("requests"), qint64(info.requests)},
            {QStringLiteral("responses"), qint64(info.responses)},
            {QStringLiteral("uptimeSeconds"), qint64(info.uptimeSeconds)},
            {QStringLiteral("agentBuild"), qint64(info.agentBuild)}};
}

namespace {

constexpr int timeout = 5000;
constexpr int documentTimeout = 60000;
constexpr int heartbeat = 2000; // Agent closes idle NI reads after ten seconds.

const auto &remoteKeys()
{
    static const auto keys = [] {
        QList<QPair<QString, nrp_key>> result;
        const auto meta = QMetaEnum::fromType<RemoteKeyCode>();
        result.reserve(meta.keyCount());
        for (int i = 0; i < meta.keyCount(); ++i) {
            const auto key = static_cast<RemoteKeyCode>(meta.value(i));
            result.emplaceBack(keyName(key), protocolKey(key));
        }
        return result;
    }();
    return keys;
}

class Headless {
public:
    explicit Headless(ITransport &transport) : transport(transport), session(transport) {}

    QJsonObject execute(const QJsonObject &request);
    void keepAlive();
    bool close(QString &error);

private:
    bool command(const QJsonObject &request, QJsonObject &reply, QString &error);
    bool send(quint8 action, quint32 value, QString &error);
    bool wait(int ms, QString &error);
    bool screen(const QJsonObject &request, QJsonObject &reply, QString &error);
    bool launch(const QJsonObject &request, QJsonObject &reply, QString &error);
    bool lost(const QString &message);

    ITransport &transport;
    AgentSession session;
    PeerInfo peer;
    bool connected = false;
    bool pointer = false;
    int sessionTimeout = timeout;
    QString failure;
    std::bitset<NRP_KEY_Z + 1> held;
    QImage frame;
};

bool Headless::lost(const QString &message)
{
    failure = message;
    transport.close();
    connected = false;
    sessionTimeout = timeout;
    held.reset();
    frame = {};
    return false;
}

bool Headless::close(QString &error)
{
    if (!connected)
        return true;
    sessionTimeout = timeout;
    const bool released = send(NRP_INPUT_RESET, NRP_KEY_NONE, error);
    if (!released)
        return false;
    connected = false;
    frame = {};
    return session.close(3000, error);
}

void Headless::keepAlive()
{
    QByteArray pong;
    QString error;
    if (connected && !session.ping({}, pong, sessionTimeout, error))
        lost(error);
}

bool Headless::wait(int ms, QString &error)
{
    QDeadlineTimer deadline(ms, Qt::PreciseTimer);
    while (const auto remaining = deadline.remainingTime()) {
        QThread::msleep(static_cast<unsigned long>(qMin<qint64>(remaining, heartbeat)));
        if (remaining < heartbeat)
            break;
        keepAlive();
        if (!connected) {
            error = failure;
            return false;
        }
    }
    return true;
}

bool Headless::send(quint8 action, quint32 value, QString &error)
{
    if (!session.input(action, value, sessionTimeout, error))
        return lost(error);
    if (action == NRP_INPUT_RESET)
        held.reset();
    else if (action == NRP_KEY_DOWN || action == NRP_KEY_UP)
        held.set(value, action == NRP_KEY_DOWN);
    return true;
}

bool Headless::screen(const QJsonObject &request, QJsonObject &reply, QString &error)
{
    const int waitMs = request.contains("waitMs") ? request.value("waitMs").toInt(-1) : 0;
    const QString path = request.value("path").toString();
    if (waitMs < 0 || (request.contains("path") && path.isEmpty())) {
        error = "Expected a nonnegative integer waitMs and an optional nonempty path.";
        return false;
    }
    QElapsedTimer clock;
    clock.start();
    QImage next;
    for (;;) {
        bool complete = false;
        // Each completed chunk advances the snapshot. A full game frame
        // can span many USB time slices while the guest owns the CPU.
        do {
            if (!session.screen(next, complete, sessionTimeout, error))
                return lost(error);
        } while (!complete);
        if (!next.isNull() || clock.elapsed() >= waitMs)
            break;
        QThread::msleep(10);
    }
    reply["changed"] = !next.isNull();
    if (!next.isNull())
        frame = next;
    QBuffer png;
    if (!png.open(QIODevice::WriteOnly) || !frame.save(&png, "PNG")) {
        error = "PNG encoding failed.";
        return false;
    }
    if (path.isEmpty()) {
        reply["pngBase64"] = QString::fromLatin1(png.data().toBase64());
    } else {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
            error = file.errorString();
            return false;
        }
        if (file.write(png.data()) != png.size() || !file.flush()) {
            error = file.errorString();
            file.remove();
            return false;
        }
        reply["path"] = path;
    }
    reply["width"] = frame.width();
    reply["height"] = frame.height();
    return true;
}

bool Headless::launch(const QJsonObject &request, QJsonObject &reply, QString &error)
{
    if (peer.agentBuild < NRP_LAUNCH_BUILD) {
        error = "Remote launch needs a newer nRemote II Agent.";
        return false;
    }
    const auto value = request.value("path");
    const auto path = value.toString().toUtf8();
    if (!value.isUndefined() && (!path.startsWith('/') || path.contains('\0')
                                 || path.startsWith("/documents/"))) {
        error = "Expected an absolute calculator path such as /Apps/app.tns, without /documents.";
        return false;
    }
    if (path.size() > peer.messageCapacity) {
        error = "Launch path exceeds the Agent message capacity.";
        return false;
    }
    nrp_launch_status status;
    if (!session.launch(path, status, sessionTimeout, error))
        return lost(error);
    // A large document load can span the key-down and key-up RPCs.
    // Keep the original transaction alive until the guest yields again.
    if (status == NRP_LAUNCH_QUEUED || status == NRP_LAUNCH_RUNNING)
        sessionTimeout = documentTimeout;
    else if (status == NRP_LAUNCH_READY || status == NRP_LAUNCH_CLOSED)
        sessionTimeout = timeout;
    static const char *const states[] = {"closed", "ready", "queued", "running", "busy", "invalid"};
    reply["launchState"] = states[status];
    if (status == NRP_LAUNCH_QUEUED || (path.isEmpty() && status <= NRP_LAUNCH_RUNNING))
        return true;
    if (status == NRP_LAUNCH_CLOSED)
        error = "Choose Remote once on the calculator to allow remote launch.";
    else if (status == NRP_LAUNCH_INVALID)
        error = "Invalid program path. Use a .tns path such as /Apps/app.tns.";
    else if (status == NRP_LAUNCH_BUSY)
        error = "A program is already queued or running.";
    else
        error = "The Agent did not queue the program.";
    return false;
}

bool Headless::command(const QJsonObject &request, QJsonObject &reply, QString &error)
{
    const auto cmd = request.value("cmd").toString();
    if (cmd.isEmpty()) {
        error = "Expected a cmd string.";
        return false;
    }
    if (cmd == "help") {
        reply["commands"] = QJsonArray{"connect", "status", "keys", "key", "pointer", "screen",
                                       "launch", "wait", "release", "disconnect", "quit", "help"};
        reply["examples"] = QJsonArray{QJsonObject{{"cmd", "key"}, {"key", "Down"}, {"action", "tap"}, {"ms", 100}},
            QJsonObject{{"cmd", "pointer"}, {"x", 100}, {"y", 50}, {"action", "click"}},
            QJsonObject{{"cmd", "screen"}, {"waitMs", 500}}, QJsonObject{{"cmd", "wait"}, {"ms", 100}},
            QJsonObject{{"cmd", "launch"}}, QJsonObject{{"cmd", "launch"}, {"path", "/Apps/app.tns"}}};
        return true;
    }
    if (cmd == "keys") {
        QJsonArray keys;
        for (const auto &key : remoteKeys())
            keys.append(key.first);
        reply["keys"] = keys;
        return true;
    }
    if (cmd == "quit" || cmd == "disconnect")
        return close(error);
    if (cmd == "connect" && !connected) {
        failure.clear();
        if (!transport.open(NRP_SERVICE_ID, timeout, error) || !session.hello(peer, timeout, error))
            return lost(error);
        if (peer.agentBuild < NRP_REMOTE_BUILD) {
            error = "Remote control needs an nRemote II 0.4 Agent.";
            return lost(error);
        }
        connected = true;
    }
    if (cmd == "status" || cmd == "connect") {
        if (connected) {
            AgentInfo info;
            if (!session.deviceInfo(info, sessionTimeout, error))
                return lost(error);
            pointer = nrp_supports_pointer(info.agentBuild, info.osId);
            reply["device"] = agentJson(info);
            reply["pointer"] = pointer;
        } else if (!failure.isEmpty()) {
            reply["lastError"] = failure;
        }
        return true;
    }
    if (!connected) {
        error = failure.isEmpty() ? QStringLiteral("Send connect first.") : failure;
        return false;
    }
    if (cmd == "release")
        return send(NRP_INPUT_RESET, NRP_KEY_NONE, error);
    if (cmd == "screen")
        return screen(request, reply, error);
    if (cmd == "launch")
        return launch(request, reply, error);
    const int ms = request.contains("ms") ? request.value("ms").toInt(-1) : (cmd == "wait" ? -1 : 100);
    if (ms < 0) {
        error = "Expected nonnegative integer ms.";
        return false;
    }
    if (cmd == "wait")
        return wait(ms, error);
    const auto action = request.contains("action") ? request.value("action").toString()
                                                   : cmd == "key" ? QStringLiteral("tap") : QStringLiteral("move");
    if (cmd == "key") {
        auto name = request.value("key").toString();
        if (name.compare("ctrl", Qt::CaseInsensitive) == 0)
            name = "Control";
        for (const auto &[label, code] : remoteKeys()) {
            if (label.compare(name, Qt::CaseInsensitive) != 0)
                continue;
            if (action == "up")
                return send(NRP_KEY_UP, code, error);
            if (action != "tap" && action != "down") {
                error = "Key action must be tap, down or up.";
                return false;
            }
            if (held.test(code)) {
                error = "Key is already held.";
                return false;
            }
            return send(NRP_KEY_DOWN, code, error) && (action == "down"
                || (wait(ms, error) && send(NRP_KEY_UP, code, error)));
        }
        error = "Unknown key. Use keys to list names.";
        return false;
    }
    if (cmd == "pointer") {
        const int x = request.value("x").toInt(-1), y = request.value("y").toInt(-1);
        if (!pointer || x < 0 || x >= int(NRP_WIDTH) || y < 0 || y >= int(NRP_HEIGHT)) {
            error = pointer ? "Expected integer x=0..319, y=0..239." : "Pointer unavailable on this Agent or OS.";
            return false;
        }
        const quint32 point = (quint32(x) << 16) | quint32(y);
        if (action == "move" || action == "up")
            return send(action == "move" ? NRP_POINTER_MOVE : NRP_POINTER_UP, point, error);
        if (action == "down" || action == "click")
            return send(NRP_POINTER_DOWN, point, error) && (action == "down"
                || (wait(ms, error) && send(NRP_POINTER_UP, point, error)));
        error = "Pointer action must be move, click, down or up.";
        return false;
    }
    error = "Unknown command. Use help.";
    return false;
}

QJsonObject Headless::execute(const QJsonObject &request)
{
    QElapsedTimer elapsed;
    elapsed.start();
    QString error;
    QJsonObject reply;
    if (request.contains("id"))
        reply["id"] = request.value("id");
    const bool ok = command(request, reply, error);
    reply["ok"] = ok;
    reply["connected"] = connected;
    reply["elapsedMs"] = elapsed.elapsed();
    if (!ok)
        reply["message"] = error;
    return reply;
}

} // namespace

int runHeadless(ITransport &transport, std::istream &input, std::ostream &output)
{
    Headless control(transport);
    QEventLoop loop;
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &loop, [&] { control.keepAlive(); });
    timer.start(heartbeat);
    auto write = [&](const QJsonObject &reply) {
        const auto bytes = QJsonDocument(reply).toJson(QJsonDocument::Compact);
        output.write(bytes.constData(), bytes.size()) << std::endl;
    };
    write({{"event", "ready"}, {"protocol", 1}, {"connected", false}});
    // Only stdin blocks off-thread. The transport and all NI requests stay
    // serialized on the main thread, including heartbeats while an AI thinks.
    bool exitOk = true;
    std::thread reader([&] {
        std::string line;
        while (std::getline(input, line)) {
            const auto json = QJsonDocument::fromJson(QByteArray::fromRawData(line.data(), line.size()));
            const auto request = json.object();
            const bool quit = request.value("cmd") == "quit";
            QMetaObject::invokeMethod(&loop, [&] {
                if (!json.isObject())
                    write({{"ok", false}, {"message", "Expected one JSON object per line."}});
                else {
                    const auto reply = control.execute(request);
                    write(reply);
                    if (quit) {
                        exitOk = reply.value("ok").toBool();
                        loop.quit();
                    }
                }
            }, Qt::BlockingQueuedConnection);
            if (quit)
                return;
        }
        QMetaObject::invokeMethod(&loop, &QEventLoop::quit, Qt::QueuedConnection);
    });
    loop.exec();
    reader.join();
    QString error;
    if (!control.close(error)) {
        write({{"ok", false}, {"message", error}});
        return 1;
    }
    return !exitOk || input.bad() || !output ? 1 : 0;
}

} // namespace nremote
