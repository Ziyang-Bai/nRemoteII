// SPDX-License-Identifier: GPL-3.0-only
#include "filemanager.h"
#include "core/filesession.h"
#include "transport/nativeusbtransport.h"
#include "transport/tinavnettransport.h"

#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QStyle>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>
#include <utility>

namespace nremote {

class FileWorker : public QObject {
public:
    std::unique_ptr<ITransport> transport;
    bool connected = false;
};

FileManager::FileManager(bool nativeUsb, const QString &interfacePath, const QString &tiDirectory,
                         const QString &bridgeJar, QWidget *parent)
    : QDialog(parent), m_worker(new FileWorker)
{
    setWindowTitle(tr("计算器文件管理"));
    resize(720, 480);
    auto *layout = new QVBoxLayout(this);
    auto *navigation = new QHBoxLayout;
    m_up = new QPushButton(tr("上一级"), this);
    m_path = new QLineEdit(this);
    m_path->setReadOnly(true);
    m_path->setAccessibleName(tr("计算器目录"));
    m_refresh = new QPushButton(tr("刷新"), this);
    navigation->addWidget(m_up);
    navigation->addWidget(m_path, 1);
    navigation->addWidget(m_refresh);
    layout->addLayout(navigation);

    auto *actions = new QHBoxLayout;
    m_upload = new QPushButton(tr("上传…"), this);
    m_download = new QPushButton(tr("下载…"), this);
    m_mkdir = new QPushButton(tr("新建文件夹…"), this);
    m_rename = new QPushButton(tr("重命名…"), this);
    m_remove = new QPushButton(tr("删除…"), this);
    actions->addWidget(m_upload);
    actions->addWidget(m_download);
    actions->addStretch();
    actions->addWidget(m_mkdir);
    actions->addWidget(m_rename);
    actions->addWidget(m_remove);
    layout->addLayout(actions);

    m_files = new QTreeWidget(this);
    m_files->setObjectName(QStringLiteral("remoteFiles"));
    m_files->setHeaderLabels({tr("名称"), tr("类型"), tr("大小")});
    m_files->setRootIsDecorated(false);
    m_files->setUniformRowHeights(true);
    m_files->header()->setStretchLastSection(false);
    m_files->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    layout->addWidget(m_files, 1);

    m_status = new QLabel(this);
    m_status->setTextFormat(Qt::PlainText);
    m_status->setWordWrap(true);
    layout->addWidget(m_status);
    auto *footer = new QHBoxLayout;
    m_progress = new QProgressBar(this);
    m_cancel = new QPushButton(tr("取消传输"), this);
    auto *closeButton = new QPushButton(tr("关闭"), this);
    footer->addWidget(m_progress, 1);
    footer->addWidget(m_cancel);
    footer->addWidget(closeButton, 0, Qt::AlignRight);
    layout->addLayout(footer);
    for (auto *button : findChildren<QPushButton *>())
        button->setAutoDefault(false);

    connect(m_up, &QPushButton::clicked, this, [this] {
        const QString directory = m_path->text();
        const auto slash = directory.lastIndexOf(u'/');
        list(slash > 0 ? directory.left(slash) : QStringLiteral("/"));
    });
    connect(m_refresh, &QPushButton::clicked, this, [this] { list(m_path->text()); });
    connect(m_files, &QTreeWidget::itemSelectionChanged, this, &FileManager::updateActions);
    connect(m_files, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item) {
        if (item->isDisabled())
            return;
        if (item->data(0, Qt::UserRole).toBool())
            list(childPath(item->text(0)));
        else
            download();
    });
    connect(m_upload, &QPushButton::clicked, this, &FileManager::upload);
    connect(m_download, &QPushButton::clicked, this, &FileManager::download);
    connect(m_mkdir, &QPushButton::clicked, this, [this] {
        const auto path = newPath(tr("新建文件夹"));
        if (!path.isEmpty()) {
            run(Operation::Change, tr("新建文件夹"), [path](FileSession &session, QString &error) {
                return session.mkdir(path, error);
            });
        }
    });
    connect(m_rename, &QPushButton::clicked, this, &FileManager::rename);
    connect(m_remove, &QPushButton::clicked, this, &FileManager::remove);
    connect(m_cancel, &QPushButton::clicked, this, [this] {
        m_cancelled = true;
        m_cancel->setEnabled(false);
        m_status->setText(tr("正在取消传输…"));
    });
    connect(closeButton, &QPushButton::clicked, this, &FileManager::reject);

    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(&m_thread, &QThread::finished, this, [this] { QDialog::reject(); });
    m_thread.start();
    QMetaObject::invokeMethod(m_worker, [worker = m_worker, nativeUsb, interfacePath, tiDirectory, bridgeJar] {
        if (nativeUsb)
            worker->transport = std::make_unique<NativeUsbTransport>(interfacePath);
        else
            worker->transport = std::make_unique<TiNavNetTransport>(tiDirectory, bridgeJar);
    }, Qt::QueuedConnection);
    list(QStringLiteral("/"));
}

