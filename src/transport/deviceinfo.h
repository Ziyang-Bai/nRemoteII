// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "usbdiscovery.h"

#include <QJsonObject>

namespace nremote {

QJsonObject deviceJson(const UsbDevice &device);
QString tiInstallationDirectory();
QString navNetBridgeJar();

}
