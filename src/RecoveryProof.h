#pragma once

#include "ControlServerIdentity.h"
#include "BrokerPeer.h"
#include <QDeadlineTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QPointer>
#include <QSettings>
#include <utility>

namespace BrokerProof {
using namespace ControlServerIdentity;

// Qt keeps the last occurrence of a repeated key. Each discarded member
// removes at least one separator, including escaped or nested duplicate keys.
inline int separators(QByteArrayView bytes) {
    int count = 0;
    bool quoted = false, escaped = false;
    for (const char c : bytes) {
        if (escaped) escaped = false;
        else if (quoted && c == '\\') escaped = true;
        else if (c == '"') quoted = !quoted;
        else if (!quoted && c == ':') ++count;
    }
    return count;
}

inline QJsonObject frame(const QByteArray &wire, int limit = 256 * 1024) {
    if (wire.size() > limit || !wire.endsWith('\n') || wire.count('\n') != 1) return {};
    const auto doc = QJsonDocument::fromJson(wire);
    if (!doc.isObject() || separators(wire) != separators(doc.toJson(QJsonDocument::Compact))) return {};
    return doc.object();
}

inline bool eligible(const QJsonObject &r, const QJsonObject &consent) {
    const auto instance = consent.value("instance").toString();
    const auto cap = r.value("capabilities").toObject();
    const auto s = r.value("status").toObject();
    return consent.size() == 3 && consent.value("owner") == "system" && lowerHex(instance, 32)
        && lowerHex(consent.value("generation").toString(), 64)
        && r.value("version") == 1 && r.value("instance") == instance && !r.contains("error")
        && r.value("recovery_identity") == consent && cap.value("conditional_recovery_contract") == 1
        && cap.value("broker_image_proof") == 1 && s.value("KillSwitch") == "residual"
        && (s.value("State") == "disconnected" || s.value("State") == "failed")
        && s.value("Attempt").toInt(-1) >= 0 && !s.value("Since").toString().isEmpty()
        && s.value("LastError").isString() && s.value("LastError") != "dns_restore_unconfirmed"
        && s.value("LastError") != "dns_journal_pending_run_recover"
        && !s.contains("ResidualReason") && !s.contains("ResidualProfile") && !s.contains("ResidualGeneration")
        && (!s.contains("Session") || s.value("Session").toObject().value("active") == QJsonValue(false));
}

inline QByteArray proofRequest(const QString &id, const QString &nonce, const QJsonObject &consent) {
    if (!lowerHex(id, 32) || !lowerHex(nonce, 32)) return {};
    const QJsonObject request{{"version", 1}, {"command", "verify_recovery_broker"}, {"id", id},
        {"nonce", nonce}, {"instance", consent.value("instance")}, {"recovery_identity", consent}};
    const auto wire = QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n';
    return wire.size() <= 1024 ? wire : QByteArray{};
}

inline bool accepts(const QByteArray &wire, const QString &id, const QString &nonce,
                    const QJsonObject &consent, DWORD pid, const FileId &file) {
    const auto r = frame(wire);
    return r.size() == 11 && r.value("id") == id && r.value("nonce") == nonce
        && r.value("verified") == QJsonValue(true) && pid && r.value("broker_pid") == QJsonValue(qint64(pid))
        && r.value("capabilities").toObject().size() == 2 && eligible(r, consent)
        && lowerHex(file.volume, 16) && lowerHex(file.file, 32)
        && r.value("volume_serial") == file.volume && r.value("file_id") == file.file;
}

struct State {
    QJsonObject consent;
    QString instance, nonce;
    QPointer<QLocalSocket> pipe;
    HANDLE process, file;
    PipeObservation service;
    DWORD session;
    bool systemOwner;
    int writes = 0;
    bool dispatch = false;
};

// One pending read-only check. Never expose a dispatch or retry operation.
class Attempt final : public QObject {
    const State original;
    const DWORD pid;
    const FileId file;
    const qintptr descriptor;
    const QString id;
    QDeadlineTimer deadline{QDeadlineTimer::Forever};
    bool pending = false;
    const char *failure = "not_pending";
    bool connected = true;

    bool current(const State &now) const {
        DWORD guiSession = 0, peerSession = 0;
        return connected && now.session && now.session == original.session
            && ProcessIdToSessionId(GetCurrentProcessId(), &guiSession) && guiSession == now.session
            && ProcessIdToSessionId(pid, &peerSession) && peerSession == guiSession
            && now.systemOwner && !now.writes && now.consent == original.consent
            && now.instance == original.consent.value("instance")
            && now.nonce == original.nonce && now.process == original.process && now.file == original.file
            && now.pipe && now.pipe == original.pipe && now.dispatch == original.dispatch
            && now.pipe->isWritable() == original.dispatch
            && serviceTrust(now.service, original.service.serviceProcess) == ServiceTrust::Trusted
            && identify(now.file) == file && !file.file.isEmpty()
            && livePeer(*now.pipe, descriptor, now.process, pid);
    }

public:
    Attempt(const State &s, const QString &requestId)
        : original(s), pid(GetProcessId(s.process)), file(identify(s.file)),
          descriptor(s.pipe ? s.pipe->socketDescriptor() : -1), id(requestId) {
        if (s.pipe) connect(s.pipe, &QLocalSocket::disconnected, this, [this] { connected = false; });
    }

    QByteArray begin(const QJsonObject &before, const QJsonObject &after, int remainingMs = 6000) {
        if (!deadline.isForever()) return {};
        deadline = QDeadlineTimer(qBound(0, remainingMs, 6000), Qt::PreciseTimer);
        const auto first = before.value("id").toString(), second = after.value("id").toString();
        if (first.isEmpty() || second.isEmpty() || first == second || first == id || second == id
            || deadline.hasExpired() || !current(original) || !eligible(before, original.consent)
            || !eligible(after, original.consent))
            return {};
        const auto wire = proofRequest(id, original.nonce, original.consent);
        pending = !wire.isEmpty();
        return wire;
    }

    const char *failureReason() const { return failure; }

    bool finish(const State &now, const QByteArray &reply, QLockFile &claim, QSettings &journal) {
        const auto reject = [this](const char *why) { failure = why; return false; };
        if (!std::exchange(pending, false)) return reject("not_pending");
        if (deadline.hasExpired()) return reject("deadline");
        if (!current(now)) return reject("peer_or_state_changed");
        if (!accepts(reply, id, now.nonce, now.consent, pid, file))
            return reject(reply.isEmpty() ? "no_verified_reply" : "proof_mismatch");
        if (!claim.isLocked()) return reject("journal_lock");
        journal.sync();
        if (journal.contains("operation")) return reject("journal_pending");
        if (journal.status() != QSettings::NoError) return reject("journal_error");
        if (deadline.hasExpired()) return reject("deadline");
        if (!current(now)) return reject("peer_or_state_changed");
        return true;
    }
};
}
