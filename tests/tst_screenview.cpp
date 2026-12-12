// SPDX-License-Identifier: GPL-3.0-only
#include "widgets/screenview.h"

#include <QApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QSignalSpy>
#include <QTest>

using nremote::ScreenView;

namespace {

QImage render(ScreenView& view)
{
    QImage image(view.size(), QImage::Format_RGB32);
    image.fill(Qt::magenta);
    view.render(&image);
    return image;
}

QImage coloredFrame()
{
    QImage frame(320, 240, QImage::Format_RGB32);
    frame.fill(Qt::red);
    {
        QPainter painter(&frame);
        painter.fillRect(160, 0, 160, 120, Qt::green);
        painter.fillRect(0, 120, 160, 120, Qt::blue);
        painter.fillRect(160, 120, 160, 120, Qt::yellow);
    }
    frame.setPixelColor(1, 1, Qt::white);
    return frame;
}

}

class ScreenViewTest : public QObject
{
    Q_OBJECT

private slots:
    void emptyFrame();
    void frames();
    void clearFrame();
    void integerFit_data();
    void integerFit();
    void fixedFactorGeometry();
    void pointerMapping();
    void smoothing();
};

void ScreenViewTest::emptyFrame()
{
    ScreenView view;
    view.resize(500, 400);
    const QImage image = render(view);

    QVERIFY(view.frame().isNull());
    QCOMPARE(image.pixelColor(0, 0), QColor(Qt::black));
    QCOMPARE(image.pixelColor(250, 200), QColor(Qt::black));
    QCOMPARE(image.pixelColor(499, 399), QColor(Qt::black));
}

void ScreenViewTest::frames()
{
    ScreenView view;
    QSignalSpy changed(&view, &ScreenView::frameChanged);
    QVERIFY(!view.setFrame(QImage()));
    QCOMPARE(changed.count(), 0);

    QImage frame(320, 240, QImage::Format_RGB32);
    frame.fill(Qt::red);
    QVERIFY(view.setFrame(frame));
    QCOMPARE(view.frame(), frame);
    QCOMPARE(changed.count(), 1);
    QVERIFY(view.setFrame(frame));
    QCOMPARE(changed.count(), 2);

    QVERIFY(!view.setFrame(QImage()));
    QVERIFY(!view.setFrame(QImage(319, 240, QImage::Format_RGB32)));
    QVERIFY(!view.setFrame(QImage(320, 239, QImage::Format_RGB32)));
    QCOMPARE(view.frame(), frame);
    QCOMPARE(changed.count(), 2);

    frame.fill(Qt::blue);
    view.resize(320, 240);
    const QImage image = render(view);
    QCOMPARE(image.pixelColor(160, 120), QColor(Qt::red));
}

void ScreenViewTest::clearFrame()
{
    ScreenView view;
    view.resize(640, 480);
    QVERIFY(view.setFrame(coloredFrame()));
    view.clearFrame();
    QVERIFY(view.frame().isNull());
    const QImage image = render(view);
    QCOMPARE(image.pixelColor(0, 0), QColor(Qt::black));
    QCOMPARE(image.pixelColor(320, 240), QColor(Qt::black));
}

void ScreenViewTest::integerFit_data()
{
    QTest::addColumn<QSize>("size");
    QTest::addColumn<QRect>("target");

    QTest::newRow("native") << QSize(320, 240) << QRect(0, 0, 320, 240);
    QTest::newRow("two-times") << QSize(800, 600) << QRect(80, 60, 640, 480);
    QTest::newRow("wide") << QSize(1000, 500) << QRect(180, 10, 640, 480);
    QTest::newRow("portrait") << QSize(500, 1000) << QRect(90, 380, 320, 240);
    QTest::newRow("odd") << QSize(1001, 501) << QRect(180, 10, 640, 480);
}

