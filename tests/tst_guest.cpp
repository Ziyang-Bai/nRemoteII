// SPDX-License-Identifier: GPL-3.0-only
#include "../device/guest.h"
#include "../device/launch_request.h"
#include "../device/portrait.h"
#include "../device/refresh.h"
#include "../device/sdk_bindings.h"

#include <QtTest>
#include <array>
#include <vector>

class GuestTest : public QObject {
    Q_OBJECT

private slots:
    void portraitScanout()
    {
        std::vector<uint16_t> panel(NRP_PIXELS), frame(NRP_PIXELS);
        panel[0] = 0xf800;
        panel[239] = 0x001f;
        panel[240] = 0x07e0;
        panel.back() = 0x1234;
        nremote::capturePortrait(frame.data(), panel.data(), false);
        QCOMPARE(frame[239 * 320], 0xf800);
        QCOMPARE(frame[0], 0x001f);
        QCOMPARE(frame[239 * 320 + 1], 0x07e0);
        QCOMPARE(frame[319], 0x1234);
        nremote::capturePortrait(frame.data(), panel.data(), true);
        QCOMPARE(frame[239 * 320], 0x001f);
        QCOMPARE(frame[0], 0xf800);
        QCOMPARE(frame[239 * 320 + 1], 0x07e0);
    }

    void launchQueue()
    {
        nremote::LaunchRequest launch{};
        auto send = [&](const QByteArray &path, bool running = false) {
            return launch.request(reinterpret_cast<const uint8_t *>(path.constData()), path.size(), running);
        };
        QCOMPARE(send("/Apps/game.tns"), NRP_LAUNCH_CLOSED);
        launch.status = NRP_LAUNCH_READY;
        for (const auto &path : {"App.tns", "/a//b.tns", "/./b.tns", "/a/../b.tns",
                                 "/a\\b.tns", "/.tns", "/a.gba", "/a:/b.tns"})
            QCOMPARE(send(path), NRP_LAUNCH_INVALID);
        QCOMPARE(send(QByteArray("/a\0b.tns", 8)), NRP_LAUNCH_INVALID);
        const QByteArray longest = "/" + QByteArray(sizeof(launch.path) - sizeof("/documents") - 5, 'a') + ".TNS";
        QCOMPARE(send("/a" + longest.mid(1)), NRP_LAUNCH_INVALID);
        QCOMPARE(send({}), NRP_LAUNCH_READY);
        QCOMPARE(send(longest), NRP_LAUNCH_QUEUED);
        QCOMPARE(send({}), NRP_LAUNCH_QUEUED);
        QCOMPARE(send("/Apps/second.tns"), NRP_LAUNCH_BUSY);
        QCOMPARE(send({}, true), NRP_LAUNCH_RUNNING);
        QCOMPARE(send("/Apps/second.tns", true), NRP_LAUNCH_BUSY);
        QCOMPARE(QByteArray(launch.path), "/documents" + longest);
        launch.status = NRP_LAUNCH_READY;
        QCOMPARE(send("/Apps/second.tns"), NRP_LAUNCH_QUEUED);
        QCOMPARE(QByteArray(launch.path), "/documents/Apps/second.tns");
    }

    void tapDuringSleep()
    {
        nremote::Guest guest{};
        guest.mode = nremote::Guest::Application;
        guest.apply(NRP_KEY_DOWN, NRP_KEY_DOWN_ARROW);
        guest.apply(NRP_KEY_UP, NRP_KEY_DOWN_ARROW);
        QVERIFY(!guest.pressed(NRP_KEY_UP_ARROW));
        QVERIFY(guest.pressed(NRP_KEY_DOWN_ARROW));
        QVERIFY(!guest.pressed(NRP_KEY_DOWN_ARROW));
        QVERIFY(!guest.any());
    }

    void tapAtEndOfPoll()
    {
        nremote::Guest guest{};
        guest.mode = nremote::Guest::Application;
        QVERIFY(!guest.pressed(NRP_KEY_ENTER));
        guest.apply(NRP_KEY_DOWN, NRP_KEY_ENTER);
        guest.apply(NRP_KEY_UP, NRP_KEY_ENTER);
        guest.finishPoll();
        QVERIFY(guest.pressed(NRP_KEY_ENTER));
        QVERIFY(!guest.pressed(NRP_KEY_ENTER));
    }

    void displayOwnership()
    {
        uint8_t timer[0x21]{};
        auto control = [](void *address, unsigned op) {
            auto *data = static_cast<uint8_t *>(address);
            data[0x20] = op == 5;
            ++data[0];
            return 0;
        };
        {
            nremote::RefreshPause inactive;
            QVERIFY(inactive.pause(timer, control));
        }
        QCOMPARE(timer[0], 0);
        timer[0x20] = 1;
        {
            nremote::RefreshPause active;
            QVERIFY(active.pause(timer, control));
            QCOMPARE(timer[0x20], 0);
        }
        QCOMPARE(timer[0x20], 1);
        QCOMPARE(timer[0], 2);
        {
            nremote::RefreshPause rejected;
            QVERIFY(!rejected.pause(timer, [](void *, unsigned) { return -1; }));
        }
        QCOMPARE(timer[0], 2);
    }

