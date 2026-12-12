// SPDX-License-Identifier: GPL-3.0-only
#include "nativeusbtransport.h"
#include "usbdiscovery.h"
#include "usbpacket.h"

#include <QDateTime>
#include <QDeadlineTimer>
#include <QLoggingCategory>
#include <QQueue>
#include <QTimeZone>
#include <QtEndian>

#include <algorithm>
#include <cstring>
#include <thread>
#include <utility>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winusb.h>
#endif

namespace nremote {

#ifdef Q_OS_WIN
namespace {
Q_LOGGING_CATEGORY(lcNativeUsb, "nremote.usb", QtWarningMsg)

QString ioError(const QString &operation, DWORD code)
{
    return QStringLiteral("%1: %2").arg(operation, windowsError(code));
}

struct NativeFile {
    HANDLE handle = INVALID_HANDLE_VALUE;
    WINUSB_INTERFACE_HANDLE usb = nullptr;
    ~NativeFile()
    {
        if (usb)
            WinUsb_Free(usb);
        if (handle != INVALID_HANDLE_VALUE)
            CloseHandle(handle);
    }
};

struct UsbRequest {
    std::shared_ptr<NativeFile> file;
    OVERLAPPED overlapped{};
    QByteArray data;
    ~UsbRequest() { if (overlapped.hEvent) CloseHandle(overlapped.hEvent); }
};

void retire(std::shared_ptr<UsbRequest> request)
{
    if (request && WaitForSingleObject(request->overlapped.hEvent, 0) != WAIT_OBJECT_0) {
        // A late driver completion still owns the OVERLAPPED, buffer and WinUSB handle.
        std::thread([request = std::move(request)] {
            WaitForSingleObject(request->overlapped.hEvent, INFINITE);
        }).detach();
    }
}

}
#endif

struct NativeUsbTransport::Impl {
    explicit Impl(QString path) : path(std::move(path)) {}
    QString path;
    quint16 service = 0;
    // NI's base addressing format defines a 254-byte payload capacity.
    quint16 maxPayload = 254;
    bool failed = false;
    bool sentApplication = false;
    bool assigned = false;
    usb::NnseLink link;
    usb::NnseDecoder decoder;
    usb::NavStream stream;
    QQueue<QByteArray> incoming;
    qsizetype queuedBytes = 0;
#ifdef Q_OS_WIN
    std::shared_ptr<NativeFile> file;
    std::shared_ptr<UsbRequest> pendingRead;
    UCHAR inPipe = 0;
    UCHAR outPipe = 0;
    USHORT inPacketSize = 0;
    USHORT outPacketSize = 0;

    bool usable(QString &error) const
    {
        if (!file || failed) {
            error = failed ? QStringLiteral("Native USB session failed; close and reopen it")
                           : QStringLiteral("Native USB transport is closed");
            return false;
        }
        return true;
    }

    int transfer(bool reading, QByteArray &data, QDeadlineTimer &deadline, QString &error)
    {
        auto request = reading ? std::move(pendingRead) : std::shared_ptr<UsbRequest>{};
        bool completed = false;
        if (!request) {
            if (deadline.hasExpired())
                return 0;
            request = std::make_shared<UsbRequest>();
            request->file = file;
            request->data = reading ? QByteArray(inPacketSize, '\0') : data;
            request->overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            if (!request->overlapped.hEvent) {
                error = ioError(QStringLiteral("CreateEvent"), GetLastError());
                return -1;
            }
            const BOOL done = reading
                ? WinUsb_ReadPipe(file->usb, inPipe, reinterpret_cast<PUCHAR>(request->data.data()),
                    ULONG(request->data.size()), nullptr, &request->overlapped)
                : WinUsb_WritePipe(file->usb, outPipe, reinterpret_cast<PUCHAR>(request->data.data()),
                    ULONG(request->data.size()), nullptr, &request->overlapped);
            completed = done != FALSE;
            if (!done) {
                const DWORD code = GetLastError();
                if (code != ERROR_IO_PENDING) {
                    error = ioError(reading ? QStringLiteral("WinUsb_ReadPipe") : QStringLiteral("WinUsb_WritePipe"), code);
                    return -1;
                }
            }
        }
        if (!completed) {
            const DWORD wait = WaitForSingleObject(request->overlapped.hEvent,
                DWORD(std::max<qint64>(0, deadline.remainingTime())));
            if (wait != WAIT_OBJECT_0) {
                const DWORD code = wait == WAIT_TIMEOUT ? ERROR_TIMEOUT : GetLastError();
                if (reading && wait == WAIT_TIMEOUT) {
                    pendingRead = std::move(request);
                    return 0;
                }
                CancelIoEx(file->handle, &request->overlapped);
                retire(std::move(request));
                if (wait == WAIT_TIMEOUT)
                    return 0;
                error = ioError(QStringLiteral("USB completion wait"), code);
                return -1;
            }
        }
        ULONG bytes = 0;
        if (!WinUsb_GetOverlappedResult(file->usb, &request->overlapped, &bytes, FALSE)) {
            const DWORD code = GetLastError();
            error = ioError(QStringLiteral("USB transfer completion"), code);
            return -1;
        }
        if (!reading && bytes != ULONG(request->data.size())) {
            error = QStringLiteral("Short native USB write; session cannot be resumed safely");
            return -1;
        }
        data = std::move(request->data);
        data.resize(bytes);
        return 1;
    }

