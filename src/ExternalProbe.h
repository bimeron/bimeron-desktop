#pragma once

#include "RoutingCompatibility.h"
#include <QProcess>

namespace ExternalProbe {
inline bool present(const QString &text) {
    return !routingSectionValue(text, "Interface", "ExternalProbe").isNull();
}

inline bool supported(const QJsonObject &runtime, const QString &executable) {
    if (runtime.value("external_probe_contract").toInt() != 1 || executable.isEmpty()) return false;
    QProcess cli;
    cli.start(executable, {"capabilities"});
    if (!cli.waitForFinished(2000) || cli.exitStatus() != QProcess::NormalExit || cli.exitCode() != 0)
        return false;
    const auto reply = cli.readAllStandardOutput();
    return reply.size() <= 16384 && QJsonDocument::fromJson(reply).object().value("external_probe_contract").toInt() == 1;
}

inline bool requiresUpgrade(const QString &profile, const QJsonObject &runtime, const QString &executable) {
    return present(profile) && !supported(runtime, executable);
}
}
