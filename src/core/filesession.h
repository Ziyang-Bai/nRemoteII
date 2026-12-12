// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "transport/itransport.h"

#include <QByteArrayView>
#include <QList>
#include <QStringView>
#include <functional>

namespace nremote {

bool validDocumentName(QStringView name);

struct FileEntry {
    QString name;
    quint32 size;
    bool directory;
};

class FileSession {
public:
    static constexpr quint16 service = 0x4060;
    explicit FileSession(ITransport &transport) : transport_(transport) {}

    bool list(const QString &directory, QList<FileEntry> &entries, QString &error);
    bool upload(const QString &local, const QString &remote, QString &error);
    bool download(const QString &remote, const QString &local, QString &error);
    bool mkdir(const QString &remote, QString &error);
    bool rename(const QString &from, const QString &to, QString &error);
    bool remove(const QString &remote, bool directory, QString &error);

    std::function<bool(qint64, qint64)> progress;

private:
    bool send(QByteArrayView packet, QString &error);
    bool receive(QByteArray &packet, QString &error, bool allowEnd = false);
    bool status(QString &error, bool allowEnd = false);
    bool checkDestination(const QString &path, QString &error);
    bool report(qint64 done, qint64 total, QString &error);

    ITransport &transport_;
};

} // namespace nremote