    bool send(const usb::NnsePacket &packet, QDeadlineTimer &deadline, QString &error)
    {
        QByteArray bytes = usb::encodeNnse(packet);
        if (bytes.isEmpty()) {
            error = QStringLiteral("NNSE send exceeds packet capacity");
            return false;
        }
        // NNSE adds one transport byte at each 64-byte message boundary.
        if (bytes.size() % 64 == 0)
            bytes.append('\0');
        qCDebug(lcNativeUsb).noquote()
            << QStringLiteral("NNSE TX service=%1 sequence=%2 flags=%3 bytes=%4")
                   .arg(packet.service, 2, 16, QLatin1Char('0'))
                   .arg(packet.sequence).arg(packet.flags, 2, 16, QLatin1Char('0')).arg(packet.payload.size());
        const int result = transfer(false, bytes, deadline, error);
        if (result == 0)
            error = QStringLiteral("Native USB write timed out; packet delivery is unknown");
        return result == 1;
    }

    bool streamReceived(QByteArrayView bytes, QString &error)
    {
        usb::NavPacket packet;
        if (!usb::decodeNavNet(bytes, packet, error))
            return false;
        qCDebug(lcNativeUsb).noquote()
            << QStringLiteral("NI RX %1:%2 -> %3:%4 sequence=%5 bytes=%6")
                   .arg(packet.source, 4, 16, QLatin1Char('0'))
                   .arg(packet.sourceService, 4, 16, QLatin1Char('0'))
                   .arg(packet.destination, 4, 16, QLatin1Char('0'))
                   .arg(packet.destinationService, 4, 16, QLatin1Char('0'))
                   .arg(packet.sequence).arg(packet.payload.size());
        if (packet.sourceService == 0x4003 && packet.destinationService == 0x4003) {
            if (packet.payload.size() < 2) {
                error = QStringLiteral("Invalid NavNet address request");
                return false;
            }
            if (sentApplication) {
                error = QStringLiteral("Calculator reset the native USB address during an active session");
                return false;
            }
            const quint16 peerMax = qFromBigEndian<quint16>(packet.payload.constData());
            if (!peerMax) {
                error = QStringLiteral("NavNet address request has a zero payload limit");
                return false;
            }
            maxPayload = std::min<quint16>(peerMax, quint16(usb::MaxPayload));
            assigned = false;
            stream.reset();
            return true;
        }
        const bool acknowledgment = packet.sourceService <= 0x00ff;
        if (!sentApplication && !acknowledgment)
            return true;
        const int kind = stream.receive(packet, service, error);
        if (kind != 1)
            return kind >= 0;
        // The CX II file service sends extended replies even on a 254-byte
        // transmit channel. decodeNavNet already enforces the receive limit.
        if (incoming.size() >= 64 || queuedBytes + packet.payload.size() > 65536) {
            error = QStringLiteral("Native USB incoming packet queue limit exceeded");
            return false;
        }
        queuedBytes += packet.payload.size();
        incoming.enqueue(std::move(packet.payload));
        return true;
    }

