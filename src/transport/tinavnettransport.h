// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "itransport.h"

#include <QByteArray>
#include <QDeadlineTimer>
#include <QProcess>

namespace nremote {

class TiNavNetTransportTest;

class TiNavNetTransport final : public ITransport {
public:
    TiNavNetTransport(QString tiInstallDir, QString bridgeJar);
    ~TiNavNetTransport() override;

    bool open(std::uint16_t service, int timeoutMs, QString &error) override;
    void close() override;
    int maxPayload() const override { return m_maxPayload; }
    bool write(std::span<const std::uint8_t> packet, int timeoutMs, QString &error) override;
    qint64 read(std::span<std::uint8_t> packet, int timeoutMs, QString &error) override;

private:
    friend class TiNavNetTransportTest;
    void stop(QDeadlineTimer &deadline);
    bool send(const QByteArray &line, QDeadlineTimer &deadline, QString &error);
    bool receive(QDeadlineTimer &deadline, QString &error);
    bool parseLine(const QByteArray &line, QString &error);
    bool waitReply(QDeadlineTimer &deadline, QString &error);
    bool fail(const QString &message, QString &error);
    quint32 commandId();

    QString m_tiInstallDir;
    QString m_bridgeJar;
    QProcess m_process;
    QByteArray m_input;
    QByteArray m_packet;
    QByteArray m_replyTag;
    quint32 m_nextId = 1;
    quint32 m_controlId = 0;
    quint32 m_readId = 0;
    qsizetype m_writeSize = 0;
    int m_maxPayload = 0;
    bool m_reply = false;
    bool m_readDone = false;
    bool m_open = false;
};

}