void ScreenViewTest::integerFit()
{
    QFETCH(QSize, size);
    QFETCH(QRect, target);

    ScreenView view;
    QVERIFY(view.setFrame(coloredFrame()));
    view.resize(size);
    const QImage image = render(view);
    const int factor = target.width() / 320;

    QCOMPARE(image.pixelColor(target.topLeft()), QColor(Qt::red));
    QCOMPARE(image.pixelColor(target.topRight()), QColor(Qt::green));
    QCOMPARE(image.pixelColor(target.bottomLeft()), QColor(Qt::blue));
    QCOMPARE(image.pixelColor(target.bottomRight()), QColor(Qt::yellow));
    QCOMPARE(image.pixelColor(target.left() + 160 * factor - 1, target.top()), QColor(Qt::red));
    QCOMPARE(image.pixelColor(target.left() + 160 * factor, target.top()), QColor(Qt::green));
    QCOMPARE(image.pixelColor(target.left(), target.top() + 120 * factor - 1), QColor(Qt::red));
    QCOMPARE(image.pixelColor(target.left(), target.top() + 120 * factor), QColor(Qt::blue));

    for (int y = 0; y < factor; ++y) {
        for (int x = 0; x < factor; ++x) {
            QCOMPARE(image.pixelColor(target.left() + factor + x, target.top() + factor + y),
                QColor(Qt::white));
        }
    }
    QCOMPARE(image.pixelColor(target.left() + factor - 1, target.top() + factor), QColor(Qt::red));
    QCOMPARE(image.pixelColor(target.left() + 2 * factor, target.top() + factor), QColor(Qt::red));

    if (target.left() > 0) {
        QCOMPARE(image.pixelColor(target.left() - 1, target.center().y()), QColor(Qt::black));
    }
    if (target.right() < image.width() - 1) {
        QCOMPARE(image.pixelColor(target.right() + 1, target.center().y()), QColor(Qt::black));
    }
    if (target.top() > 0) {
        QCOMPARE(image.pixelColor(target.center().x(), target.top() - 1), QColor(Qt::black));
    }
    if (target.bottom() < image.height() - 1) {
        QCOMPARE(image.pixelColor(target.center().x(), target.bottom() + 1), QColor(Qt::black));
    }
}

void ScreenViewTest::fixedFactorGeometry()
{
    ScreenView view;
    QImage frame(320, 240, QImage::Format_RGB32);
    frame.fill(Qt::red);
    QVERIFY(view.setFrame(frame));

    view.setScaleFactor(2);
    QCOMPARE(view.scaleFactor(), 2);
    QCOMPARE(view.minimumSize(), QSize(640, 480));
    QCOMPARE(view.minimumSizeHint(), QSize(640, 480));
    QCOMPARE(view.sizeHint(), QSize(640, 480));
    view.resize(320, 240);
    QCOMPARE(view.size(), QSize(640, 480));

    view.resize(1000, 800);
    QImage image = render(view);
    QCOMPARE(image.pixelColor(179, 400), QColor(Qt::black));
    QCOMPARE(image.pixelColor(180, 160), QColor(Qt::red));
    QCOMPARE(image.pixelColor(819, 639), QColor(Qt::red));
    QCOMPARE(image.pixelColor(820, 400), QColor(Qt::black));
    QCOMPARE(image.pixelColor(500, 159), QColor(Qt::black));
    QCOMPARE(image.pixelColor(500, 640), QColor(Qt::black));

    view.setScaleFactor(1);
    QCOMPARE(view.minimumSize(), QSize(320, 240));
    QCOMPARE(view.sizeHint(), QSize(320, 240));
    image = render(view);
    QCOMPARE(image.pixelColor(339, 400), QColor(Qt::black));
    QCOMPARE(image.pixelColor(340, 280), QColor(Qt::red));
    QCOMPARE(image.pixelColor(659, 519), QColor(Qt::red));
    QCOMPARE(image.pixelColor(660, 400), QColor(Qt::black));

    view.setScaleFactor(0);
    QCOMPARE(view.scaleFactor(), 0);
    QCOMPARE(view.minimumSize(), QSize(320, 240));
    QCOMPARE(view.minimumSizeHint(), QSize(320, 240));
    image = render(view);
    QCOMPARE(image.pixelColor(19, 400), QColor(Qt::black));
    QCOMPARE(image.pixelColor(20, 40), QColor(Qt::red));
    QCOMPARE(image.pixelColor(979, 759), QColor(Qt::red));
    QCOMPARE(image.pixelColor(980, 400), QColor(Qt::black));
}