    int receive(QDeadlineTimer &deadline, const usb::NnsePacket *sent, bool &acked, QString &error)
    {
        usb::NnsePacket packet;
        for (;;) {
            const int result = decoder.next(packet, error);
            if (result < 0)
                return -1;
            if (result > 0)
                break;
            QByteArray bytes;
            const int read = transfer(true, bytes, deadline, error);
            if (read < 0)
                return -1;
            if (read == 0)
                return 0;
            if (bytes.isEmpty()) {
                if (deadline.hasExpired())
                    return 0;
                continue;
            }
            if (!decoder.append(bytes, error))
                return -1;
        }
        qCDebug(lcNativeUsb).noquote()
            << QStringLiteral("NNSE RX source=%1 destination=%2 service=%3 flags=%4 sequence=%5 bytes=%6 command=%7")
                   .arg(packet.source, 2, 16, QLatin1Char('0'))
                   .arg(packet.destination, 2, 16, QLatin1Char('0'))
                   .arg(packet.service, 2, 16, QLatin1Char('0'))
                   .arg(packet.flags, 2, 16, QLatin1Char('0'))
                   .arg(packet.sequence).arg(packet.payload.size())
                   .arg(packet.payload.isEmpty() ? -1 : int(quint8(packet.payload[0])));
        if (!usb::isForHost(packet))
            return 1;
        if (packet.service & 0x80) {
            if (sent && usb::matchesAck(*sent, packet))
                acked = true;
            return 1;
        }
        if ((packet.flags & 1) && !send(usb::acknowledge(packet), deadline, error))
            return -1;
        usb::NnsePacket reply;
        usb::NnseClock clock;
        if (packet.service == 2 && packet.payload.size() == 1 && packet.payload[0] == '\0') {
            const QDateTime now = QDateTime::currentDateTime();
            clock.unixSeconds = quint32(now.toSecsSinceEpoch());
            clock.standardSecondsWest = -now.timeZone().standardTimeOffset(now);
            clock.daylightSaving = now.isDaylightTime() ? 1u : 0u;
        }
        const int control = link.receive(packet, clock, reply, error);
        if (control < 0)
            return -1;
        const bool readdress = packet.service == 1 && !packet.payload.isEmpty()
            && quint8(packet.payload[0]) < 0x80;
        const bool reset = packet.service == 8 && packet.payload.size() == 1 && packet.payload[0] == '\x02';
        if (sentApplication && (readdress || reset || !link.ready())) {
            error = QStringLiteral("Calculator reset the native USB link during an active session");
            return -1;
        }
        if (readdress || reset) {
            assigned = false;
            maxPayload = 254;
            stream.reset();
        }
        if (control == 1 && !send(reply, deadline, error))
            return -1;
        if (packet.service == 4) {
            if (control == 2 && !streamReceived(packet.payload, error))
                return -1;
            return 1;
        }
        if (packet.service == 1 || packet.service == 2 || packet.service == 8)
            return 1;
        error = QStringLiteral("Unsupported incoming NNSE service %1").arg(packet.service);
        return -1;
    }

    bool sendStream(usb::NavPacket &inner, QDeadlineTimer &deadline, QString &error)
    {
        // NI address control does not consume the first application sequence.
        inner.sequence = inner.sourceService == 0x4003 ? 1 : stream.nextSequence();
        QByteArray bytes = usb::encodeNavNet(inner);
        if (bytes.isEmpty()) {
            error = QStringLiteral("NavNet send exceeds packet capacity");
            return false;
        }
        usb::NnsePacket packet = link.packet(4, std::move(bytes), 1);
        for (;;) {
            if (!send(packet, deadline, error))
                return false;
            QDeadlineTimer acknowledgmentDeadline(std::min<qint64>(
                1200, std::max<qint64>(0, deadline.remainingTime())));
            bool acked = false;
            while (!acked) {
                const int result = receive(acknowledgmentDeadline, &packet, acked, error);
                if (result < 0)
                    return false;
                if (result == 0)
                    break;
            }
            if (acked)
                return true;
            if (deadline.hasExpired()) {
                error = QStringLiteral("Timed out waiting for NNSE acknowledgment (service %1, sequence %2)")
                            .arg(packet.service).arg(packet.sequence);
                return false;
            }
            packet.flags |= 0x08;
        }
    }

