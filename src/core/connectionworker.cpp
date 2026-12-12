// SPDX-License-Identifier: GPL-3.0-only
#include "connectionworker.h"
#include "transport/nativeusbtransport.h"
#include "transport/tinavnettransport.h"
#include "nrp.h"
#include "remote_keys.h"

#include <QElapsedTimer>
#include <QTimer>

namespace nremote {

ConnectionWorker::ConnectionWorker(QObject *parent) : QObject(parent), m_timer(new QTimer(this))
{
    m_timer->setSingleShot(true);
    m_timer->setTimerType(Qt::PreciseTimer);
    connect(m_timer, &QTimer::timeout, this, &ConnectionWorker::pollScreen);
}

void ConnectionWorker::scan()
{
    emit devicesFound(UsbDiscovery::scan());
}

void ConnectionWorker::connectAgent(bool nativeUsb, const QString &interfacePath,
                                    const QString &tiDirectory, const QString &bridgeJar)
{
    if (m_transport)
        disconnectAgent();
    if (nativeUsb)
        m_transport = std::make_unique<NativeUsbTransport>(interfacePath);
    else
        m_transport = std::make_unique<TiNavNetTransport>(tiDirectory, bridgeJar);
    QString error;
    if (!m_transport->open(NRP_SERVICE_ID, 5000, error)) {
        closeSession(tr("连接失败"), error);
        return;
    }
    m_session = std::make_unique<AgentSession>(*m_transport);
    PeerInfo peer{};
    if (!m_session->hello(peer, 5000, error)) {
        m_session.reset();
        closeSession(tr("Agent 握手失败"), error);
        return;
    }
    emit diagnostic(tr("NRP v%1；接收帧 %2；消息容量 %3；Agent build %4")
                        .arg(peer.version).arg(peer.frameCapacity).arg(peer.messageCapacity).arg(peer.agentBuild, 0, 16));
    if (peer.agentBuild < NRP_REMOTE_BUILD) {
        closeSession(tr("M1 Agent 不支持远程桌面。请退出旧版，在计算器上打开新版常驻 Agent（.tns）后重连。"));
        return;
    }
    AgentInfo info{};
    if (!m_session->deviceInfo(info, 5000, error)) {
        closeSession(tr("读取设备信息失败"), error);
        return;
    }
    const bool pointer = nrp_supports_pointer(peer.agentBuild, info.osId);
    emit pointerAvailable(pointer);
    if (!pointer)
        emit diagnostic(tr("屏幕鼠标需要 00040002 或更新的 Agent 和 CX II OS 6.4。"));
    emit stateChanged(true, tr("已连接 · OS 索引 %1 · Ndless r%2 · 硬件类型 %3")
                                .arg(info.osId).arg(info.ndlessRevision).arg(info.hardwareSubtype), {});
    scheduleScreen();
}

void ConnectionWorker::pollScreen()
{
    QImage frame;
    bool complete = false;
    QString error;
    const bool paused = m_session->waitingForScreen();
    QElapsedTimer pollTime;
    pollTime.start();
    if (!m_session->screen(frame, complete, paused ? 500 : 5000, error)) {
        if (m_session->waitingForScreen()) {
            if (!paused)
                emit screenPaused(true);
            m_timer->start(100);
            return;
        }
        closeSession(tr("读取屏幕失败"), error);
        return;
    }
    if (paused) {
        if (!m_session->input(NRP_INPUT_RESET, NRP_KEY_NONE, 5000, error)) {
            closeSession(tr("恢复时释放按键失败"), error);
            return;
        }
        emit screenPaused(false);
    }
    if (!complete) {
        m_timer->start(0);
    } else if (!frame.isNull()) {
        emit frameReady(frame); // Wait for the GUI to take the frame before polling again.
    } else if (paused) {
        scheduleScreen();
    } else {
        // Count the USB round trip toward the polling interval.
        m_timer->start(qMax(0, m_idleMs - int(pollTime.elapsed())));
        m_idleMs = qMin(m_idleMs * 2, 16);
    }
}

void ConnectionWorker::scheduleScreen()
{
    if (!m_session || m_session->waitingForScreen())
        return;
    m_idleMs = 2;
    if (!m_timer->isActive() || m_timer->interval() != 0)
        m_timer->start(0);
}

void ConnectionWorker::sendInput(quint8 action, quint32 value)
{
    if (!m_session || m_session->waitingForScreen())
        return;
    QString error;
    if (!m_session->input(action, value, 5000, error)) {
        closeSession(tr("发送输入失败"), error);
        return;
    }
    // Wake an idle poll, but don't bypass the GUI or postpone an immediate poll.
    if (m_timer->isActive())
        scheduleScreen();
    emit inputSent();
}

void ConnectionWorker::disconnectAgent()
{
    if (m_transport)
        closeSession(tr("已断开"));
}

void ConnectionWorker::closeSession(const QString &summary, const QString &detail)
{
    m_timer->stop();
    if (m_session) {
        QString error;
        if (!m_session->close(2000, error))
            emit diagnostic(tr("关闭通道：%1").arg(error));
        m_session.reset();
    } else if (m_transport) {
        m_transport->close();
    }
    m_transport.reset();
    emit stateChanged(false, summary, detail);
}

}
