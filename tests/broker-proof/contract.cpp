#include "RecoveryProof.h"
#include "RecoveryPair.h"
#include "PinnedRepairImage.h"
#include <QCoreApplication>
#include <QFile>
#include <QLocalServer>
#include <QTemporaryDir>
#include <QThread>
#include <QUuid>
#include <cstdio>

using namespace BrokerProof;

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (false)

static QByteArray line(const QJsonObject &o) {
    return QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n';
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const QString id(32, 'a'), instance(32, 'b'), nonce(32, 'c');
    const QJsonObject consent{{"owner", "system"}, {"instance", instance}, {"generation", QString(64, 'd')}};
    const QJsonObject caps{{"conditional_recovery_contract", 1}, {"broker_image_proof", 1}};
    const QJsonObject status{{"KillSwitch", "residual"}, {"State", "disconnected"}, {"Attempt", 0},
                             {"Since", "2026-01-01T00:00:00Z"}, {"LastError", ""}};
    const QJsonObject hello{{"version", 1}, {"instance", instance}, {"capabilities", caps},
                            {"status", status}, {"recovery_identity", consent}};
    auto beforeHello = hello, afterHello = hello;
    beforeHello["id"] = QString(32, '1');
    afterHello["id"] = QString(32, '2');
    const auto request = proofRequest(id, nonce, consent);
    CHECK(request.size() == 343 && frame(request, 1024).size() == 6);
    if (argc == 3) {
        QFile input(app.arguments()[1]), output(app.arguments()[2]);
        CHECK(input.open(QIODevice::ReadOnly) && output.open(QIODevice::ReadOnly));
        CHECK(frame(input.readAll(), 1024) == frame(request, 1024));
        const FileId expected{"0123456789abcdef", "fedcba98765432100123456789abcdef"};
        const auto raw = output.readAll();
        CHECK(accepts(raw, id, nonce, consent, 4321, expected));
        CHECK(!accepts(raw, id, nonce, consent, 4322, expected));
        puts("Core request matches, Go success accepted, wrong PID refused");
        return 0;
    }
    CHECK(argc == 1);
    CHECK(recoveryPairPin().isEmpty());
    const QString servicePath = "C:/Program Files/Bimeron Core/bimeron.exe";
    wchar_t command[] = LR"("C:\Program Files\Bimeron Core\bimeron.exe" service run S-1-5-21-99)";
    wchar_t account[] = L"LocalSystem";
    QUERY_SERVICE_CONFIGW config{};
    config.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    config.dwStartType = SERVICE_DEMAND_START;
    config.lpBinaryPathName = command;
    config.lpServiceStartName = account;
    CHECK(matchesRegistration(config, servicePath, "S-1-5-21-99"));
    CHECK(!matchesRegistration(config, servicePath, "S-1-5-21-98"));
    CHECK(!matchesRegistration(config, servicePath + ".copy", "S-1-5-21-99"));
    config.lpServiceStartName = nullptr;
    CHECK(!matchesRegistration(config, servicePath, "S-1-5-21-99"));
    QTemporaryDir directory;
    const auto path = app.applicationFilePath();
    const auto copy = directory.filePath("same-bytes.exe");
    QFile self(path);
    QCryptographicHash sha(QCryptographicHash::Sha256);
    CHECK(directory.isValid() && self.open(QIODevice::ReadOnly) && sha.addData(&self));
    self.close();
    CHECK(QFile::copy(path, copy));
    auto file = PinnedRepairImage::open(path, sha.result().toHex());
    auto other = PinnedRepairImage::open(copy, sha.result().toHex());
    const auto fid = identify(file.get());
    CHECK(file && other && fid != identify(other.get()));
    const auto pid = GetCurrentProcessId();
    PinnedRepairImage::Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid));
    CHECK(process);
    QLocalServer server;
    QLocalSocket pipe;
    const auto name = "BrokerProofContract." + QUuid::createUuid().toString(QUuid::Id128);
    CHECK(server.listen(name));
    pipe.connectToServer(name, QIODevice::ReadOnly);
    CHECK(pipe.waitForConnected(1000) && server.waitForNewConnection(1000));
    auto *peer = server.nextPendingConnection();
    CHECK(peer && !pipe.isWritable());
    const PipeObservation scm{serviceOwner, 501, true, serviceRunning, 501};
    DWORD session = 0;
    CHECK(ProcessIdToSessionId(pid, &session) && session != 0);
    const State initial{consent, instance, nonce, &pipe, process.get(), file.get(), scm, session, true};
    const auto journalPath = directory.filePath("restore.ini");
    QSettings journal(journalPath, QSettings::IniFormat);
    QLockFile lock(journalPath + ".claim");
    CHECK(lock.tryLock(0));
    auto success = hello;
    success.insert("id", id);
    success.insert("nonce", nonce);
    success.insert("verified", true);
    success.insert("broker_pid", qint64(pid));
    success.insert("volume_serial", fid.volume);
    success.insert("file_id", fid.file);
    const auto good = line(success);
    auto verify = [&](const QByteArray &wire, const State &current) {
        Attempt attempt(initial, id);
        if (attempt.begin(beforeHello, afterHello) != request) qFatal("expected one proof request");
        const bool ok = attempt.finish(current, wire, lock, journal);
        if (attempt.finish(initial, good, lock, journal) || !attempt.begin(beforeHello, afterHello).isEmpty())
            qFatal("replay accepted");
        return ok;
    };
    CHECK(verify(good, initial));
    auto old = success;
    old["nonce"] = QString(32, 'f');
    CHECK(!verify(line(old), initial));
    old = success;
    old["id"] = QString(32, 'f');
    CHECK(!verify(line(old), initial));
    old = success;
    old["file_id"] = identify(other.get()).file;
    CHECK(!verify(line(old), initial));
    old = success;
    old["version"] = 2;
    CHECK(!verify(line(old), initial));
    Attempt staleHello(initial, id);
    CHECK(staleHello.begin(beforeHello, beforeHello).isEmpty());
    auto refused = QJsonObject{{"version", 1}, {"id", id}, {"instance", instance}, {"nonce", nonce},
                               {"verified", false}, {"error", "verification_failed"}};
    CHECK(!verify(line(refused), initial));
    CHECK(!verify(line(QJsonObject{{"version", 1}, {"verified", true}}), initial));
    for (const auto &key : success.keys()) {
        auto wrong = success;
        wrong.remove(key);
        CHECK(!verify(line(wrong), initial));
        wrong.insert(key, "changed");
        CHECK(!verify(line(wrong), initial));
    }
    for (const auto &key : {"error", "ntstatus", "path", "extra"}) {
        auto wrong = success;
        wrong.insert(key, "");
        CHECK(!verify(line(wrong), initial));
    }
    auto mutate = [&](QString parent, QString key, QJsonValue value) {
        auto wrong = success;
        auto nested = wrong.value(parent).toObject();
        nested.insert(key, value);
        wrong.insert(parent, nested);
        return wrong;
    };
    for (const auto &wrong : {
             mutate("capabilities", "broker_image_proof", QJsonValue::Undefined),
             mutate("capabilities", "broker_image_proof", true),
             mutate("capabilities", "conditional_recovery_contract", QJsonValue::Undefined),
             mutate("capabilities", "conditional_recovery_contract", 2),
             mutate("status", "State", "connecting"), mutate("status", "KillSwitch", "active"),
             mutate("status", "ResidualReason", "update"), mutate("status", "ResidualProfile", "other"),
             mutate("status", "ResidualGeneration", "other"), mutate("status", "LastError", "dns_restore_unconfirmed"),
             mutate("status", "LastError", "dns_journal_pending_run_recover"),
             mutate("status", "Session", QJsonObject{{"active", true}}),
             mutate("recovery_identity", "owner", "development"), mutate("recovery_identity", "instance", id),
             mutate("recovery_identity", "generation", QString(64, 'e'))}) {
        Attempt before(initial, id), after(initial, id);
        auto stale = wrong;
        stale["id"] = beforeHello.value("id");
        CHECK(before.begin(stale, afterHello).isEmpty());
        stale["id"] = afterHello.value("id");
        CHECK(after.begin(beforeHello, stale).isEmpty());
        CHECK(!verify(line(wrong), initial));
    }
    auto failed = success;
    auto residual = status;
    residual["State"] = "failed";
    residual["LastError"] = "cleanup_failed_run_recover";
    residual["LastErrorPermanent"] = true;
    failed["status"] = residual;
    CHECK(verify(line(failed), initial));
    residual["LastError"] = "dns_restore_unconfirmed";
    failed["status"] = residual;
    CHECK(!verify(line(failed), initial));
    CHECK(!verify({}, initial) && !verify(good.chopped(1), initial) && !verify(good + good, initial));
    CHECK(!verify(QByteArray(256 * 1024, ' ') + good, initial));
    CHECK(!verify(QByteArray(good).replace("\"verified\":true", "\"verified\":false,\"verified\":true"), initial));
    CHECK(!verify(QByteArray(good).replace("\"owner\":", "\"ow\\u006eer\":\"other\",\"owner\":"), initial));
    auto changed = [&](auto change) {
        auto now = initial;
        change(now);
        return verify(good, now);
    };
    CHECK(!changed([&](State &s) { s.file = other.get(); }));
    CHECK(!changed([](State &s) { s.process = GetCurrentProcess(); }));
    CHECK(!changed([](State &s) { s.nonce.clear(); }));
    CHECK(!changed([](State &s) { s.consent["generation"] = QString(64, 'e'); }));
    CHECK(!changed([](State &s) { ++s.session; }));
    CHECK(!changed([](State &s) { s.instance = QString(32, 'e'); }));
    CHECK(!changed([](State &s) { s.systemOwner = false; }));
    CHECK(!changed([](State &s) { ++s.writes; }));
    CHECK(!changed([](State &s) { s.pipe.clear(); }));
    CHECK(!changed([](State &s) { s.service.owner = consoleOwner; }));
    CHECK(!changed([](State &s) { ++s.service.serverProcess; }));
    CHECK(!changed([](State &s) { s.service.serviceQueried = false; }));
    CHECK(!changed([](State &s) { s.service.serverProcess = s.service.serviceProcess = 502; }));
    journal.setValue("operation", "pending");
    CHECK(!verify(good, initial));
    journal.remove("operation");
    lock.unlock();
    CHECK(!verify(good, initial));
    CHECK(lock.tryLock(0));
    Attempt expired(initial, id);
    CHECK(expired.begin(beforeHello, afterHello, 10) == request);
    QThread::msleep(20);
    CHECK(!expired.finish(initial, good, lock, journal));
    Attempt interrupted(initial, id);
    CHECK(interrupted.begin(beforeHello, afterHello) == request);
    pipe.close();
    CHECK(peer->state() == QLocalSocket::UnconnectedState || peer->waitForDisconnected(1000));
    CHECK(!peer->bytesAvailable());
    pipe.connectToServer(name, QIODevice::ReadOnly);
    CHECK(pipe.waitForConnected(1000) && server.waitForNewConnection(1000));
    CHECK(!interrupted.finish(initial, good, lock, journal));
    auto *reconnected = server.nextPendingConnection();
    CHECK(reconnected && !reconnected->bytesAvailable());
    puts("Full tuple, service, session, journal, peer continuity and replay checks passed");
    return 0;
}
