// SPDX-License-Identifier: GPL-3.0-only
#include "usbdiscovery.h"

#include <QDeadlineTimer>
#include <QStringList>
#include <QtEndian>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <initguid.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <devpkey.h>
#include <usbiodef.h>
#include <usb.h>
#include <usbioctl.h>
#include <objbase.h>

QString nremote::windowsError(quint32 code)
{
    wchar_t *text = nullptr;
    const DWORD size = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM
        | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0, reinterpret_cast<wchar_t *>(&text), 0, nullptr);
    const QString result = size ? QString::fromWCharArray(text, int(size)).trimmed() : QStringLiteral("Windows error");
    LocalFree(text);
    return QStringLiteral("%1 (%2)").arg(result).arg(code);
}

namespace {

struct DeviceSet {
    HDEVINFO value;
    ~DeviceSet() { if (value != INVALID_HANDLE_VALUE) SetupDiDestroyDeviceInfoList(value); }
};

QString property(HDEVINFO set, SP_DEVINFO_DATA &device, DWORD key)
{
    DWORD type = 0, size = 0;
    SetupDiGetDeviceRegistryPropertyW(set, &device, key, &type, nullptr, 0, &size);
    if (!size || size > 65536)
        return {};
    QByteArray data(qsizetype(size) + sizeof(wchar_t) * 2, '\0');
    if (!SetupDiGetDeviceRegistryPropertyW(set, &device, key, &type,
            reinterpret_cast<BYTE *>(data.data()), size, nullptr))
        return {};
    // Hardware IDs can be REG_MULTI_SZ; preserve all entries for identity matching.
    const auto *text = reinterpret_cast<const wchar_t *>(data.constData());
    if (type != REG_MULTI_SZ)
        return QString::fromWCharArray(text);
    QString value = QString::fromWCharArray(text, int(size / sizeof(wchar_t)));
    value.replace(QChar('\0'), QChar(';'));
    return value;
}

QString instanceId(HDEVINFO set, SP_DEVINFO_DATA &device)
{
    DWORD size = 0;
    SetupDiGetDeviceInstanceIdW(set, &device, nullptr, 0, &size);
    if (!size || size > 32768)
        return {};
    std::wstring text(size, L'\0');
    if (!SetupDiGetDeviceInstanceIdW(set, &device, text.data(), size, nullptr))
        return {};
    return QString::fromWCharArray(text.c_str());
}

QString interfacePath(HDEVINFO set, SP_DEVICE_INTERFACE_DATA &iface, SP_DEVINFO_DATA &device)
{
    DWORD size = 0;
    SetupDiGetDeviceInterfaceDetailW(set, &iface, nullptr, 0, &size, nullptr);
    if (!size || size > 65536)
        return {};
    QByteArray data(size, '\0');
    auto *detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W *>(data.data());
    detail->cbSize = sizeof(*detail);
    device.cbSize = sizeof(device);
    if (!SetupDiGetDeviceInterfaceDetailW(set, &iface, detail, size, nullptr, &device))
        return {};
    return QString::fromWCharArray(detail->DevicePath);
}

QStringList installedGuids(HDEVINFO set, SP_DEVINFO_DATA &device)
{
    HKEY key = SetupDiOpenDevRegKey(set, &device, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
    if (key == INVALID_HANDLE_VALUE)
        return {};
    QStringList result;
    for (const wchar_t *name : {L"DeviceInterfaceGUIDs", L"DeviceInterfaceGUID"}) {
        DWORD type = 0, size = 0;
        if (RegQueryValueExW(key, name, nullptr, &type, nullptr, &size) != ERROR_SUCCESS
            || (type != REG_MULTI_SZ && type != REG_SZ) || !size || size > 65536)
            continue;
        QByteArray data(qsizetype(size) + sizeof(wchar_t) * 2, '\0');
        if (RegQueryValueExW(key, name, nullptr, &type,
                reinterpret_cast<BYTE *>(data.data()), &size) != ERROR_SUCCESS)
            continue;
        const QString values = QString::fromWCharArray(reinterpret_cast<const wchar_t *>(data.constData()),
            int(size / sizeof(wchar_t)));
        result.append(values.split(QChar('\0'), Qt::SkipEmptyParts));
    }
    RegCloseKey(key);
    result.removeDuplicates();
    return result;
}

struct Hub {
    DEVINST devinst;
    QString path;
};

QList<Hub> hubs()
{
    QList<Hub> result;
    DeviceSet set{SetupDiGetClassDevsW(&GUID_DEVINTERFACE_USB_HUB, nullptr, nullptr,
        DIGCF_PRESENT | DIGCF_DEVICEINTERFACE)};
    if (set.value == INVALID_HANDLE_VALUE)
        return result;
    for (DWORD i = 0; ; ++i) {
        SP_DEVICE_INTERFACE_DATA iface{};
        iface.cbSize = sizeof(iface);
        if (!SetupDiEnumDeviceInterfaces(set.value, nullptr, &GUID_DEVINTERFACE_USB_HUB, i, &iface))
            break;
        SP_DEVINFO_DATA device{};
        const QString path = interfacePath(set.value, iface, device);
        if (!path.isEmpty())
            result.append({device.DevInst, path});
    }
    return result;
}

struct HubFile {
    HANDLE value = INVALID_HANDLE_VALUE;
    ~HubFile() { if (value != INVALID_HANDLE_VALUE) CloseHandle(value); }
};

struct HubRequest {
    std::shared_ptr<HubFile> file;
    OVERLAPPED overlapped{};
    QByteArray data;
    ~HubRequest() { if (overlapped.hEvent) CloseHandle(overlapped.hEvent); }
};

bool hubIo(const std::shared_ptr<HubFile> &file, QByteArray &data, QDeadlineTimer &deadline,
    DWORD &code)
{
    if (deadline.hasExpired()) {
        code = ERROR_TIMEOUT;
        return false;
    }
    auto request = std::make_shared<HubRequest>();
    request->file = file;
    request->data = data;
    request->overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!request->overlapped.hEvent) {
        code = GetLastError();
        return false;
    }
    DWORD bytes = 0;
    BOOL done = DeviceIoControl(file->value, IOCTL_USB_GET_DESCRIPTOR_FROM_NODE_CONNECTION,
        request->data.data(), DWORD(request->data.size()), request->data.data(), DWORD(request->data.size()),
        &bytes, &request->overlapped);
    code = done ? ERROR_SUCCESS : GetLastError();
    if (!done && code == ERROR_IO_PENDING) {
        const DWORD wait = WaitForSingleObject(request->overlapped.hEvent,
            DWORD(std::max<qint64>(0, deadline.remainingTime())));
        if (wait == WAIT_OBJECT_0) {
            done = GetOverlappedResult(file->value, &request->overlapped, &bytes, FALSE);
            code = done ? ERROR_SUCCESS : GetLastError();
        } else {
            code = wait == WAIT_TIMEOUT ? ERROR_TIMEOUT : GetLastError();
            CancelIoEx(file->value, &request->overlapped);
            // The driver may finish cancellation after the deadline. Retain its buffers and handle.
            std::thread([request] { WaitForSingleObject(request->overlapped.hEvent, INFINITE); }).detach();
            return false;
        }
    }
    if (!done)
        return false;
    data = std::move(request->data);
    data.resize(bytes);
    return true;
}

QByteArray descriptor(const std::shared_ptr<HubFile> &file, ULONG port, UCHAR type, UCHAR index,
    USHORT length, QDeadlineTimer &deadline, DWORD &code)
{
    constexpr qsizetype header = offsetof(USB_DESCRIPTOR_REQUEST, Data);
    QByteArray data(header + length, '\0');
    auto *request = reinterpret_cast<USB_DESCRIPTOR_REQUEST *>(data.data());
    request->ConnectionIndex = port;
    request->SetupPacket.bmRequest = 0x80;
    request->SetupPacket.bRequest = USB_REQUEST_GET_DESCRIPTOR;
    request->SetupPacket.wValue = USHORT((USHORT(type) << 8) | index);
    request->SetupPacket.wLength = length;
    if (!hubIo(file, data, deadline, code))
        return {};
    if (data.size() != header + length) {
        code = ERROR_BAD_LENGTH;
        return {};
    }
    return data.sliced(header);
}

bool configurationValid(const QByteArray &data)
{
    if (data.size() < 9 || quint8(data[0]) != 9 || quint8(data[1]) != USB_CONFIGURATION_DESCRIPTOR_TYPE
        || qFromLittleEndian<quint16>(data.constData() + 2) != data.size())
        return false;
    qsizetype offset = 0;
    while (offset < data.size()) {
        if (data.size() - offset < 2)
            return false;
        const quint8 length = quint8(data[offset]);
        const quint8 type = quint8(data[offset + 1]);
        if (length < 2 || length > data.size() - offset
            || (type == USB_CONFIGURATION_DESCRIPTOR_TYPE && length < 9)
            || (type == USB_INTERFACE_DESCRIPTOR_TYPE && length < 9)
            || (type == USB_ENDPOINT_DESCRIPTOR_TYPE && length < 7))
            return false;
        offset += length;
    }
    return offset == data.size();
}

void descriptors(nremote::UsbDevice &device, DEVINST devinst, const QList<Hub> &hubList)
{
    QString hubPath;
    ULONG port = 0;
    for (unsigned depth = 0; depth < 32; ++depth) {
        DEVINST parent = 0;
        if (CM_Get_Parent(&parent, devinst, 0) != CR_SUCCESS)
            break;
        const auto hub = std::find_if(hubList.cbegin(), hubList.cend(),
            [parent](const Hub &entry) { return entry.devinst == parent; });
        if (hub != hubList.cend()) {
            DEVPROPTYPE type = 0;
            ULONG size = sizeof(port);
            if (CM_Get_DevNode_PropertyW(devinst, &DEVPKEY_Device_Address, &type,
                    reinterpret_cast<PBYTE>(&port), &size, 0) == CR_SUCCESS
                && type == DEVPROP_TYPE_UINT32 && port != 0)
                hubPath = hub->path;
            break;
        }
        devinst = parent;
    }
    if (hubPath.isEmpty()) {
        device.diagnostic += QStringLiteral("; hub/connection address unavailable; descriptors not read");
        return;
    }
    auto file = std::make_shared<HubFile>();
    file->value = CreateFileW(reinterpret_cast<LPCWSTR>(hubPath.utf16()), GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    DWORD code = ERROR_SUCCESS;
    if (file->value == INVALID_HANDLE_VALUE) {
        code = GetLastError();
    } else {
        QDeadlineTimer deadline(1500);
        device.deviceDescriptor = descriptor(file, port, USB_DEVICE_DESCRIPTOR_TYPE, 0,
            sizeof(USB_DEVICE_DESCRIPTOR), deadline, code);
        if (!device.deviceDescriptor.isEmpty()) {
            const auto *desc = reinterpret_cast<const USB_DEVICE_DESCRIPTOR *>(device.deviceDescriptor.constData());
            if (desc->bLength != sizeof(*desc) || desc->bDescriptorType != USB_DEVICE_DESCRIPTOR_TYPE
                || desc->idVendor != device.vendorId || desc->idProduct != device.productId
                || desc->bNumConfigurations == 0) {
                device.deviceDescriptor.clear();
                code = ERROR_INVALID_DATA;
            } else {
                const unsigned count = desc->bNumConfigurations;
                qsizetype total = 0;
                for (unsigned i = 0; i < count; ++i) {
                    QByteArray config = descriptor(file, port, USB_CONFIGURATION_DESCRIPTOR_TYPE,
                        UCHAR(i), sizeof(USB_CONFIGURATION_DESCRIPTOR), deadline, code);
                    if (config.isEmpty())
                        break;
                    const auto *header = reinterpret_cast<const USB_CONFIGURATION_DESCRIPTOR *>(config.constData());
                    const USHORT length = header->wTotalLength;
                    if (header->bLength != sizeof(*header)
                        || header->bDescriptorType != USB_CONFIGURATION_DESCRIPTOR_TYPE
                        || length < sizeof(*header) || total + length > 1024 * 1024) {
                        code = ERROR_INVALID_DATA;
                        break;
                    }
                    config = descriptor(file, port, USB_CONFIGURATION_DESCRIPTOR_TYPE, UCHAR(i), length,
                        deadline, code);
                    if (config.isEmpty())
                        break;
                    if (!configurationValid(config)) {
                        code = ERROR_INVALID_DATA;
                        break;
                    }
                    total += config.size();
                    device.configurations.append(std::move(config));
                }
            }
        }
    }
    if (code != ERROR_SUCCESS) {
        device.errorCode = code;
        device.diagnostic += QStringLiteral("; hub descriptor query: %1").arg(nremote::windowsError(code));
    } else {
        device.diagnostic += QStringLiteral("; descriptors read through parent hub (calculator interface unopened)");
    }
}

}
#endif

namespace nremote {

QList<UsbDevice> UsbDiscovery::scan()
{
    QList<UsbDevice> result;
#ifdef Q_OS_WIN
    const QList<Hub> hubList = hubs();
    DeviceSet set{SetupDiGetClassDevsW(nullptr, L"USB", nullptr, DIGCF_PRESENT | DIGCF_ALLCLASSES)};
    if (set.value == INVALID_HANDLE_VALUE)
        return result;
    for (DWORD i = 0; ; ++i) {
        SP_DEVINFO_DATA device{};
        device.cbSize = sizeof(device);
        if (!SetupDiEnumDeviceInfo(set.value, i, &device))
            break;
        const QString hardwareId = property(set.value, device, SPDRP_HARDWAREID);
        if (!hardwareId.contains(QStringLiteral("VID_0451&PID_E022"), Qt::CaseInsensitive))
            continue;
        UsbDevice entry;
        entry.vendorId = 0x0451;
        entry.productId = 0xe022;
        entry.instanceId = instanceId(set.value, device);
        entry.name = property(set.value, device, SPDRP_FRIENDLYNAME);
        if (entry.name.isEmpty())
            entry.name = property(set.value, device, SPDRP_DEVICEDESC);
        entry.driver = property(set.value, device, SPDRP_SERVICE);
        entry.driver.remove(QChar(';'));
        entry.winUsbBound = entry.driver.compare(QStringLiteral("WINUSB"), Qt::CaseInsensitive) == 0;
        entry.diagnostic = entry.winUsbBound
            ? QStringLiteral("WINUSB binding; exclusive ownership not probed")
            : QStringLiteral("Driver is not WINUSB; native access unavailable");
        const QStringList guids = installedGuids(set.value, device);
        for (const QString &text : guids) {
            GUID guid{};
            if (FAILED(CLSIDFromString(reinterpret_cast<LPCOLESTR>(text.utf16()), &guid))) {
                entry.diagnostic += QStringLiteral("; invalid installed interface GUID %1").arg(text);
                continue;
            }
            DeviceSet interfaces{SetupDiGetClassDevsW(&guid, nullptr, nullptr,
                DIGCF_PRESENT | DIGCF_DEVICEINTERFACE)};
            if (interfaces.value == INVALID_HANDLE_VALUE)
                continue;
            for (DWORD j = 0; ; ++j) {
                SP_DEVICE_INTERFACE_DATA iface{};
                iface.cbSize = sizeof(iface);
                if (!SetupDiEnumDeviceInterfaces(interfaces.value, nullptr, &guid, j, &iface))
                    break;
                SP_DEVINFO_DATA ifaceDevice{};
                const QString path = interfacePath(interfaces.value, iface, ifaceDevice);
                if (!path.isEmpty() && instanceId(interfaces.value, ifaceDevice) == entry.instanceId) {
                    if (entry.interfacePath.isEmpty())
                        entry.interfacePath = path;
                    else if (entry.interfacePath != path)
                        entry.diagnostic += QStringLiteral("; additional installed interface %1").arg(path);
                }
            }
        }
        if (entry.interfacePath.isEmpty())
            entry.diagnostic += guids.isEmpty()
                ? QStringLiteral("; no installed DeviceInterfaceGUID(s); registry left unchanged")
                : QStringLiteral("; installed interface GUID(s) have no matching present path");
        descriptors(entry, device.DevInst, hubList);
        result.append(std::move(entry));
    }
#endif
    return result;
}

}
