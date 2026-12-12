// SPDX-License-Identifier: GPL-3.0-only
#include "deviceinfo.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QSettings>
#include <QtEndian>

namespace nremote {

QJsonObject deviceJson(const UsbDevice &device)
{
    QJsonObject result{{QStringLiteral("name"), device.name},
                       {QStringLiteral("instanceId"), device.instanceId},
                       {QStringLiteral("interfacePath"), device.interfacePath},
                       {QStringLiteral("vendorId"), device.vendorId},
                       {QStringLiteral("productId"), device.productId},
                       {QStringLiteral("driver"), device.driver},
                       {QStringLiteral("winUsbBound"), device.winUsbBound},
                       {QStringLiteral("diagnostic"), device.diagnostic},
                       {QStringLiteral("errorCode"), qint64(device.errorCode)},
                       {QStringLiteral("deviceDescriptor"), QString::fromLatin1(device.deviceDescriptor.toHex())}};
    QJsonArray configurations;
    for (const QByteArray &bytes : device.configurations) {
        QJsonArray descriptors;
        const auto *data = reinterpret_cast<const uchar *>(bytes.constData());
        for (qsizetype offset = 0; offset < bytes.size();) {
            if (bytes.size() - offset < 2 || data[offset] < 2 || data[offset] > bytes.size() - offset) {
                result.insert(QStringLiteral("descriptorError"), QStringLiteral("Truncated USB descriptor"));
                break;
            }
            const int length = data[offset];
            const int type = data[offset + 1];
            QJsonObject item{{QStringLiteral("type"), type}};
            if (type == 2 && length >= 9) {
                item.insert(QStringLiteral("configuration"), data[offset + 5]);
                item.insert(QStringLiteral("interfaces"), data[offset + 4]);
            } else if (type == 4 && length >= 9) {
                item.insert(QStringLiteral("interface"), data[offset + 2]);
                item.insert(QStringLiteral("alternate"), data[offset + 3]);
                item.insert(QStringLiteral("class"), data[offset + 5]);
                item.insert(QStringLiteral("subclass"), data[offset + 6]);
                item.insert(QStringLiteral("protocol"), data[offset + 7]);
            } else if (type == 5 && length >= 7) {
                item.insert(QStringLiteral("endpoint"), data[offset + 2]);
                item.insert(QStringLiteral("attributes"), data[offset + 3]);
                item.insert(QStringLiteral("maxPacketSize"), qFromLittleEndian<quint16>(data + offset + 4) & 0x7ff);
            }
            descriptors.append(item);
            offset += length;
        }
        configurations.append(descriptors);
    }
    result.insert(QStringLiteral("configurations"), configurations);
    return result;
}

QString tiInstallationDirectory()
{
    QStringList roots;
#ifdef Q_OS_WIN
    for (const auto format : {QSettings::Registry64Format, QSettings::Registry32Format}) {
        QSettings uninstall(QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall"), format);
        for (const QString &group : uninstall.childGroups()) {
            uninstall.beginGroup(group);
            const QString name = uninstall.value(QStringLiteral("DisplayName")).toString();
            if (name.startsWith(QStringLiteral("TI-Nspire")) && name.contains(QStringLiteral("Student")))
                roots.append(uninstall.value(QStringLiteral("InstallLocation")).toString().remove(QLatin1Char('"')));
            uninstall.endGroup();
        }
    }
#endif
    roots.append(QDir(qEnvironmentVariable("ProgramFiles")).filePath(QStringLiteral("TI Education")));
    for (const QString &root : roots) {
        if (root.isEmpty())
            continue;
        QStringList candidates{root};
        const QDir directory(root);
        for (const QString &child : directory.entryList({QStringLiteral("TI-Nspire*")}, QDir::Dirs | QDir::NoDotAndDotDot))
            candidates.append(directory.filePath(child));
        for (const QString &candidate : candidates) {
            const QDir path(candidate);
            if (QFileInfo::exists(path.filePath(QStringLiteral("lib/navnet.jar")))
                && QFileInfo::exists(path.filePath(QStringLiteral("jre/bin/java.exe"))))
                return path.absolutePath();
        }
    }
    return {};
}

QString navNetBridgeJar()
{
    return QDir(QCoreApplication::applicationDirPath()).absoluteFilePath(QStringLiteral("../lib/nremoteii/navnet-bridge.jar"));
}

}
