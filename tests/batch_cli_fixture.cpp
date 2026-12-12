// SPDX-License-Identifier: GPL-3.0-only
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>
#include <QThread>

#include <limits>

namespace {

void report(const QString &event, QJsonObject details = {})
{
    details.insert(QStringLiteral("event"), event);
    details.insert(QStringLiteral("time"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    QTextStream(stdout) << QJsonDocument(details).toJson(QJsonDocument::Compact) << Qt::endl;
}

QJsonObject agentJson(qint64 invocation, bool complete)
{
    return {{QStringLiteral("osId"), 0x04000532},
            {QStringLiteral("ndlessRevision"), 2020},
            {QStringLiteral("hardwareSubtype"), 3},
            {QStringLiteral("requests"), invocation * 100 + (complete ? 10 : 0)},
            {QStringLiteral("responses"), invocation * 100 + (complete ? 10 : 0)},
            {QStringLiteral("uptimeSeconds"), invocation * 10 + (complete ? 1 : 0)},
            {QStringLiteral("agentBuild"), 0x00030003}};
}

}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCommandLineParser parser;
    parser.addOptions({
        {QStringLiteral("list"), QStringLiteral("List fixture devices")},
        {QStringLiteral("probe"), QStringLiteral("Probe fixture Agent")},
        {QStringLiteral("soak-seconds"), QStringLiteral("Soak duration"), QStringLiteral("seconds")},
        {QStringLiteral("interval-ms"), QStringLiteral("PING interval"), QStringLiteral("milliseconds"), QStringLiteral("1000")},
        {QStringLiteral("backend"), QStringLiteral("usb or navnet"), QStringLiteral("backend"), QStringLiteral("navnet")}
    });
    parser.process(app);
    const bool list = parser.isSet(QStringLiteral("list"));
    const bool probe = parser.isSet(QStringLiteral("probe"));
    const bool soak = parser.isSet(QStringLiteral("soak-seconds"));
    const QString backend = parser.value(QStringLiteral("backend"));
    bool secondsOk = false;
    const qint64 seconds = parser.value(QStringLiteral("soak-seconds")).toLongLong(&secondsOk);
    bool intervalOk = false;
    const int interval = parser.value(QStringLiteral("interval-ms")).toInt(&intervalOk);
    if (int(list) + int(probe) + int(soak) != 1
        || (backend != QStringLiteral("usb") && backend != QStringLiteral("navnet"))
        || (soak && (!secondsOk || seconds <= 0 || seconds > std::numeric_limits<qint64>::max() / 1000
                     || !intervalOk || interval <= 0))) {
        report(QStringLiteral("error"), {{QStringLiteral("message"), QStringLiteral("Invalid fixture arguments")}});
        return 2;
    }

    const QString mode = qEnvironmentVariable("NREMOTE_BATCH_FIXTURE_MODE");
    if (mode != QStringLiteral("success") && mode != QStringLiteral("nonzero_exit")
        && mode != QStringLiteral("missing_completion") && mode != QStringLiteral("error_event")
        && mode != QStringLiteral("short_duration")) {
        report(QStringLiteral("error"), {{QStringLiteral("message"), QStringLiteral("Invalid fixture mode")}});
        return 2;
    }
    const QString statePath = qEnvironmentVariable("NREMOTE_BATCH_FIXTURE_STATE");
    QFile state(statePath);
    if (statePath.isEmpty() || !state.open(QIODevice::ReadWrite)) {
        report(QStringLiteral("error"), {{QStringLiteral("message"), QStringLiteral("Cannot open fixture state")}});
        return 2;
    }
    const QByteArray previous = state.readAll().trimmed();
    bool countOk = false;
    const qint64 count = previous.toLongLong(&countOk);
    if (!previous.isEmpty() && (!countOk || count < 0)) {
        report(QStringLiteral("error"), {{QStringLiteral("message"), QStringLiteral("Invalid fixture state")}});
        return 2;
    }
    const qint64 invocation = previous.isEmpty() ? 1 : count + 1;
    const QByteArray next = QByteArray::number(invocation);
    if (!state.resize(0) || !state.seek(0) || state.write(next) != next.size() || !state.flush()) {
        report(QStringLiteral("error"), {{QStringLiteral("message"), QStringLiteral("Cannot save fixture state")}});
        return 2;
    }
    state.close();

    QTextStream(stdout) << "fixture diagnostic" << Qt::endl;
    QTextStream(stderr) << "fixture stderr diagnostic" << Qt::endl;
    if (list) {
        const QJsonObject device{{QStringLiteral("name"), QStringLiteral("TI-Nspire CX II fixture")},
                                 {QStringLiteral("instanceId"), QStringLiteral("fixture-device")},
                                 {QStringLiteral("interfacePath"), QStringLiteral("fixture-interface")},
                                 {QStringLiteral("vendorId"), 0x0451},
                                 {QStringLiteral("productId"), 0xe022},
                                 {QStringLiteral("driver"), QStringLiteral("WinUSB")},
                                 {QStringLiteral("winUsbBound"), true},
                                 {QStringLiteral("diagnostic"), QString()},
                                 {QStringLiteral("errorCode"), 0},
                                 {QStringLiteral("deviceDescriptor"), QString()},
                                 {QStringLiteral("configurations"), QJsonArray{}}};
        report(QStringLiteral("usb_devices"), {{QStringLiteral("devices"), QJsonArray{device}}});
        return 0;
    }

    report(QStringLiteral("agent_hello"), {{QStringLiteral("backend"), backend},
           {QStringLiteral("version"), 1}, {QStringLiteral("frameCapacity"), 240},
           {QStringLiteral("messageCapacity"), 4096}, {QStringLiteral("sessionNonce"), invocation},
           {QStringLiteral("device"), agentJson(invocation, false)}});
    for (const int size : {0, 8, 32, 212, 4096})
        report(QStringLiteral("probe_pong"), {{QStringLiteral("bytes"), size}, {QStringLiteral("elapsedMs"), 0}});

    qint64 elapsedMs = 1;
    if (soak) {
        QElapsedTimer elapsed;
        elapsed.start();
        const qint64 duration = seconds * 1000;
        for (;;) {
            const qint64 remaining = duration - elapsed.elapsed();
            if (remaining <= 0)
                break;
            QThread::msleep(static_cast<unsigned long>(qMin<qint64>(remaining, 1000)));
        }
        elapsedMs = elapsed.elapsed();
        if (invocation == 6 && mode == QStringLiteral("short_duration"))
            elapsedMs = duration - 1;
    }
    if (invocation == 4 && mode == QStringLiteral("error_event"))
        report(QStringLiteral("error"), {{QStringLiteral("message"), QStringLiteral("Fixture session failure")}});
    if (invocation != 4 || mode != QStringLiteral("missing_completion"))
        report(soak ? QStringLiteral("soak_complete") : QStringLiteral("probe_complete"),
               {{QStringLiteral("elapsedMs"), elapsedMs}, {QStringLiteral("pings"), soak ? 8 : 5},
                {QStringLiteral("device"), agentJson(invocation, true)}});
    return invocation == 4 && mode == QStringLiteral("nonzero_exit") ? 7 : 0;
}