    bool prepare(QDeadlineTimer &deadline, QString &error)
    {
        while (!assigned) {
            bool unused = false;
            while (!link.ready()) {
                const int result = receive(deadline, nullptr, unused, error);
                if (result < 0)
                    return false;
                if (result == 0) {
                    error = QStringLiteral("Native USB bootstrap timed out waiting for address, stream and clock negotiation");
                    return false;
                }
            }
            usb::NavPacket address = usb::addressAssignment(maxPayload);
            stream.reset();
            // A new request received during the ACK wait invalidates this assignment.
            assigned = true;
            if (!sendStream(address, deadline, error))
                return false;
        }
        return true;
    }
#endif
};

NativeUsbTransport::NativeUsbTransport(QString interfacePath)
    : d(std::make_unique<Impl>(std::move(interfacePath)))
{
}

NativeUsbTransport::~NativeUsbTransport()
{
    close();
}

bool NativeUsbTransport::open(std::uint16_t service, int timeoutMs, QString &error)
{
    close();
    error.clear();
    if (timeoutMs <= 0 || service == 0) {
        error = QStringLiteral("Native USB open needs a nonzero service and positive timeout");
        return false;
    }
#ifdef Q_OS_WIN
    QDeadlineTimer deadline(timeoutMs);
    auto file = std::make_shared<NativeFile>();
    file->handle = CreateFileW(reinterpret_cast<LPCWSTR>(d->path.utf16()), GENERIC_READ | GENERIC_WRITE,
        0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    if (file->handle == INVALID_HANDLE_VALUE) {
        const DWORD code = GetLastError();
        error = ioError(QStringLiteral("Exclusive calculator interface open"), code);
        if (code == ERROR_SHARING_VIOLATION || code == ERROR_ACCESS_DENIED)
            error += QStringLiteral("; interface may be in use or access denied; owning process is not identified");
        return false;
    }
    if (!WinUsb_Initialize(file->handle, &file->usb)) {
        error = ioError(QStringLiteral("WinUsb_Initialize (installed WINUSB binding required)"), GetLastError());
        return false;
    }
    UCHAR active = 0;
    if (!WinUsb_GetCurrentAlternateSetting(file->usb, &active)) {
        error = ioError(QStringLiteral("Query active USB alternate setting"), GetLastError());
        return false;
    }
    USB_INTERFACE_DESCRIPTOR iface{};
    unsigned alternate = 0;
    for (; alternate < 256; ++alternate) {
        if (!WinUsb_QueryInterfaceSettings(file->usb, UCHAR(alternate), &iface)) {
            error = ioError(QStringLiteral("Query USB interface descriptor"), GetLastError());
            return false;
        }
        if (iface.bAlternateSetting == active)
            break;
        if (deadline.hasExpired())
            break;
    }
    if (alternate == 256 || iface.bAlternateSetting != active) {
        error = QStringLiteral("Active USB alternate setting has no matching descriptor");
        return false;
    }
    UCHAR in = 0, out = 0;
    USHORT packetSize = 0, outPacketSize = 0;
    for (UCHAR index = 0; index < iface.bNumEndpoints; ++index) {
        WINUSB_PIPE_INFORMATION pipe{};
        if (!WinUsb_QueryPipe(file->usb, UCHAR(alternate), index, &pipe)) {
            error = ioError(QStringLiteral("WinUsb_QueryPipe"), GetLastError());
            return false;
        }
        if (pipe.PipeType != UsbdPipeTypeBulk)
            continue;
        if (pipe.PipeId & 0x80) {
            if (in) {
                error = QStringLiteral("Active USB interface has ambiguous bulk IN endpoints");
                return false;
            }
            in = pipe.PipeId;
            packetSize = pipe.MaximumPacketSize;
        } else {
            if (out) {
                error = QStringLiteral("Active USB interface has ambiguous bulk OUT endpoints");
                return false;
            }
            out = pipe.PipeId;
            outPacketSize = pipe.MaximumPacketSize;
        }
    }
    if (!in || !out || !packetSize || !outPacketSize
        || packetSize > usb::MaxNnseSize || outPacketSize > usb::MaxNnseSize) {
        error = QStringLiteral("Active USB interface lacks supported bulk IN/OUT descriptors");
        return false;
    }
    if (deadline.hasExpired()) {
        error = QStringLiteral("Native USB open timed out");
        return false;
    }
    BOOL terminate = TRUE;
    if (!WinUsb_SetPipePolicy(file->usb, out, SHORT_PACKET_TERMINATE, sizeof(terminate), &terminate)) {
        error = ioError(QStringLiteral("Set bulk OUT short-packet policy"), GetLastError());
        return false;
    }
    d->file = std::move(file);
    d->inPipe = in;
    d->outPipe = out;
    d->inPacketSize = packetSize;
    d->outPacketSize = outPacketSize;
    d->service = service;
    d->failed = false;
    if (!d->send(d->link.forceRelease(), deadline, error) || !d->prepare(deadline, error)) {
        close();
        return false;
    }
    return true;
#else
    Q_UNUSED(service);
    error = QStringLiteral("Native WinUSB transport is available only on Windows");
    return false;
#endif
}

void NativeUsbTransport::close()
{
#ifdef Q_OS_WIN
    if (d->file) {
        if (d->sentApplication && !d->failed && !d->stream.isClosed()) {
            usb::NavPacket disconnect;
            disconnect.sourceService = 0x40de;
            disconnect.destinationService = d->service;
            disconnect.payload = QByteArray::fromHex("8000");
            QDeadlineTimer deadline(100);
            QString ignored;
            d->sendStream(disconnect, deadline, ignored);
        }
        if (d->pendingRead) {
            CancelIoEx(d->file->handle, &d->pendingRead->overlapped);
            retire(std::move(d->pendingRead));
        }
        if (d->file->usb && d->outPipe) {
            // Match the TI connector's three unacknowledged releases after stopping IN.
            QDeadlineTimer deadline(100);
            QString error;
            for (int i = 0; i < 3; ++i) {
                const auto release = d->link.packet(1, QByteArray(1, '\x01'));
                if (!d->send(release, deadline, error)) {
                    qCWarning(lcNativeUsb).noquote() << error;
                    break;
                }
            }
        }
        d->file.reset();
    }
    d->inPipe = 0;
    d->outPipe = 0;
    d->inPacketSize = 0;
    d->outPacketSize = 0;
#endif
    d->link.reset();
    d->decoder.clear();
    d->stream.reset();
    d->incoming.clear();
    d->queuedBytes = 0;
    d->service = 0;
    d->maxPayload = 254;
    d->failed = false;
    d->sentApplication = false;
    d->assigned = false;
}

int NativeUsbTransport::maxPayload() const
{
    return d->maxPayload;
}

bool NativeUsbTransport::write(std::span<const std::uint8_t> packet, int timeoutMs, QString &error)
{
    error.clear();
#ifdef Q_OS_WIN
    if (!d->usable(error))
        return false;
    if (d->stream.isClosed()) {
        error = QStringLiteral("Calculator closed the native USB service channel");
        return false;
    }
    if (!d->assigned || !d->link.ready()) {
        error = QStringLiteral("Native USB link was reset; close and reopen it");
        d->failed = true;
        return false;
    }
    if (packet.empty() || packet.size() > std::size_t(d->maxPayload) || timeoutMs <= 0) {
        error = QStringLiteral("Native service packet must contain 1..%1 bytes and have a positive timeout")
            .arg(d->maxPayload);
        return false;
    }
    QDeadlineTimer deadline(timeoutMs);
    usb::NavPacket inner;
    inner.destinationService = d->service;
    inner.payload = QByteArray(reinterpret_cast<const char *>(packet.data()), qsizetype(packet.size()));
    // A response can arrive before the enclosing NNSE acknowledgment.
    d->sentApplication = true;
    if (!d->sendStream(inner, deadline, error)) {
        d->failed = true;
        return false;
    }
    return true;
#else
    Q_UNUSED(packet);
    Q_UNUSED(timeoutMs);
    error = QStringLiteral("Native WinUSB transport is available only on Windows");
    return false;
#endif
}

qint64 NativeUsbTransport::read(std::span<std::uint8_t> packet, int timeoutMs, QString &error)
{
    error.clear();
#ifdef Q_OS_WIN
    if (!d->usable(error))
        return -1;
    if (timeoutMs <= 0 && d->incoming.isEmpty() && !d->stream.isClosed())
        return 0;
    QDeadlineTimer deadline(std::max(0, timeoutMs));
    bool unused = false;
    while (d->incoming.isEmpty()) {
        if (d->stream.isClosed()) {
            error = QStringLiteral("Calculator closed the native USB service channel");
            return -1;
        }
        const int result = d->receive(deadline, nullptr, unused, error);
        if (result < 0) {
            d->failed = true;
            return -1;
        }
        if (result == 0)
            return 0;
    }
    const QByteArray &bytes = d->incoming.head();
    if (std::size_t(bytes.size()) > packet.size()) {
        error = QStringLiteral("Read buffer holds %1 bytes; service packet needs %2 (packet retained)")
            .arg(packet.size()).arg(bytes.size());
        return -1;
    }
    std::memcpy(packet.data(), bytes.constData(), std::size_t(bytes.size()));
    const qint64 count = bytes.size();
    d->queuedBytes -= bytes.size();
    d->incoming.dequeue();
    return count;
#else
    Q_UNUSED(packet);
    Q_UNUSED(timeoutMs);
    error = QStringLiteral("Native WinUSB transport is available only on Windows");
    return -1;
#endif
}

}
