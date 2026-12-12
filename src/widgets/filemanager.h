// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDialog>
#include <QThread>

#include <atomic>
#include <functional>

class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QTreeWidget;

namespace nremote {

struct FileEntry;
class FileSession;
class FileWorker;

class FileManager : public QDialog {
    Q_OBJECT

public:
    FileManager(bool nativeUsb, const QString &interfacePath, const QString &tiDirectory,
                const QString &bridgeJar, QWidget *parent = nullptr);
    ~FileManager() override;
    void reject() override;

private:
    enum class Operation { List, Change, Upload, Download };
    using Task = std::function<bool(FileSession &, QString &)>;

    void updateActions();
    void list(const QString &directory, const QString &result = {});
    void populate(const QList<FileEntry> &entries);
    QString childPath(const QString &name) const;
    QString newPath(const QString &title, const QString &name = {});
    void upload();
    void download();
    void rename();
    void remove();
    void run(Operation operation, const QString &label, Task task = {});
    void finish(Operation operation, const QString &label, bool ok, const QString &error,
                const QList<FileEntry> &entries);

    QThread m_thread;
    FileWorker *m_worker;
    QLineEdit *m_path;
    QTreeWidget *m_files;
    QPushButton *m_up;
    QPushButton *m_refresh;
    QPushButton *m_upload;
    QPushButton *m_download;
    QPushButton *m_mkdir;
    QPushButton *m_rename;
    QPushButton *m_remove;
    QLabel *m_status;
    QProgressBar *m_progress;
    QPushButton *m_cancel;
    std::atomic_bool m_cancelled = false;
    bool m_loaded = false;
    bool m_busy = false;
    bool m_closing = false;
};

}
