// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "transport/usbdiscovery.h"
#include "remote_keys.h"

#include <QAbstractNativeEventFilter>
#include <QImage>
#include <QQueue>
#include <QThread>
#include <QWidget>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QShowEvent;
class QTimer;

namespace nremote {

class ConnectionWorker;

class DevicePanel : public QWidget, public QAbstractNativeEventFilter {
    Q_OBJECT

public:
    explicit DevicePanel(QWidget *parent = nullptr);
    ~DevicePanel() override;
    bool nativeEventFilter(const QByteArray &type, void *message, qintptr *result) override;
    void sendInput(nrp_action action, quint32 value);

signals:
    void diagnostic(const QString &message);
    void connectionHint(const QString &text);
    void remoteChanged(bool connected);
    void screenPaused(bool paused);
    void frameReady(const QImage &frame);
    void pointerAvailable(bool available);
    void inputRequested(quint8 action, quint32 value);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void scan();
    void updateHint();
    void updateDevices(const QList<UsbDevice> &devices);
    void openService(bool files);
    void disconnectAgent();
    void setRemote(bool connected);

    QThread m_thread;
    ConnectionWorker *m_worker;
    QComboBox *m_backend;
    QComboBox *m_devices;
    QLineEdit *m_tiDirectory;
    QLabel *m_state;
    QPushButton *m_connect;
    QPushButton *m_disconnect;
    QPushButton *m_files;
    QPushButton *m_settings;
    QTimer *m_scanTimer;
    void *m_notification = nullptr;
    QString m_connectedDevice;
    QString m_lastDiscovery;
    QQueue<QPair<quint8, quint32>> m_input;
    bool m_remote = false;
    bool m_paused = false;
    bool m_pointer = false;
    bool m_closing = false;
};

}
