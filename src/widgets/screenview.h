// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QImage>
#include <QWidget>

namespace nremote {

class ScreenView : public QWidget
{
    Q_OBJECT

public:
    explicit ScreenView(QWidget* parent = nullptr);

    bool setFrame(const QImage& frame);
    void clearFrame();
    void releasePointer();
    const QImage& frame() const;

    void setSmoothing(bool smoothing);
    bool smoothing() const;

    void setScaleFactor(int factor);
    int scaleFactor() const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void frameChanged();
    void pointerMoved(QPoint position);
    void pointerPressed(QPoint position);
    void pointerReleased(QPoint position);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    QRect frameRect() const;
    bool mapPointer(QMouseEvent* event);

    QPoint m_position;
    bool m_pressed = false;
    QImage m_frame;
    bool m_smoothing = false;
    int m_scaleFactor = 0;
};

}
