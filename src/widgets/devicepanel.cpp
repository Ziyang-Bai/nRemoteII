// SPDX-License-Identifier: GPL-3.0-only
#include "devicepanel.h"
#include "filemanager.h"
#include "core/connectionworker.h"
#include "transport/deviceinfo.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QShowEvent>
#include <QTimer>

#ifdef Q_OS_WIN
#include <windows.h>
#include <dbt.h>
#include <usbiodef.h>
#endif

namespace nremote {

DevicePanel::DevicePanel(QWidget *parent)
    : QWidget(parent), m_worker(new ConnectionWorker), m_scanTimer(new QTimer(this))
{
    setObjectName(QStringLiteral("devicePanel"));
    auto *settings = new QDialog(this);
    settings->setWindowTitle(tr("连接设置"));
    settings->setMinimumWidth(460);
    auto *form = new QFormLayout(settings);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_backend = new QComboBox(settings);
    m_backend->setObjectName(QStringLiteral("transportBackend"));
    m_backend->addItems({tr("TI NavNet"), tr("Agent")});
    form->addRow(tr("连接方式"), m_backend);
    auto *usb = new QHBoxLayout;
    m_devices = new QComboBox(settings);
    m_devices->setObjectName(QStringLiteral("usbDevices"));
    auto *refresh = new QPushButton(tr("刷新"), settings);
    connect(refresh, &QPushButton::clicked, this, &DevicePanel::scan);
    usb->addWidget(m_devices, 1);
    usb->addWidget(refresh);
    form->addRow(tr("计算器"), usb);

    auto *ti = new QHBoxLayout;
    m_tiDirectory = new QLineEdit(tiInstallationDirectory(), settings);
    m_tiDirectory->setObjectName(QStringLiteral("tiDirectory"));
    m_tiDirectory->setPlaceholderText(tr("TI 学生软件安装目录"));
    auto *browse = new QPushButton(tr("浏览…"), settings);
    connect(browse, &QPushButton::clicked, settings, [this, settings] {
        const auto path = QFileDialog::getExistingDirectory(settings, tr("TI 学生软件安装目录"), m_tiDirectory->text());
        if (!path.isEmpty())
            m_tiDirectory->setText(path);
    });
    ti->addWidget(m_tiDirectory, 1);
    ti->addWidget(browse);
    form->addRow(tr("学生软件目录"), ti);
    auto *notice = new QLabel(tr("Agent 模式会中断现有 USB 通信，并按计算器请求同步时钟。"), settings);
    notice->setWordWrap(true);
    form->addRow(notice);
    auto *done = new QDialogButtonBox(QDialogButtonBox::Close, settings);
    done->button(QDialogButtonBox::Close)->setText(tr("完成"));
    connect(done, &QDialogButtonBox::rejected, settings, &QDialog::close);
    form->addRow(done);
    connect(m_backend, &QComboBox::currentIndexChanged, this, [this, form, usb, ti, notice](int index) {
        const bool native = index == 1;
        form->setRowVisible(usb, native);
        form->setRowVisible(ti, !native);
        form->setRowVisible(notice, native);
        updateHint();
    });

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_connect = new QPushButton(tr("连接"), this);
    m_connect->setObjectName(QStringLiteral("connectAgent"));
    m_disconnect = new QPushButton(tr("断开"), this);
    m_disconnect->setObjectName(QStringLiteral("disconnectAgent"));
    m_disconnect->hide();
    m_files = new QPushButton(tr("文件管理"), this);
    m_files->setToolTip(tr("断开遥控后管理计算器文档，支持文件上传和下载"));
    connect(m_connect, &QPushButton::clicked, this, [this] { openService(false); });
    connect(m_files, &QPushButton::clicked, this, [this] { openService(true); });
    connect(m_disconnect, &QPushButton::clicked, this, &DevicePanel::disconnectAgent);
    m_settings = new QPushButton(tr("连接设置…"), this);
    connect(m_settings, &QPushButton::clicked, settings, &QDialog::exec);
    layout->addWidget(m_connect);
    layout->addWidget(m_disconnect);
    layout->addWidget(m_files);
    layout->addWidget(m_settings);
    m_state = new QLabel(tr("正在查找计算器…"), this);
    m_state->setObjectName(QStringLiteral("agentState"));
    m_state->setTextFormat(Qt::PlainText);
    m_state->setWordWrap(true);
    layout->addSpacing(6);
    layout->addWidget(m_state, 1);
    m_backend->setCurrentIndex(1);

    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_worker, &ConnectionWorker::devicesFound, this, &DevicePanel::updateDevices);
    connect(m_worker, &ConnectionWorker::diagnostic, this, &DevicePanel::diagnostic);
    connect(m_worker, &ConnectionWorker::frameReady, this, [this](const QImage &frame) {
        if (m_remote)
            emit frameReady(frame);
    });
    connect(this, &DevicePanel::frameReady, m_worker, &ConnectionWorker::scheduleScreen);
    connect(this, &DevicePanel::inputRequested, m_worker, &ConnectionWorker::sendInput);
    connect(m_worker, &ConnectionWorker::pointerAvailable, this, [this](bool available) {
        m_pointer = available;
        emit pointerAvailable(available);
    });
    connect(m_worker, &ConnectionWorker::inputSent, this, [this] {
        if (!m_remote)
            return;
        m_input.removeFirst();
        if (!m_input.isEmpty())
            emit inputRequested(m_input.head().first, m_input.head().second);
    });
    connect(m_worker, &ConnectionWorker::screenPaused, this, [this](bool paused) {
        if (!m_remote)
            return;
        m_paused = paused;
        m_input.clear();
        updateHint();
        emit diagnostic(m_state->text());
        emit screenPaused(paused);
    });
    connect(m_worker, &ConnectionWorker::stateChanged, this, [this](bool connected, const QString &summary,
                                                                  const QString &detail) {
        const auto description = detail.isEmpty() ? summary : tr("%1：%2").arg(summary, detail);
        m_connect->setEnabled(!connected);
        m_connect->setVisible(!connected);
        m_files->setEnabled(!connected);
        m_files->setVisible(!connected);
        m_settings->setEnabled(!connected);
        m_settings->setVisible(!connected);
        m_disconnect->setEnabled(connected);
        m_disconnect->setVisible(connected);
        if (!connected)
            m_connectedDevice.clear();
        setRemote(connected);
        updateHint();
        if (!connected) {
            m_state->setText(summary);
            m_state->setToolTip(description);
            if (!detail.isEmpty())
                emit connectionHint(tr("请检查计算器连接和 Agent 状态。\n详细原因见「更多 → 诊断日志」。"));
        }
        emit diagnostic(description);
    });
    m_scanTimer->setSingleShot(true);
    m_scanTimer->setInterval(150);
    connect(m_scanTimer, &QTimer::timeout, this, &DevicePanel::scan);
    QCoreApplication::instance()->installNativeEventFilter(this);
    m_thread.start();
    scan();
}