FileManager::~FileManager()
{
    m_cancelled = true;
    m_thread.quit();
    m_thread.wait();
}

void FileManager::reject()
{
    if (m_closing)
        return;
    m_closing = true;
    m_cancelled = true;
    setEnabled(false);
    m_status->setText(tr("正在关闭文件通道…"));
    QMetaObject::invokeMethod(m_worker, [worker = m_worker] {
        worker->transport.reset();
        QThread::currentThread()->quit();
    }, Qt::QueuedConnection);
}

void FileManager::updateActions()
{
    const bool ready = m_loaded && !m_busy;
    auto *item = m_files->currentItem();
    const bool selected = ready && item && item->isSelected() && !item->isDisabled();
    m_files->setEnabled(ready);
    m_up->setEnabled(!m_busy && m_path->text() != QStringLiteral("/"));
    m_refresh->setEnabled(!m_busy);
    m_upload->setEnabled(ready);
    m_download->setEnabled(selected && !item->data(0, Qt::UserRole).toBool());
    m_mkdir->setEnabled(ready);
    m_rename->setEnabled(selected);
    m_remove->setEnabled(selected);
    m_progress->setVisible(m_busy);
}

void FileManager::list(const QString &directory, const QString &result)
{
    m_path->setText(directory);
    m_loaded = false;
    m_files->clear();
    run(Operation::List, result);
}

void FileManager::populate(const QList<FileEntry> &entries)
{
    const auto folder = style()->standardIcon(QStyle::SP_DirIcon);
    const auto file = style()->standardIcon(QStyle::SP_FileIcon);
    const QLocale locale;
    for (const auto &entry : entries) {
        auto *item = new QTreeWidgetItem(m_files);
        item->setText(0, entry.name);
        item->setIcon(0, entry.directory ? folder : file);
        item->setData(0, Qt::UserRole, entry.directory);
        item->setText(1, entry.directory ? tr("文件夹") : tr("文件"));
        if (!entry.directory) {
            item->setText(2, locale.formattedDataSize(entry.size));
            item->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
        }
        if (!validDocumentName(entry.name))
            item->setDisabled(true);
    }
    m_loaded = true;
}

QString FileManager::childPath(const QString &name) const
{
    const QString directory = m_path->text();
    return directory == QStringLiteral("/") ? directory + name : directory + u'/' + name;
}

QString FileManager::newPath(const QString &title, const QString &name)
{
    QString value = name;
    for (;;) {
        bool ok;
        value = QInputDialog::getText(this, title, tr("计算器上的名称："), QLineEdit::Normal, value, &ok);
        if (!ok)
            return {};
        if (!validDocumentName(value)) {
            QMessageBox::warning(this, title, tr("请输入单个名称，不可使用路径、首尾空格、. 或 ..。"));
        } else if (!m_files->findItems(value, Qt::MatchFixedString).isEmpty()) {
            QMessageBox::warning(this, title, tr("已存在同名文件或文件夹，请换一个名称。"));
        } else {
            return childPath(value);
        }
    }
}

void FileManager::upload()
{
    const auto local = QFileDialog::getOpenFileName(this, tr("上传到计算器"));
    if (local.isEmpty())
        return;
    const auto remote = newPath(tr("上传到计算器"), QFileInfo(local).fileName());
    if (!remote.isEmpty()) {
        run(Operation::Upload, tr("上传"), [local, remote](FileSession &session, QString &error) {
            return session.upload(local, remote, error);
        });
    }
}

void FileManager::download()
{
    const auto name = m_files->currentItem()->text(0);
    const auto remote = childPath(name);
    const auto local = QFileDialog::getSaveFileName(this, tr("下载到新文件（不覆盖）"), name, {}, nullptr,
                                                   QFileDialog::DontConfirmOverwrite);
    if (local.isEmpty())
        return;
    if (QFileInfo::exists(local)) {
        QMessageBox::warning(this, tr("下载"), tr("本地文件已存在，请选择其他名称。"));
        return;
    }
    run(Operation::Download, tr("下载"), [remote, local](FileSession &session, QString &error) {
        return session.download(remote, local, error);
    });
}

