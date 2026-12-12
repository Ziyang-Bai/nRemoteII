// SPDX-License-Identifier: GPL-3.0-only
#include "../device/ni_status.h"

#include <QtTest>

class NiStatusTest : public QObject {
    Q_OBJECT

private slots:
    void statusClassification_data()
    {
        QTest::addColumn<int>("status");
        QTest::addColumn<bool>("success");
        QTest::newRow("registration-success-one") << 1 << true;
        QTest::newRow("success-zero") << 0 << true;
        QTest::newRow("invalid-channel") << -257 << false;
        QTest::newRow("incomplete-transaction") << -258 << false;
        QTest::newRow("busy") << -269 << false;
        QTest::newRow("signed-minimum") << -32768 << false;
        QTest::newRow("signed-maximum") << 32767 << true;
    }

    void statusClassification()
    {
        QFETCH(int, status);
        QFETCH(bool, success);
        QCOMPARE(nremote::niSucceeded(static_cast<int16_t>(status)), success);
    }
};

QTEST_GUILESS_MAIN(NiStatusTest)
#include "tst_nistatus.moc"
