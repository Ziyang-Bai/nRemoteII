// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

namespace nremote {

#ifdef Q_OS_WIN
QString windowsError(quint32 code);
#endif

struct UsbDevice {
    QString name;
    QString instanceId;
    QString interfacePath;
    QString driver;
    QString diagnostic;
    quint16 vendorId = 0;
    quint16 productId = 0;
    QByteArray deviceDescriptor;
    QList<QByteArray> configurations;
    quint32 errorCode = 0;
    bool winUsbBound = false;
};

class UsbDiscovery {
public:
    static QList<UsbDevice> scan();
};

}