void FileManager::rename()
{
    const auto name = m_files->currentItem()->text(0);
    const auto from = childPath(name);
    const auto to = newPath(tr("重命名"), name);
    if (!to.isEmpty()) {
        run(Operation::Change, tr("重命名"), [from, to](FileSession &session, QString &error) {
            return session.rename(from, to, error);
        });
    }
}

void FileManager::remove()
{
    auto *item = m_files->currentItem();
    const auto path = childPath(item->text(0));
    const bool directory = item->data(0, Qt::UserRole).toBool();
    QMessageBox box(QMessageBox::Warning, tr("确认删除"), {}, QMessageBox::NoButton, this);
    box.setTextFormat(Qt::PlainText);
    box.setText(tr("确定从计算器删除以下%1吗？此操作无法撤销。\n\n%2")
                    .arg(directory ? tr("文件夹") : tr("文件"), path));
    auto *confirm = box.addButton(tr("删除"), QMessageBox::DestructiveRole);
    box.setDefaultButton(box.addButton(tr("取消"), QMessageBox::RejectRole));
    box.exec();
    if (box.clickedButton() == confirm) {
        run(Operation::Change, tr("删除"), [path, directory](FileSession &session, QString &error) {
            return session.remove(path, directory, error);
        });
    }
}

void FileManager::run(Operation operation, const QString &label, Task task)
{
    m_busy = true;
    m_cancelled = false;
    m_cancel->setVisible(operation == Operation::Upload || operation == Operation::Download);
    m_cancel->setEnabled(true);
    m_progress->setRange(0, 0);
    m_progress->resetFormat();
    if (operation == Operation::List)
        m_status->setText(label + tr("正在读取目录…"));
    else if (operation == Operation::Upload)
        m_status->setText(tr("正在上传… 取消或关闭窗口可能在计算器上留下不完整的文件。"));
    else
        m_status->setText(tr("正在%1…").arg(label));
    updateActions();

    const QString directory = m_path->text();
    QMetaObject::invokeMethod(m_worker, [this, operation, label, directory, task = std::move(task)] {
        auto &worker = *m_worker;
        QString error;
        QList<FileEntry> entries;
        // Never reconnect to execute an action on a stale selection.
        if (operation == Operation::List && !worker.connected && !m_cancelled)
            worker.connected = worker.transport->open(FileSession::service, 5000, error);
        bool ok = false;
        if (worker.connected && !m_cancelled) {
            FileSession session(*worker.transport);
            QElapsedTimer timer;
            session.progress = [this, &timer](qint64 done, qint64 total) {
                if (m_cancelled)
                    return false;
                if (total > 0 && (!timer.isValid() || timer.elapsed() >= 50 || done == total)) {
                    timer.start();
                    QMetaObject::invokeMethod(this, [this, done, total] {
                        m_progress->setRange(0, 100);
                        m_progress->setValue(int(done * 100 / total));
                        m_progress->setFormat(tr("%1 / %2  (%p%)").arg(locale().formattedDataSize(done),
                                                                     locale().formattedDataSize(total)));
                    }, Qt::QueuedConnection);
                }
                return true;
            };
            ok = task ? task(session, error) : session.list(directory, entries, error);
        }
        if (!ok) {
            worker.transport->close();
            worker.connected = false;
        } else if (operation == Operation::List) {
            std::sort(entries.begin(), entries.end(), [](const FileEntry &a, const FileEntry &b) {
                if (a.directory != b.directory)
                    return a.directory;
                return a.name.localeAwareCompare(b.name) < 0;
            });
        }
        QMetaObject::invokeMethod(this, [this, operation, label, ok, error, entries = std::move(entries)] {
            finish(operation, label, ok, error, entries);
        }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
}

void FileManager::finish(Operation operation, const QString &label, bool ok, const QString &error,
                         const QList<FileEntry> &entries)
{
    if (m_closing)
        return;
    m_busy = false;
    m_cancel->hide();
    if (!ok) {
        m_loaded = false;
        m_files->clear();
        const auto action = operation == Operation::List ? label + tr("读取目录") : label;
        QString message = m_cancelled ? tr("已取消%1。").arg(action) : tr("%1失败：%2").arg(action, error);
        if (operation == Operation::Upload)
            message += tr(" 计算器上可能留有不完整的文件。");
        m_status->setText(message + tr(" 请刷新目录后再操作。"));
    } else if (operation == Operation::List) {
        populate(entries);
        m_status->setText(label + tr("共 %1 项").arg(entries.size()));
    } else if (operation == Operation::Download) {
        m_status->setText(tr("下载完成"));
    } else {
        list(m_path->text(), tr("%1完成。 ").arg(label));
        return;
    }
    updateActions();
}

}
