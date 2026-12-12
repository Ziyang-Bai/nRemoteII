// SPDX-License-Identifier: GPL-3.0-only
#include "tinavnettransport.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>
#include <charconv>
#include <cstring>
#include <utility>

namespace nremote {
namespace {

constexpr qsizetype maxPacket = 1440;
constexpr qsizetype maxLine = 2048;

bool number(const QByteArray &text, quint32 &value)
{
    const auto result = std::from_chars(text.constData(), text.constData() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.constData() + text.size()
        && QByteArray::number(value) == text;
}

bool base64(const QByteArray &text, QByteArray &bytes)
{
    const auto result = QByteArray::fromBase64Encoding(text, QByteArray::AbortOnBase64DecodingErrors);
    if (!result || result.decoded.toBase64() != text)
        return false;
    bytes = result.decoded;
    return true;
}

int remaining(const QDeadlineTimer &deadline)
{
    return static_cast<int>(std::max<qint64>(0, deadline.remainingTime()));
}

}

TiNavNetTransport::TiNavNetTransport(QString tiInstallDir, QString bridgeJar)
    : m_tiInstallDir(std::move(tiInstallDir)), m_bridgeJar(std::move(bridgeJar))
{
    m_process.setProcessChannelMode(QProcess::SeparateChannels);
}

TiNavNetTransport::~TiNavNetTransport()
{
    close();
}

bool TiNavNetTransport::fail(const QString &message, QString &error)
{
    error = message;
    return false;
}

quint32 TiNavNetTransport::commandId()
{
    quint32 id;
    do {
        id = m_nextId++;
        if (m_nextId == 0)
            m_nextId = 1;
    } while (id == m_readId);
    return id;
}

bool TiNavNetTransport::open(std::uint16_t service, int timeoutMs, QString &error)
{
    QDeadlineTimer deadline(std::max(0, timeoutMs), Qt::PreciseTimer);
    stop(deadline);
    error.clear();
    m_nextId = 1;
    if (service == 0 || timeoutMs <= 0)
        return fail(QStringLiteral("NavNet open needs a service and a positive timeout."), error);
    if (!QDir::isAbsolutePath(m_tiInstallDir))
        return fail(QStringLiteral("The TI installation directory must be an absolute path."), error);
    const QDir ti(m_tiInstallDir);
    const QString java = ti.filePath(QStringLiteral("jre/bin/java.exe"));
    const QString sdk = ti.filePath(QStringLiteral("lib/navnet.jar"));
    if (!QFileInfo(java).isFile())
        return fail(QStringLiteral("TI Java runtime is missing (jre/bin/java.exe)."), error);
    if (!QFileInfo(sdk).isFile())
        return fail(QStringLiteral("TI NavNet SDK is missing (lib/navnet.jar)."), error);
    if (!QDir::isAbsolutePath(m_bridgeJar) || !QFileInfo(m_bridgeJar).isFile())
        return fail(QStringLiteral("NavNet bridge jar is missing; supply its absolute installed path."), error);

    m_controlId = 0;
    m_replyTag = "OPEN";
    m_reply = false;
    m_process.setProgram(java);
    m_process.setArguments({QStringLiteral("-Djava.rmi.server.hostname=127.0.0.1"),
        QStringLiteral("-cp"), m_bridgeJar + QDir::listSeparator() + sdk,
        QStringLiteral("nremote.navnet.Bridge"), QString::number(service),
        QString::number(std::min(timeoutMs, 60000))});
    m_process.start();
    if (!m_process.waitForStarted(remaining(deadline))) {
        fail(QStringLiteral("TI Java runtime could not start: %1").arg(m_process.errorString()), error);
        stop(deadline);
        return false;
    }
    if (!waitReply(deadline, error)) {
        if (error.isEmpty())
            error = QStringLiteral("NavNet bridge timed out while locating the existing TI server and calculator.");
        stop(deadline);
        return false;
    }
    m_open = true;
    return true;
}

void TiNavNetTransport::close()
{
    QDeadlineTimer deadline(1400, Qt::PreciseTimer);
    stop(deadline);
}

void TiNavNetTransport::stop(QDeadlineTimer &deadline)
{
    if (m_process.state() != QProcess::NotRunning) {
        const QByteArray line = "NNB1 " + QByteArray::number(commandId()) + " CLOSE\n";
        m_process.write(line);
        m_process.waitForBytesWritten(std::min(remaining(deadline), 100));
        if (!m_process.waitForFinished(std::min(remaining(deadline), 1100))) {
            m_process.kill();
            m_process.waitForFinished(std::min(remaining(deadline), 300));
        }
    }
    if (m_process.isOpen()) {
        m_process.readAllStandardOutput();
        m_process.readAllStandardError();
    }
    m_input.clear();
    m_packet.clear();
    m_replyTag.clear();
    m_controlId = 0;
    m_readId = 0;
    m_reply = false;
    m_readDone = false;
    m_open = false;
}

bool TiNavNetTransport::send(const QByteArray &line, QDeadlineTimer &deadline, QString &error)
{
    if (deadline.hasExpired()) {
        error = QStringLiteral("NavNet command timed out before it could be sent.");
        return false;
    }
    if (m_process.write(line) != line.size())
        return fail(QStringLiteral("NavNet bridge input is closed."), error);
    while (m_process.bytesToWrite() != 0) {
        if (deadline.hasExpired() || !m_process.waitForBytesWritten(remaining(deadline)))
            return fail(QStringLiteral("NavNet bridge command could not be sent before its deadline."), error);
    }
    return true;
}

bool TiNavNetTransport::parseLine(const QByteArray &line, QString &error)
{
    const auto fields = line.split(' ');
    quint32 id = 0;
    if (line.size() > maxLine || fields.size() < 3 || fields[0] != "NNB1"
        || !number(fields[1], id))
        return fail(QStringLiteral("Invalid NavNet bridge response."), error);
    const auto &tag = fields[2];
    if (tag == "ERROR") {
        QByteArray message;
        if (fields.size() != 5 || (id != 0 && id != m_controlId && id != m_readId)
            || fields[3].isEmpty() || fields[3].size() > 32
            || !std::all_of(fields[3].begin(), fields[3].end(), [](char c) { return c >= 'A' && c <= 'Z'; })
            || !base64(fields[4], message) || message.isEmpty() || message.size() > 512)
            return fail(QStringLiteral("Invalid NavNet bridge error response."), error);
        return fail(QStringLiteral("NavNet %1: %2").arg(QString::fromLatin1(fields[3]), QString::fromUtf8(message)), error);
    }
    if (id != 0 && id == m_readId) {
        if (m_readDone)
            return fail(QStringLiteral("Duplicate NavNet read response."), error);
        if (tag == "TIMEOUT" && fields.size() == 3) {
            m_readDone = true;
            return true;
        }
        quint32 count = 0;
        QByteArray bytes;
        if (tag != "DATA" || fields.size() != 5 || !number(fields[3], count)
            || count == 0 || count > maxPacket || !base64(fields[4], bytes) || bytes.size() != count)
            return fail(QStringLiteral("Invalid NavNet packet response."), error);
        m_packet = std::move(bytes);
        m_readDone = true;
        return true;
    }
    if (id != m_controlId || m_reply || tag != m_replyTag)
        return fail(QStringLiteral("Unexpected NavNet bridge response or control ID."), error);
    if (tag == "OPEN") {
        if (id != 0 || fields.size() != 6 || fields[3] != "1" || fields[4] != "1")
            return fail(QStringLiteral("NavNet bridge did not obtain exactly one node and a successful channel."), error);
        quint32 capacity = 0;
        if (!number(fields[5], capacity) || !capacity || capacity > maxPacket)
            return fail(QStringLiteral("Invalid NavNet channel capacity."), error);
        m_maxPayload = int(capacity);
    } else if (tag == "WROTE") {
        quint32 count = 0;
        if (fields.size() != 4 || !number(fields[3], count) || count != m_writeSize)
            return fail(QStringLiteral("NavNet bridge reported a partial write."), error);
    } else {
        return fail(QStringLiteral("Unknown NavNet bridge response."), error);
    }
    m_reply = true;
    return true;
}

bool TiNavNetTransport::receive(QDeadlineTimer &deadline, QString &error)
{
    for (;;) {
        const qsizetype newline = m_input.indexOf('\n');
        if (newline >= 0) {
            QByteArray line = m_input.left(newline);
            m_input.remove(0, newline + 1);
            if (line.endsWith('\r'))
                line.chop(1);
            return parseLine(line, error);
        }
        if (m_input.size() > maxLine)
            return fail(QStringLiteral("NavNet bridge response exceeds the IPC limit."), error);
        m_process.setReadChannel(QProcess::StandardError);
        while (m_process.bytesAvailable() > 0)
            m_process.read(4096);
        m_process.setReadChannel(QProcess::StandardOutput);
        if (m_process.bytesAvailable() > 0) {
            m_input += m_process.read(maxLine + 1 - m_input.size());
            continue;
        }
        if (m_process.state() == QProcess::NotRunning)
            return fail(QStringLiteral("NavNet bridge exited; check the TI runtime, bridge jar and existing TI server."), error);
        if (deadline.hasExpired())
            return false;
        m_process.waitForReadyRead(std::min(remaining(deadline), 100));
    }
}

bool TiNavNetTransport::waitReply(QDeadlineTimer &deadline, QString &error)
{
    while (!m_reply) {
        if (!receive(deadline, error))
            return false;
    }
    return true;
}

bool TiNavNetTransport::write(std::span<const std::uint8_t> packet, int timeoutMs, QString &error)
{
    error.clear();
    if (!m_open)
        return fail(QStringLiteral("NavNet transport is not open."), error);
    if (packet.empty() || packet.size() > static_cast<std::size_t>(m_maxPayload) || timeoutMs <= 0) {
        error = QStringLiteral("NavNet write needs 1 to %1 bytes and a positive timeout.").arg(m_maxPayload);
        return false;
    }
    QDeadlineTimer deadline(timeoutMs, Qt::PreciseTimer);
    m_controlId = commandId();
    m_replyTag = "WROTE";
    m_reply = false;
    m_writeSize = static_cast<qsizetype>(packet.size());
    const auto bytes = QByteArray::fromRawData(reinterpret_cast<const char *>(packet.data()), m_writeSize);
    const QByteArray line = "NNB1 " + QByteArray::number(m_controlId) + " WRITE "
        + QByteArray::number(m_writeSize) + ' ' + bytes.toBase64() + '\n';
    if (!send(line, deadline, error) || !waitReply(deadline, error)) {
        if (error.isEmpty())
            error = QStringLiteral("NavNet write timed out; the channel has been closed because delivery is uncertain.");
        stop(deadline);
        return false;
    }
    return true;
}

qint64 TiNavNetTransport::read(std::span<std::uint8_t> packet, int timeoutMs, QString &error)
{
    error.clear();
    if (!m_open) {
        fail(QStringLiteral("NavNet transport is not open."), error);
        return -1;
    }
    if (packet.empty() || timeoutMs < 0) {
        error = QStringLiteral("NavNet read needs a nonempty buffer and a nonnegative timeout.");
        return -1;
    }
    QDeadlineTimer deadline(timeoutMs, Qt::PreciseTimer);
    if (m_readId == 0 && timeoutMs != 0) {
        m_readId = commandId();
        m_readDone = false;
        const QByteArray line = "NNB1 " + QByteArray::number(m_readId) + " READ "
            + QByteArray::number(timeoutMs) + '\n';
        if (!send(line, deadline, error)) {
            stop(deadline);
            return -1;
        }
    }
    if (m_readId == 0)
        return 0;
    while (!m_readDone) {
        if (!receive(deadline, error)) {
            if (error.isEmpty())
                return 0; // Keep the outstanding RMI read and its eventual packet.
            stop(deadline);
            return -1;
        }
    }
    if (m_packet.size() > static_cast<qsizetype>(packet.size())) {
        error = QStringLiteral("NavNet packet does not fit the read buffer; packet retained.");
        return -1;
    }
    const qint64 size = m_packet.size();
    if (size > 0)
        std::memcpy(packet.data(), m_packet.constData(), static_cast<std::size_t>(size));
    m_packet.clear();
    m_readId = 0;
    m_readDone = false;
    return size;
}

}