    void holdAndDisconnect()
    {
        nremote::Guest guest{};
        guest.mode = nremote::Guest::System;
        guest.apply(NRP_KEY_DOWN, NRP_KEY_ENTER);
        guest.mode = nremote::Guest::Application;
        QVERIFY(!guest.pressed(NRP_KEY_ENTER));
        guest.apply(NRP_KEY_DOWN, NRP_KEY_CONTROL);
        guest.apply(NRP_KEY_DOWN, NRP_KEY_A);
        guest.finishPoll();
        QVERIFY(guest.pressed(NRP_KEY_CONTROL));
        QVERIFY(guest.pressed(NRP_KEY_A));
        guest.apply(NRP_KEY_UP, NRP_KEY_A);
        QVERIFY(!guest.pressed(NRP_KEY_A));
        QVERIFY(guest.any());
        guest.pointer(NRP_POINTER_DOWN, 10, 50);
        QVERIFY(guest.pressed(NRP_KEY_CLICK));
        guest.reset();
        QVERIFY(!guest.contact);
        QVERIFY(!guest.any());
        QVERIFY(!guest.pressed(NRP_KEY_CLICK));
        QVERIFY(!guest.pressed(NRP_KEY_CONTROL));
    }

    void residentReferences()
    {
        std::array<uint32_t, 16> image{};
        auto *data = reinterpret_cast<uint8_t *>(image.data());
        auto *routine = image.data() + 12;
        routine[0] = 0xe92d4010;
        routine[1] = 0xef200005;
        routine[2] = 0xe8bd8010;
        QVERIFY(!nremote::sdkReferenced(data, sizeof(image), routine));
        image[0] = 0xeb00000a;
        QVERIFY(nremote::sdkReferenced(data, sizeof(image), routine));
        image[0] = 0xea00000a;
        QVERIFY(nremote::sdkReferenced(data, sizeof(image), routine));
        image[0] = uint32_t(uintptr_t(routine));
        QVERIFY(nremote::sdkReferenced(data, sizeof(image), routine));
        image[0] |= 1;
        QVERIFY(nremote::sdkReferenced(data, sizeof(image), routine));
        image[0] = 0xf816f000;
        QVERIFY(nremote::sdkReferenced(data, sizeof(image), routine));
        image[0] = 0xe816f000;
        QVERIFY(nremote::sdkReferenced(data, sizeof(image), routine));
        image[0] = 0;
        image[10] = 0xebfffff6;
        QVERIFY(nremote::sdkReferenced(data, sizeof(image), image.data() + 2));
        image[10] = 0;
        image[0] = 0xeb000009;
        QVERIFY(!nremote::sdkReferenced(data, sizeof(image), routine));
    }

    void unusedResidentStub()
    {
        std::array<std::array<uint32_t, 75>, 8> reference{};
        for (unsigned i = 0; i < reference.size(); ++i)
            reference[i][0] = 0xe92d4000u | i;
        nremote::SdkCalls sdk{
            uintptr_t(reference[0].data()), uintptr_t(reference[1].data()),
            uintptr_t(reference[2].data()), uintptr_t(reference[3].data()),
            uintptr_t(reference[4].data()), uintptr_t(reference[5].data()),
            uintptr_t(reference[6].data()), uintptr_t(reference[7].data())
        };
        const nremote::SdkCalls remote{0x1000, 0x1010, 0x1020, 0x1030, 0x1040, 0x1050, 0x1060, 0};
        const auto makeImage = [&] {
            std::array<uint32_t, 96> image{};
            memcpy(image.data() + 4, reference[0].data(), 116);
            memcpy(image.data() + 33, reference[6].data(), 192);
            memcpy(image.data() + 81, reference[7].data(), 12);
            return image;
        };
        auto image = makeImage();
        auto *data = reinterpret_cast<uint8_t *>(image.data());
        QVERIFY(nremote::bindSdk(data, sizeof(image), sdk, remote));
        QCOMPARE(image[4], 0xe51ff004u);
        QCOMPARE(image[5], 0x1000u);
        QCOMPARE(image[33], 0xe51ff004u);
        QCOMPARE(image[34], 0x1060u);
        QCOMPARE(image[81], reference[7][0]);
        image = makeImage();
        image[0] = 0xeb00004f;
        QVERIFY(!nremote::bindSdk(data, sizeof(image), sdk, remote));
        QCOMPARE(image[4], reference[0][0]);
        image = makeImage();
        image[0] = uint32_t(uintptr_t(image.data() + 81));
        QVERIFY(!nremote::bindSdk(data, sizeof(image), sdk, remote));
    }

    void rejectAmbiguousSdk()
    {
        uint32_t reference[] = {1, 0xeb000020, 2, 3};
        uint32_t image[] = {1, 0xeb000034, 2, 3, 1, 0xeb000021, 2, 3};
        const nremote::SdkRoutine routine{reference, sizeof(reference), {4}, {}};
        auto *data = reinterpret_cast<uint8_t *>(image);
        uint32_t *site;
        QVERIFY(!routine.locate(data, sizeof(image), site));
        image[5] = 0xea000021;
        QVERIFY(routine.locate(data, sizeof(image), site));
        QCOMPARE(site, &image[0]);
        QVERIFY(routine.locate(data, sizeof(reference) - 1, site));
        QVERIFY(!site);
    }
};

QTEST_GUILESS_MAIN(GuestTest)
#include "tst_guest.moc"
