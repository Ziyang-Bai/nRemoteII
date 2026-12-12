// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QMainWindow>

namespace nremote {

class ScreenView;
class VirtualKeypad;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    QString keypadError() const;

private:
    ScreenView *m_screen;
    VirtualKeypad *m_keypad;
};

}
