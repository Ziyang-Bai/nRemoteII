// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "agentsession.h"
#include "transport/usbdiscovery.h"

#include <QImage>
#include <QObject>

#include <memory>

class QTimer;

namespace nremote {

class ConnectionWorker : public QObject {
    Q_OBJECT

public:
    explicit ConnectionWorker(QObject *parent = nullptr);

public slots:
    void scan();
    void connectAgent(bool nativeUsb, const QString &interfacePath, const QString &tiDirectory, const QString &bridgeJar);
    void disconnectAgent();
    void sendInput(quint8 action, quint32 value);
    void scheduleScreen();

signals:
    void devicesFound(const QList<nremote::UsbDevice> &devices);
    void diagnostic(const QString &message);
    void stateChanged(bool connected, const QString &summary, const QString &detail);
    void screenPaused(bool paused);
    void pointerAvailable(bool available);
    void frameReady(const QImage &frame);
    void inputSent();

private:
    void pollScreen();
    void closeSession(const QString &summary, const QString &detail = {});

    QTimer *m_timer;
    int m_idleMs = 0;
    std::unique_ptr<ITransport> m_transport;
    std::unique_ptr<AgentSession> m_session;
};

}