DevicePanel::~DevicePanel()
{
    m_closing = true;
    QCoreApplication::instance()->removeNativeEventFilter(this);
#ifdef Q_OS_WIN
    if (m_notification)
        UnregisterDeviceNotification(static_cast<HDEVNOTIFY>(m_notification));
#endif
    QMetaObject::invokeMethod(m_worker, &ConnectionWorker::disconnectAgent, Qt::BlockingQueuedConnection);
    m_thread.quit();
    m_thread.wait();
}

void DevicePanel::scan()
{
    if (!m_closing)
        QMetaObject::invokeMethod(m_worker, &ConnectionWorker::scan, Qt::QueuedConnection);
}

void DevicePanel::updateHint()
{
    m_state->setToolTip({});
    if (m_paused) {
        m_state->setText(tr("输入已暂停，等待计算器响应。可用实体键退出当前程序。"));
    } else if (m_remote) {
        m_state->setText(m_pointer ? tr("已连接") : tr("已连接 · 仅键盘"));
    } else {
        m_state->setText(tr("%1 · 未连接").arg(m_backend->currentText()));
        if (m_backend->currentIndex() == 1) {
            emit connectionHint(m_devices->count() == 0 ? tr("请用 USB 连接计算器")
                : tr("请先退出 TI 学生软件，在计算器上启动 Agent。\n然后点击左上角的「连接」。"));
        } else {
            emit connectionHint(tr("请用 TI 学生软件连接计算器，并在计算器上启动 Agent。"));
        }
    }
}