void ScreenViewTest::pointerMapping()
{
    ScreenView view;
    view.resize(800, 600);
    QSignalSpy down(&view, &ScreenView::pointerPressed);
    QSignalSpy up(&view, &ScreenView::pointerReleased);
    QSignalSpy move(&view, &ScreenView::pointerMoved);
    QTest::mouseClick(&view, Qt::LeftButton, {}, {90, 70});
    QVERIFY(view.setFrame(coloredFrame()));
    QTest::mouseClick(&view, Qt::LeftButton, {}, {90, 70});
    view.setMouseTracking(true);
    QTest::mouseClick(&view, Qt::LeftButton, {}, {79, 80});
    QTest::mouseClick(&view, Qt::LeftButton, {}, {720, 80});
    QTest::mouseClick(&view, Qt::RightButton, {}, {90, 70});
    QCOMPARE(down.count(), 0);
    QCOMPARE(up.count(), 0);
    QTest::mousePress(&view, Qt::LeftButton, {}, {81, 61});
    QCOMPARE(down.takeFirst().first().toPoint(), QPoint(0, 0));
    QMouseEvent drag(QEvent::MouseMove, QPointF(401, 301), QPointF(), Qt::NoButton, Qt::LeftButton, {});
    QApplication::sendEvent(&view, &drag);
    QCOMPARE(move.takeFirst().first().toPoint(), QPoint(160, 120));
    QTest::mouseRelease(&view, Qt::LeftButton, {}, {755, 570});
    QCOMPARE(up.takeFirst().first().toPoint(), QPoint(319, 239));
    view.setScaleFactor(1);
    QTest::mousePress(&view, Qt::LeftButton, {}, {251, 210});
    view.clearFrame();
    QTest::mouseRelease(&view, Qt::LeftButton, {}, {300, 220});
    QCOMPARE(up.count(), 1);
    QCOMPARE(up.first().first().toPoint(), QPoint(11, 30));
}

void ScreenViewTest::smoothing()
{
    ScreenView view;
    QImage frame(320, 240, QImage::Format_RGB32);
    frame.fill(Qt::black);
    {
        QPainter painter(&frame);
        painter.fillRect(160, 0, 160, 240, Qt::white);
    }
    QVERIFY(view.setFrame(frame));
    view.setScaleFactor(2);
    view.resize(640, 480);

    QImage image = render(view);
    QCOMPARE(image.pixelColor(319, 240), QColor(Qt::black));
    QCOMPARE(image.pixelColor(320, 240), QColor(Qt::white));

    view.setSmoothing(true);
    QVERIFY(view.smoothing());
    image = render(view);
    QVERIFY(image.pixelColor(319, 240).red() > 0);
    QVERIFY(image.pixelColor(319, 240).red() < 255);
    QVERIFY(image.pixelColor(320, 240).red() > 0);
    QVERIFY(image.pixelColor(320, 240).red() < 255);
    QCOMPARE(image.pixelColor(100, 240), QColor(Qt::black));
    QCOMPARE(image.pixelColor(540, 240), QColor(Qt::white));

    view.setSmoothing(false);
    QVERIFY(!view.smoothing());
    image = render(view);
    QCOMPARE(image.pixelColor(319, 240), QColor(Qt::black));
    QCOMPARE(image.pixelColor(320, 240), QColor(Qt::white));
}

QTEST_MAIN(ScreenViewTest)
#include "tst_screenview.moc"
