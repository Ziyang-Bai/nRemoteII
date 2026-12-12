// SPDX-License-Identifier: GPL-3.0-only
#include "mainwindow.h"
#include "core/remote_key.h"
#include "widgets/devicepanel.h"
#include "widgets/screenview.h"
#include "widgets/virtualkeypad.h"

#include <QAction>
#include <QActionGroup>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QQmlError>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

namespace nremote {

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    setObjectName(QStringLiteral("mainWindow"));
    setWindowTitle(QStringLiteral("nRemote II %1").arg(QStringLiteral(NREMOTE_VERSION)));

    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);
    auto *tools = new QHBoxLayout;
    auto *devices = new DevicePanel(central);
    tools->addWidget(devices, 1);
    layout->addLayout(tools);

    auto *columns = new QHBoxLayout;
    layout->addLayout(columns, 1);
    m_screen = new ScreenView(central);
    m_screen->setObjectName(QStringLiteral("screenView"));
    m_screen->setAccessibleName(tr("计算器屏幕"));
    m_screen->setFocusPolicy(Qt::ClickFocus);
    columns->addWidget(m_screen, 3);
    auto *hint = new QLabel(m_screen);
    hint->setAlignment(Qt::AlignCenter);
    hint->setWordWrap(true);
    hint->setTextFormat(Qt::PlainText);
    hint->setStyleSheet(QStringLiteral("color: #d1d5db"));
    auto *overlay = new QVBoxLayout(m_screen);
    overlay->addWidget(hint);
    connect(devices, &DevicePanel::connectionHint, hint, &QLabel::setText);
    connect(devices, &DevicePanel::remoteChanged, hint, &QWidget::setHidden);

    m_keypad = new VirtualKeypad(central);
    m_keypad->setAccessibleName(tr("TI-Nspire CX II 键盘"));
    m_keypad->setEnabled(false);
    m_screen->setFocusProxy(m_keypad);
    columns->addWidget(m_keypad, 2);
    setCentralWidget(central);

    auto *fullButton = new QToolButton(central);
    auto *fullscreen = new QAction(tr("全屏"), this);
    fullButton->setDefaultAction(fullscreen);
    fullButton->setAutoRaise(true);
    tools->addWidget(fullButton);
    fullscreen->setShortcut(Qt::Key_F11);
    fullscreen->setCheckable(true);
    connect(fullscreen, &QAction::toggled, this, [this](bool enabled) {
        enabled ? showFullScreen() : showNormal();
    });

    auto *more = new QToolButton(central);
    more->setText(tr("更多"));
    more->setAutoRaise(true);
    more->setPopupMode(QToolButton::InstantPopup);
    auto *menu = new QMenu(more);
    more->setMenu(menu);
    tools->addWidget(more);
    auto *scale = menu->addMenu(tr("屏幕缩放"));
    auto *factors = new QActionGroup(scale);
    for (int i = 0; i <= 4; ++i) {
        auto *factor = scale->addAction(i ? tr("%1×").arg(i) : tr("自动整数缩放"));
        factors->addAction(factor);
        factor->setCheckable(true);
        factor->setChecked(i == 0);
        connect(factor, &QAction::triggered, m_screen, [this, i] { m_screen->setScaleFactor(i); });
    }
    auto *smooth = menu->addAction(tr("平滑显示"));
    smooth->setCheckable(true);
    connect(smooth, &QAction::toggled, m_screen, &ScreenView::setSmoothing);
    menu->addSeparator();
    auto *release = menu->addAction(tr("释放全部输入"));
    release->setEnabled(false);
    connect(release, &QAction::triggered, m_keypad, &VirtualKeypad::resetInput);
    connect(release, &QAction::triggered, m_screen, &ScreenView::releasePointer);

    auto *log = new QDialog(this);
    log->setWindowTitle(tr("诊断日志"));
    log->resize(640, 360);
    auto *logLayout = new QVBoxLayout(log);
    auto *pressed = new QLabel(tr("当前按下：无"), log);
    pressed->setObjectName(QStringLiteral("pressedKeys"));
    pressed->setWordWrap(true);
    logLayout->addWidget(pressed);
    auto *events = new QPlainTextEdit(log);
    events->setObjectName(QStringLiteral("eventLog"));
    events->setReadOnly(true);
    events->setMaximumBlockCount(200);
    logLayout->addWidget(events);
    connect(devices, &DevicePanel::diagnostic, events, &QPlainTextEdit::appendPlainText);
    menu->addSeparator();
    menu->addAction(tr("诊断日志…"), log, &QDialog::show);
    menu->addAction(tr("关于 nRemote II…"), this, [this] {
        QDialog about(this);
        about.setWindowTitle(tr("关于 nRemote II"));
        auto *content = new QVBoxLayout(&about);
        content->setSizeConstraint(QLayout::SetFixedSize);
        content->setContentsMargins(16, 16, 16, 12);
        content->setSpacing(12);

        const auto notices = QUrl::fromLocalFile(QCoreApplication::applicationDirPath()
                                                + QStringLiteral("/../licenses/THIRD_PARTY_NOTICES.md"));
        auto *info = new QLabel(tr(
            "<p><b>nRemote II</b> %1</p>"
            "<p>Texas Instruments TI-Nspire CX II<br>Remote Control Software</p>"
            "<p>Copyright (c) Ziyang Bai 2026<br>基于 Qt 技术构建。</p>"
            "<p>本软件采用 GPL-3.0-only 许可。<br>"
            "<a href=\"%2\">第三方声明</a></p>"
            "<a href=\"https://www.gnu.org/licenses/gpl-3.0.html\">https://www.gnu.org/licenses/gpl-3.0.html</a>")
            .arg(QCoreApplication::applicationVersion(), notices.toString(QUrl::FullyEncoded)), &about);
        info->setOpenExternalLinks(true);
        info->setTextInteractionFlags(Qt::TextBrowserInteraction);
        content->addWidget(info);
        auto *line = new QFrame(&about);
        line->setFrameShape(QFrame::HLine);
        line->setFrameShadow(QFrame::Sunken);
        content->addWidget(line);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok, &about);
        buttons->button(QDialogButtonBox::Ok)->setText(tr("确认"));
        connect(buttons, &QDialogButtonBox::accepted, &about, &QDialog::accept);
        content->addWidget(buttons);
        about.exec();
    });

    connect(devices, &DevicePanel::pointerAvailable, m_screen, &QWidget::setMouseTracking);
    const auto pointer = [devices](nrp_action action, QPoint pos) {
        devices->sendInput(action, (quint32(pos.x()) << 16) | quint32(pos.y()));
    };
    connect(m_screen, &ScreenView::pointerMoved, devices, [pointer](QPoint pos) { pointer(NRP_POINTER_MOVE, pos); });
    connect(m_screen, &ScreenView::pointerPressed, devices, [pointer](QPoint pos) { pointer(NRP_POINTER_DOWN, pos); });
    connect(m_screen, &ScreenView::pointerReleased, devices, [pointer](QPoint pos) { pointer(NRP_POINTER_UP, pos); });
    connect(devices, &DevicePanel::frameReady, m_screen, &ScreenView::setFrame);
    connect(devices, &DevicePanel::screenPaused, this, [this, release](bool paused) {
        release->setEnabled(!paused);
        if (paused) {
            m_screen->releasePointer();
            m_keypad->resetInput();
        }
        m_screen->setEnabled(!paused);
        m_keypad->setEnabled(!paused);
        if (!paused)
            m_keypad->setFocus();
    });
    connect(devices, &DevicePanel::remoteChanged, this, [this, release](bool connected) {
        release->setEnabled(connected);
        m_screen->setEnabled(connected);
        m_keypad->resetInput();
        m_keypad->setEnabled(connected);
        if (connected)
            m_keypad->setFocus();
        else
            m_screen->clearFrame();
    });

    auto *input = m_keypad->inputController();
    connect(input, &InputController::keyPressed, devices, [devices](RemoteKeyCode key) {
        devices->sendInput(NRP_KEY_DOWN, protocolKey(key));
    });
    connect(input, &InputController::keyReleased, devices, [devices](RemoteKeyCode key) {
        devices->sendInput(NRP_KEY_UP, protocolKey(key));
    });
    connect(input, &InputController::keyRepeated, devices, [devices](RemoteKeyCode key) {
        devices->sendInput(NRP_KEY_REPEAT, protocolKey(key));
    });
    connect(m_keypad, &VirtualKeypad::inputReset, devices, [devices] {
        devices->sendInput(NRP_INPUT_RESET, NRP_KEY_NONE);
    });
    connect(input, &InputController::pressedKeysChanged, pressed, [pressed, input] {
        QStringList names;
        for (const QVariant &key : input->pressedKeys())
            names.append(keyName(static_cast<RemoteKeyCode>(key.toInt())));
        pressed->setText(names.isEmpty() ? tr("当前按下：无") : tr("当前按下：%1").arg(names.join(QStringLiteral(" + "))));
    });
    resize(1100, 610);
}

QString MainWindow::keypadError() const
{
    QStringList messages;
    for (const auto &error : m_keypad->errors())
        messages.append(error.toString());
    return messages.join(QLatin1Char('\n'));
}

}