void DevicePanel::updateDevices(const QList<UsbDevice> &devices)
{
    const QString selected = m_devices->currentData().toString();
    m_devices->clear();
    QStringList records;
    bool connectedStillPresent = m_connectedDevice.isEmpty();
    for (const auto &device : devices) {
        m_devices->addItem(device.name, device.interfacePath);
        if (device.interfacePath == selected)
            m_devices->setCurrentIndex(m_devices->count() - 1);
        if (device.interfacePath == m_connectedDevice)
            connectedStillPresent = true;
        records.append(QString::fromUtf8(QJsonDocument(deviceJson(device)).toJson(QJsonDocument::Compact)));
    }
    const QString discovery = records.isEmpty() ? tr("USB：当前未发现 CX II") : records.join(QLatin1Char('\n'));
    if (discovery != m_lastDiscovery) {
        m_lastDiscovery = discovery;
        emit diagnostic(discovery);
        if (m_connect->isEnabled())
            updateHint();
    }
    if (!connectedStillPresent) {
        emit diagnostic(tr("USB 设备已移除，正在关闭通道"));
        disconnectAgent();
    }
}

void DevicePanel::openService(bool files)
{
    const bool native = m_backend->currentIndex() == 1;
    if (native && m_devices->currentData().toString().isEmpty()) {
        m_state->setText(tr("未找到可用的 USB 接口，请在连接设置中刷新。"));
        return;
    }
    const QString jar = navNetBridgeJar();
    if (!native && !QFileInfo::exists(jar)) {
        m_state->setText(tr("此版本未包含 TI NavNet，请改用 Agent。"));
        return;
    }
    const QString path = m_devices->currentData().toString();
    const QString ti = m_tiDirectory->text();
    if (files) {
        FileManager manager(native, path, ti, jar, this);
        manager.exec();
        return;
    }
    m_files->setEnabled(false);
    m_connect->setEnabled(false);
    m_settings->setEnabled(false);
    m_state->setToolTip({});
    m_state->setText(tr("正在连接…"));
    emit connectionHint({});
    if (native)
        m_connectedDevice = path;
    QMetaObject::invokeMethod(m_worker, [worker = m_worker, native, path, ti, jar] {
        worker->connectAgent(native, path, ti, jar);
    }, Qt::QueuedConnection);
}

void DevicePanel::disconnectAgent()
{
    m_disconnect->setEnabled(false);
    m_state->setText(tr("正在断开…"));
    emit connectionHint({});
    setRemote(false);
    QMetaObject::invokeMethod(m_worker, &ConnectionWorker::disconnectAgent, Qt::QueuedConnection);
}

void DevicePanel::setRemote(bool connected)
{
    if (m_remote == connected)
        return;
    m_remote = connected;
    m_paused = false;
    m_input.clear();
    emit remoteChanged(connected);
}

void DevicePanel::sendInput(nrp_action action, quint32 value)
{
    if (!m_remote || m_paused)
        return;
    // Keep only one request in the worker. Repeats never delay a release.
    if (!m_input.isEmpty()) {
        if (action == NRP_KEY_REPEAT)
            return;
        if (m_input.size() > 1 && m_input.last().first == NRP_POINTER_MOVE
            && action >= NRP_POINTER_MOVE) {
            m_input.last() = {quint8(action), value};
            return;
        }
        if (action == NRP_INPUT_RESET) {
            m_input.resize(1);
        } else if (m_input.size() >= 32) {
            emit diagnostic(tr("设备响应过慢，已断开以免继续执行积压的按键。"));
            disconnectAgent();
            return;
        }
    }
    m_input.enqueue({quint8(action), value});
    if (m_input.size() == 1)
        emit inputRequested(quint8(action), value);
}

void DevicePanel::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
#ifdef Q_OS_WIN
    if (!m_notification) {
        DEV_BROADCAST_DEVICEINTERFACE_W filter{};
        filter.dbcc_size = sizeof(filter);
        filter.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
        filter.dbcc_classguid = GUID_DEVINTERFACE_USB_DEVICE;
        m_notification = RegisterDeviceNotificationW(reinterpret_cast<HWND>(window()->winId()), &filter,
                                                      DEVICE_NOTIFY_WINDOW_HANDLE);
        if (!m_notification)
            emit diagnostic(tr("USB 通知注册失败：Windows 错误 %1；可使用刷新按钮查询").arg(GetLastError()));
    }
#endif
}

bool DevicePanel::nativeEventFilter(const QByteArray &, void *message, qintptr *)
{
#ifdef Q_OS_WIN
    const auto *event = static_cast<MSG *>(message);
    if (!m_closing && event->message == WM_DEVICECHANGE
        && (event->wParam == DBT_DEVICEARRIVAL || event->wParam == DBT_DEVICEREMOVECOMPLETE
            || event->wParam == DBT_DEVNODES_CHANGED))
        m_scanTimer->start();
#else
    Q_UNUSED(message)
#endif
    return false;
}

}
