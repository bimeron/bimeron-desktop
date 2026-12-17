#pragma once

#include "ControlServerIdentity.h"
#include "MsiUpdateWire.h"
#include "MsiOriginExit.h"
#include "../packaging/windows/installer-preflight-digest.h"
#include <QDeadlineTimer>
#include <QLocalSocket>
#include <QMessageBox>
#include <QSettings>
#include <QLockFile>
#include <QStandardPaths>
#include <QDir>
#include <QUuid>

namespace MsiGuiConsent {
inline QJsonObject exchange(QLocalSocket &socket, const QByteArray &request) {
    if (request.isEmpty() || socket.state() != QLocalSocket::ConnectedState ||
        socket.bytesAvailable() || socket.bytesToWrite()) return {};
    QDeadlineTimer deadline(10000, Qt::PreciseTimer);
    if (socket.write(request) != request.size()) return {};
    while (socket.bytesToWrite())
        if (deadline.hasExpired() || !socket.waitForBytesWritten(int(deadline.remainingTime()))) return {};
    QByteArray reply;
    while (!deadline.hasExpired()) {
        if (!socket.bytesAvailable() && !socket.waitForReadyRead(int(deadline.remainingTime()))) return {};
        reply += socket.read(65537 - reply.size());
        if (reply.size() > 65536 || socket.bytesAvailable()) return {};
        if (!reply.contains('\n')) continue;
        if (!reply.endsWith('\n') || reply.count('\n') != 1 || !reply.isValidUtf8()) return {};
        const auto object = QJsonDocument::fromJson(reply).object();
        // All permitted response strings are protocol identifiers, hashes or release versions.
        if (reply.count(':') != object.size() + object.value("consent_target").toObject().size()) return {};
        return object;
    }
    return {};
}

inline quint32 connectSource(QLocalSocket &socket) {
    using namespace ControlServerIdentity;
    auto raw = CreateFileW(LR"(\\.\pipe\Bimeron.Core.MsiUpdate.V1)", 0x12019b, 0, nullptr, OPEN_EXISTING,
                           FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
    if (raw == INVALID_HANDLE_VALUE) return 0;
    InstallerPreflight::FileHandle held(raw);
    const auto observed = observePipe(quintptr(raw), Endpoint::Service);
    if (serviceTrust(observed, 0) != ServiceTrust::Trusted) return 0;
    if (!socket.setSocketDescriptor(qintptr(raw), QLocalSocket::ConnectedState, QIODevice::ReadWrite)) return 0;
    held.release();
    socket.setReadBufferSize(65537);
    return observed.serverProcess;
}

inline bool restartOrigin(const QString &operation, const QString &instance, bool rejoin, QLocalSocket *retained = nullptr) {
    using namespace ControlServerIdentity;
    if (!lowerHex(operation, 32) || !lowerHex(instance, 32)) return false;
    if (rejoin != bool(retained)) return false;
    QLocalSocket temporary;
    QLocalSocket &socket = retained ? *retained : temporary;
    const auto server = connectSource(socket);
    if (!server) return false;
    const auto id = QUuid::createUuid().toString(QUuid::Id128);
    QJsonObject req{{"contract", 1}, {"operation_id", operation}, {"source_instance", instance},
        {"command", rejoin ? "rejoin_msi_origin" : "restart_msi_origin"}, {"id", id}, {"payload", QJsonObject{}}};
    const auto reply = exchange(socket, QJsonDocument(req).toJson(QJsonDocument::Compact) + '\n');
    const QJsonObject expected{{"contract", 1}, {"id", id}, {"operation_id", operation},
        {"source_instance", instance}, {"msi_outcome", "not_started"},
        {"core_phase", rejoin ? "origin_enrolled" : "ready_to_exit"}};
    if (reply != expected) return false;
    if (rejoin) return true;
    if (socket.state() != QLocalSocket::ConnectedState || socket.bytesAvailable() ||
        serviceTrust(observePipe(quintptr(socket.socketDescriptor()), Endpoint::Service), server) != ServiceTrust::Trusted)
        return false;
    req["command"] = "ack_msi_origin_exit";
    req["id"] = QUuid::createUuid().toString(QUuid::Id128);
    const auto ack = QJsonDocument(req).toJson(QJsonDocument::Compact) + '\n';
    return MsiOriginExit::send(socket, ack);
}

inline QString formatHistoryReply(const QJsonObject &reply, const QString &id,
                                  const QString &operation, const QString &instance) {
    const auto unknown = QObject::tr("Core update outcome unknown");
    if (reply.size() != 6 || reply.value("contract") != QJsonValue(1) || reply.value("id") != id ||
        reply.value("operation_id") != operation || reply.value("source_instance") != instance) return unknown;
    const QString outcome = reply.value("msi_outcome").toString(), phase = reply.value("core_phase").toString();
    const bool known = (outcome == "unknown" && phase == "recovery") ||
        ((outcome == "terminal_failure" || outcome == "unverifiable_final") && phase == "blocked") ||
        (outcome == "terminal_success" && (phase == "recovery" || phase == "applied" || phase == "rolled_back"));
    if (!known) return unknown;
    return QObject::tr("Recorded MSI outcome: %1. Recorded Core phase: %2.").arg(outcome, phase);
}

inline QString history(const QString &operation, const QString &instance) {
    using namespace ControlServerIdentity;
    const auto unknown = QObject::tr("Core update outcome unknown");
    if (!lowerHex(operation, 32) || !lowerHex(instance, 32)) return unknown;
    QLocalSocket socket;
    if (!connectSource(socket)) return unknown;
    const QString id = QUuid::createUuid().toString(QUuid::Id128);
    const QJsonObject request{{"contract", 1}, {"command", "query_msi_core_update_history"},
        {"id", id}, {"operation_id", operation}, {"source_instance", instance}, {"payload", QJsonObject{}}};
    const auto reply = exchange(socket, QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
    return formatHistoryReply(reply, id, operation, instance);
}

#ifdef BIMERON_MSI_CONSENT_TEST
quint32 connectTestSource(QLocalSocket &socket);
#endif

inline QString prompt(QWidget *parent, const QString &operation, const QString &instance) {
    using namespace ControlServerIdentity;
    const auto unknown = QObject::tr("Core update outcome unknown");
    QLocalSocket socket;
#ifdef BIMERON_MSI_CONSENT_TEST
    const auto server = connectTestSource(socket);
#else
    const auto server = connectSource(socket);
#endif
    if (!server) return unknown;
    const auto queryId = QUuid::createUuid().toString(QUuid::Id128);
    const auto query = exchange(socket, MsiUpdateWire::guiFrame(MsiUpdateWire::GuiRequest::Query, queryId, operation, instance, false));
    auto matches = [&](const QJsonObject &reply, const QString &id) {
        return reply.value("contract") == QJsonValue(1) && reply.value("id") == id &&
               reply.value("source_instance") == instance && reply.value("operation_id") == operation;
    };
    const auto target = query.value("consent_target").toObject();
    const auto digest = target.value("target_core_sha256").toString();
    const auto version = target.value("target_core_version").toString();
    static const QRegularExpression release(QStringLiteral(R"(\A[0-9a-zA-Z][0-9a-zA-Z.+-]{0,95}\z)"));
    if (query.size() != 7 || !matches(query, queryId) || query.value("msi_outcome") != "terminal_success" ||
        query.value("core_phase") != "eligible" || target.size() != 2 || !lowerHex(digest, 64) ||
        !release.match(version).hasMatch()) return QObject::tr("No verified Core update is available for confirmation");
    const QString stateDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (stateDir.isEmpty() || !QDir().mkpath(stateDir)) return unknown;
    QLockFile lock(QDir(stateDir).filePath("msi-apply-" + operation + ".lock"));
    if (!lock.tryLock(0)) return unknown;
    QSettings sent(QDir(stateDir).filePath("msi-apply.ini"), QSettings::IniFormat);
    sent.sync();
    if (sent.status() != QSettings::NoError || sent.contains(operation)) return unknown;
    QMessageBox box(QMessageBox::Question, QObject::tr("Confirm Core update"),
                    QObject::tr("Install Core %1?\nSHA-256: %2\nOperation: %3").arg(version, digest, operation),
                    QMessageBox::Yes | QMessageBox::No, parent);
    box.setTextFormat(Qt::PlainText);
    box.setDefaultButton(QMessageBox::No);
    if (box.exec() != QMessageBox::Yes) return QObject::tr("Core update canceled");
    if (socket.state() != QLocalSocket::ConnectedState ||
        serviceTrust(observePipe(quintptr(socket.socketDescriptor()), Endpoint::Service), server) != ServiceTrust::Trusted)
        return unknown;
    const auto id = QUuid::createUuid().toString(QUuid::Id128);
    sent.setValue(operation, digest);
    sent.sync();
    if (sent.status() != QSettings::NoError) return unknown;
    const auto result = exchange(socket, MsiUpdateWire::guiFrame(MsiUpdateWire::GuiRequest::Apply, id, operation, instance, true, digest));
    if (result.size() != 6 || !matches(result, id) || result.value("msi_outcome") != "terminal_success") return unknown;
    const auto phase = result.value("core_phase").toString();
    if (!QStringList{"claimed", "applying", "applied", "rolled_back", "recovery"}.contains(phase)) return unknown;
    return QObject::tr("Core update phase: %1").arg(phase);
}
}
