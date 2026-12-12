// SPDX-License-Identifier: GPL-3.0-only
#include "filesession.h"
#include "transport/usbpacket.h"

#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringDecoder>
#include <QStringTokenizer>
#include <QTemporaryFile>
#include <QtEndian>

#include <algorithm>
#include <limits>
#include <utility>

namespace nremote {
namespace {

constexpr int packetTimeoutMs = 5000;
constexpr QByteArrayView success("\xff\x00", 2);
constexpr QByteArrayView endOfList("\xff\x11", 2);

bool validPathComponent(QStringView name)
{
    return !name.isEmpty() && name != u"." && name != u".." && !name.contains(u'/')
        && !name.contains(u'\\') && !name.contains(QChar::Null);
}

bool appendPath(QByteArray &packet, const QString &path, QString &error, bool allowRoot = false)
{
    if (!path.startsWith(u'/') || !path.isValidUtf16()) {
        error = QStringLiteral("Expected an absolute calculator path beginning with /.");
        return false;
    }
    if (!allowRoot || path != u"/") {
        for (QStringView part : QStringView(path).sliced(1).tokenize(u'/')) {
            if (!validPathComponent(part)) {
                error = QStringLiteral("Invalid calculator path: %1").arg(path);
                return false;
            }
        }
    }

    // Each file-service string occupies at least nine bytes, including its terminator.
    const QByteArray bytes = path.toUtf8();
    packet.append(bytes);
    packet.append(std::max<qsizetype>(1, 9 - bytes.size()), '\0');
    return true;
}

bool parseEntry(QByteArrayView packet, FileEntry &entry)
{
    // 10 + two header bytes, padded name, size, date, directory flag, reserved byte.
    if (packet.size() < 3 + 9 + 10 || packet[0] != '\x10')
        return false;
    const auto field = packet.sliced(3, packet.size() - 13);
    const auto length = field.indexOf('\0');
    if (length <= 0 || field.size() != std::max<qsizetype>(9, length + 1)
        || !std::ranges::all_of(field.sliced(length), [](char c) { return c == 0; }))
        return false;
    const auto metadata = packet.last(10);
    if (metadata[8] != 0 && metadata[8] != 1)
        return false;
    QStringDecoder decoder(QStringDecoder::Utf8,
                           QStringDecoder::Flag::Stateless | QStringDecoder::Flag::ConvertInitialBom);
    entry.name = decoder(field.first(length));
    if (decoder.hasError() || !validPathComponent(entry.name))
        return false;
    entry.size = qFromBigEndian<quint32>(metadata.data());
    entry.directory = metadata[8] != 0;
    return true;
}

} // namespace

// The browser can list names that it cannot safely offer for editing.
bool validDocumentName(QStringView name)
{
    if (!validPathComponent(name) || name.front().isSpace() || name.back().isSpace())
        return false;
    return std::ranges::none_of(name, [](QChar c) {
        return c == u':' || c.category() == QChar::Other_Control;
    });
}

bool FileSession::send(QByteArrayView packet, QString &error)
{
    if (packet.size() > transport_.maxPayload()) {
        error = QStringLiteral("Calculator path exceeds the %1-byte file service packet limit.")
                    .arg(transport_.maxPayload());
        return false;
    }
    const auto *bytes = reinterpret_cast<const std::uint8_t *>(packet.data());
    return transport_.write({bytes, static_cast<std::size_t>(packet.size())}, packetTimeoutMs, error);
}

bool FileSession::receive(QByteArray &packet, QString &error, bool allowEnd)
{
    packet.resizeForOverwrite(usb::MaxPayload);
    auto *bytes = reinterpret_cast<std::uint8_t *>(packet.data());
    const auto n = transport_.read({bytes, static_cast<std::size_t>(packet.size())}, packetTimeoutMs, error);
    if (n == 0)
        error = QStringLiteral("Calculator file service timed out.");
    if (n <= 0)
        return false;
    packet.resize(n);
    if (packet[0] != '\xff' || packet == success || (allowEnd && packet == endOfList))
        return true;
    if (n != 2) {
        error = QStringLiteral("Malformed calculator file service status.");
        return false;
    }
    switch (packet[1]) {
    case 0x0a: error = QStringLiteral("Calculator directory not found (FF0A)."); break;
    case 0x0f: error = QStringLiteral("Invalid calculator directory name (FF0F)."); break;
    case 0x10: error = QStringLiteral("Cannot list calculator directory (FF10)."); break;
    case 0x14: error = QStringLiteral("Invalid calculator file name (FF14)."); break;
    case 0x15: error = QStringLiteral("Calculator requires a file extension (FF15)."); break;
    default:
        error = QStringLiteral("Calculator file service returned %1.")
                    .arg(QString::fromLatin1(packet.toHex().toUpper()));
    }
    return false;
}

bool FileSession::status(QString &error, bool allowEnd)
{
    QByteArray packet;
    if (!receive(packet, error, allowEnd))
        return false;
    if (packet == success || (allowEnd && packet == endOfList))
        return true;
    error = QStringLiteral("Expected a calculator file service status.");
    return false;
}

bool FileSession::list(const QString &directory, QList<FileEntry> &entries, QString &error)
{
    QByteArray packet("\x0d");
    if (!appendPath(packet, directory, error, true) || !send(packet, error)
        || !receive(packet, error, true))
        return false;
    if (packet != success && packet != endOfList) {
        error = QStringLiteral("Invalid calculator directory listing reply.");
        return false;
    }
    QList<FileEntry> result;
    QDeadlineTimer deadline(60000);
    while (packet != endOfList) {
        if (deadline.hasExpired()) {
            error = QStringLiteral("Calculator directory listing timed out.");
            return false;
        }
        if (!send("\x0e", error) || !receive(packet, error, true))
            return false;
        if (packet == endOfList)
            break;
        FileEntry entry;
        if (!parseEntry(packet, entry)) {
            error = QStringLiteral("Invalid calculator directory entry.");
            return false;
        }
        result.append(std::move(entry));
    }
    // Finish the enumeration before reusing this channel. Some versions repeat FF11 here.
    if (!send("\x0f", error) || !status(error, true))
        return false;
    entries.swap(result);
    return true;
}

bool FileSession::checkDestination(const QString &path, QString &error)
{
    // PUT and MOVE have no create-only flag. Never rely on a cached directory listing.
    const auto slash = path.lastIndexOf(u'/');
    QList<FileEntry> entries;
    if (!list(path.left(std::max<qsizetype>(1, slash)), entries, error))
        return false;
    const auto name = QStringView(path).sliced(slash + 1);
    for (const auto &entry : std::as_const(entries)) {
        if (name.compare(entry.name, Qt::CaseInsensitive) == 0) {
            error = QStringLiteral("Calculator destination already exists: %1").arg(path);
            return false;
        }
    }
    return true;
}

bool FileSession::report(qint64 done, qint64 total, QString &error)
{
    if (!progress || progress(done, total))
        return true;
    error = QStringLiteral("File transfer cancelled.");
    return false;
}

bool FileSession::upload(const QString &local, const QString &remote, QString &error)
{
    QByteArray packet("\x03\x01");
    if (!appendPath(packet, remote, error))
        return false;
    QFile file(local);
    if (!file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("Cannot open %1: %2").arg(local, file.errorString());
        return false;
    }
    const auto size = file.size();
    if (file.isSequential() || size < 0 || size > std::numeric_limits<quint32>::max()) {
        error = QStringLiteral("Upload requires a local file with a 32-bit byte count: %1").arg(local);
        return false;
    }
    const auto offset = packet.size();
    packet.resizeForOverwrite(offset + 4);
    qToBigEndian(static_cast<quint32>(size), packet.data() + offset);
    if (!checkDestination(remote, error) || !report(0, size, error)
        || !send(packet, error) || !receive(packet, error))
        return false;
    if (packet != "\x04") {
        error = QStringLiteral("Expected a calculator upload ready reply.");
        return false;
    }
    packet.resizeForOverwrite(transport_.maxPayload());
    packet[0] = '\x05';
    qint64 done = 0;
    while (done < size) {
        const auto count = std::min<qint64>(size - done, packet.size() - 1);
        if (file.read(packet.data() + 1, count) != count) {
            error = QStringLiteral("Cannot read %1 at byte %2: %3")
                        .arg(local, QString::number(done), file.errorString());
            return false;
        }
        if (!send(QByteArrayView(packet).first(count + 1), error))
            return false;
        done += count;
        if (!report(done, size, error))
            return false;
    }
    return status(error);
}

bool FileSession::download(const QString &remote, const QString &local, QString &error)
{
    QByteArray packet("\x07\x01");
    if (!appendPath(packet, remote, error))
        return false;
    const QFileInfo destination(local);
    if (local.isEmpty() || destination.fileName().isEmpty()) {
        error = QStringLiteral("Expected a local file name.");
        return false;
    }
    if (destination.exists() || destination.isSymLink()) {
        error = QStringLiteral("Local destination already exists: %1").arg(local);
        return false;
    }
    QTemporaryFile file(destination.absoluteDir().filePath(QStringLiteral(".nremote-XXXXXX")));
    if (!file.open()) {
        error = QStringLiteral("Cannot create a temporary file for %1: %2").arg(local, file.errorString());
        return false;
    }
    if (!send(packet, error) || !receive(packet, error))
        return false;
    if (packet.size() != 15 || !packet.startsWith("\x03\x01")
        || !std::ranges::all_of(QByteArrayView(packet).sliced(2, 9), [](char c) { return c == 0; })) {
        error = QStringLiteral("Invalid calculator download header.");
        return false;
    }
    const qint64 size = qFromBigEndian<quint32>(packet.constData() + 11);
    if (!report(0, size, error) || !send("\x04", error))
        return false;
    qint64 done = 0;
    while (done < size) {
        if (!receive(packet, error))
            return false;
        const auto count = packet.size() - 1;
        if (packet[0] != '\x05' || !count || count > size - done) {
            error = QStringLiteral("Invalid calculator file data at byte %1 of %2.").arg(done).arg(size);
            return false;
        }
        if (file.write(packet.constData() + 1, count) != count) {
            error = QStringLiteral("Cannot write %1: %2").arg(local, file.errorString());
            return false;
        }
        done += count;
        if (!report(done, size, error))
            return false;
    }
    if (!file.flush()) {
        error = QStringLiteral("Cannot flush %1: %2").arg(local, file.errorString());
        return false;
    }
    if (!send(success, error))
        return false;
    // Unlike QSaveFile::commit(), this never replaces a destination created during the transfer.
    if (!file.rename(destination.absoluteFilePath())) {
        error = QStringLiteral("Cannot save %1: %2").arg(local, file.errorString());
        return false;
    }
    file.setAutoRemove(false);
    return true;
}

bool FileSession::mkdir(const QString &remote, QString &error)
{
    QByteArray packet("\x0a\x03");
    return appendPath(packet, remote, error) && checkDestination(remote, error)
        && send(packet, error) && status(error);
}

bool FileSession::rename(const QString &from, const QString &to, QString &error)
{
    QByteArray packet("\x21\x01");
    return appendPath(packet, from, error) && appendPath(packet, to, error)
        && checkDestination(to, error) && send(packet, error) && status(error);
}

bool FileSession::remove(const QString &remote, bool directory, QString &error)
{
    QByteArray packet(directory ? "\x0b\x03" : "\x09\x01");
    if (!appendPath(packet, remote, error))
        return false;
    if (directory) {
        QList<FileEntry> entries;
        if (!list(remote, entries, error))
            return false;
        if (!entries.isEmpty()) {
            error = QStringLiteral("Calculator directory is not empty: %1").arg(remote);
            return false;
        }
    }
    return send(packet, error) && status(error);
}

} // namespace nremote
