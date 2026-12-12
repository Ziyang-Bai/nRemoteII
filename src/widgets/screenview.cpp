// SPDX-License-Identifier: GPL-3.0-only
#include "screenview.h"

#include <QMouseEvent>
#include <QPainter>

#include <algorithm>

namespace nremote {
namespace {

constexpr int frameWidth = 320;
constexpr int frameHeight = 240;

}

ScreenView::ScreenView(QWidget* parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMinimumSize(minimumSizeHint());
}

bool ScreenView::setFrame(const QImage& frame)
{
    if (frame.isNull() || frame.size() != QSize(frameWidth, frameHeight)) {
        return false;
    }

    m_frame = frame;
    update();
    emit frameChanged();
    return true;
}

void ScreenView::clearFrame()
{
    if (m_frame.isNull()) {
        return;
    }

    releasePointer();
    m_frame = {};
    update();
    emit frameChanged();
}

const QImage& ScreenView::frame() const
{
    return m_frame;
}

void ScreenView::setSmoothing(bool smoothing)
{
    if (m_smoothing == smoothing) {
        return;
    }

    m_smoothing = smoothing;
    update();
}

bool ScreenView::smoothing() const
{
    return m_smoothing;
}

void ScreenView::setScaleFactor(int factor)
{
    if (factor < 0 || factor > QWIDGETSIZE_MAX / frameWidth || factor == m_scaleFactor) {
        return;
    }

    m_scaleFactor = factor;
    setMinimumSize(minimumSizeHint());
    updateGeometry();
    update();
}

int ScreenView::scaleFactor() const
{
    return m_scaleFactor;
}

QSize ScreenView::sizeHint() const
{
    return minimumSizeHint();
}

QSize ScreenView::minimumSizeHint() const
{
    const int factor = std::max(1, m_scaleFactor);
    return QSize(frameWidth * factor, frameHeight * factor);
}

QRect ScreenView::frameRect() const
{
    const int factor = m_scaleFactor > 0
        ? m_scaleFactor
        : std::max(1, std::min(width() / frameWidth, height() / frameHeight));
    const QSize size(frameWidth * factor, frameHeight * factor);
    return QRect(QPoint((width() - size.width()) / 2, (height() - size.height()) / 2), size);
}

bool ScreenView::mapPointer(QMouseEvent* event)
{
    if (m_frame.isNull() || !hasMouseTracking())
        return false;
    const auto target = frameRect();
    const auto pos = event->position();
    if (!m_pressed && (pos.x() < target.x() || pos.x() >= target.x() + target.width()
        || pos.y() < target.y() || pos.y() >= target.y() + target.height()))
        return false;
    const int scale = target.width() / frameWidth;
    m_position = QPoint(std::clamp(int((pos.x() - target.x()) / scale), 0, frameWidth - 1),
                        std::clamp(int((pos.y() - target.y()) / scale), 0, frameHeight - 1));
    return true;
}

void ScreenView::mouseMoveEvent(QMouseEvent* event)
{
    if (mapPointer(event))
        emit pointerMoved(m_position);
}

void ScreenView::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && mapPointer(event)) {
        m_pressed = true;
        emit pointerPressed(m_position);
    }
}

void ScreenView::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && m_pressed) {
        mapPointer(event);
        releasePointer();
    }
}

void ScreenView::releasePointer()
{
    if (m_pressed) {
        m_pressed = false;
        emit pointerReleased(m_position);
    }
}

void ScreenView::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::ActivationChange && !isActiveWindow())
        releasePointer();
    QWidget::changeEvent(event);
}

void ScreenView::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), Qt::black);
    if (m_frame.isNull()) {
        return;
    }

    const auto target = frameRect();

    painter.setRenderHint(QPainter::SmoothPixmapTransform, m_smoothing);
    painter.drawImage(target, m_frame, QRect(0, 0, frameWidth, frameHeight));
}

}
