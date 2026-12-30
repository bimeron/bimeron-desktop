#include "CoreClient.h"
#include "RepairBootstrap.h"
#include "RepairBootstrap_p.h"
#include <QLocalSocket>
#include "DevelopmentCore.h"
#include "MainWindow.h"
#include "QtPlatformPreflight.h"
#include <QApplication>
#include <QComboBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonDocument>
#include <QLabel>
#include <QTextEdit>
#include <QMessageBox>
#include <QJsonArray>
#include <QLineEdit>
#include <QLocalServer>
#include <QLocale>
#include <QMap>
#include <QMetaEnum>
#include <QMouseEvent>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QUuid>
#include <cstdio>
#include <cstring>
#include <memory>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif
#ifdef Q_OS_LINUX
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

static void require(bool condition, const char *message) {
    if (!condition) {
        fprintf(stderr, "FAILED: %s\n", message);
        fflush(stderr);
        qFatal("%s", message);
    }
}

static bool waitFor(const std::function<bool()> &condition, int timeout = 3000) {
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < timeout) {
        QCoreApplication::processEvents();
        QThread::msleep(5);
    }
    return condition();
}

#include "ConnectionManagementTest.h"
#include "ReconnectPolicyTest.h"
#include "CoreUpdatePromptTest.h"
#include "NativeIKEv2TransportTest.h"
#include "NativeIKEv2SessionTest.h"

struct DevelopmentRecoveryTest {
    static void brokerFinalization(DevelopmentCore &backend) {
        const QString journal = DevelopmentCore::recoveryJournalPath();
        QFile original(journal);
        require(original.open(QIODevice::ReadOnly), "broker journal fixture exists");
        const QByteArray record = original.readAll();
        original.close();
        int completed = 0;
        const auto connection = QObject::connect(&backend, &DevelopmentCore::completed,
            &backend, [&](bool) { ++completed; });
        backend.busy_ = true;
        require(!backend.brokerRestoredSystem() && QFile::exists(journal)
            && backend.interruptedRecovery(), "busy finalization preserves recovery gate and journal");
        backend.busy_ = false;
        require(backend.brokerRestoredSystem() && !backend.failed() && !backend.local()
            && !backend.interruptedRecovery() && !QFile::exists(journal),
            "authenticated broker completion finalizes stopped development state");
        require(completed == 0, "broker finalization never triggers legacy restoration or elevation");
        QObject::disconnect(connection);
        require(original.open(QIODevice::WriteOnly) && original.write(record) == record.size(),
            "restore journal fixture for existing reconciliation tests");
    }
    static void typedInspection(const QString &helper) {
        using Block = DevelopmentCore::StartBlock;
        for (const Block reason : {Block::LifecycleConflict, Block::EndpointOccupied,
                Block::EndpointAccessDenied, Block::EndpointUnknown, Block::LockOccupied,
                Block::LockAccessDenied, Block::LockUnknown, Block::CleanupUnconfirmed, Block::TimedOut}) {
            require(!DevelopmentCore::StartInspection{reason, {}}.allowed(),
                    "every unresolved inspection result blocks service start");
        }
        QLocalServer server;
        const QString endpoint = "typed-inspection-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        require(server.listen(endpoint), "private inspection endpoint");
        DevelopmentCore backend(helper);
        bool completed = false;
        backend.inspectSystemStartAtEndpoint(endpoint, [&](DevelopmentCore::StartInspection result) {
            require(result.reason == Block::EndpointOccupied && !result.allowed(),
                    "responding unknown endpoint is conflict, not cleanup evidence");
            require(!result.diagnostic.isEmpty(), "typed conflict retains evidence");
            completed = true;
        });
        require(!completed, "inspection never calls completion synchronously");
        require(waitFor([&] { return completed; }), "private occupied endpoint completes bounded inspection");
        bool lateCallback = false;
        auto *cancelled = new DevelopmentCore(helper);
        cancelled->inspectSystemStartAtEndpoint(endpoint, [&](DevelopmentCore::StartInspection) { lateCallback = true; });
        delete cancelled;
        QCoreApplication::processEvents();
        require(!lateCallback, "destroying inspection owner cancels pending callback");
    }

    static void healthyService(DevelopmentCore &backend, bool changed) {
        QLocalServer server;
        const QString endpoint = "recovery-healthy-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        require(server.listen(endpoint), "healthy recovery service fixture");
        const auto commands = std::make_shared<QStringList>();
        QObject::connect(&server, &QLocalServer::newConnection, &server, [&server, commands] {
            auto *socket = server.nextPendingConnection();
            if (!socket) return;
            socket->setParent(&server);
            QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            QObject::connect(socket, &QLocalSocket::readyRead, &server, [commands, socket] {
                if (!socket->canReadLine()) return;
                const QJsonObject request = QJsonDocument::fromJson(socket->readLine()).object();
                commands->append(request.value("command").toString());
                const QJsonObject response{{"version", 1}, {"id", request.value("id")},
                    {"instance", "healthy-system-service"}, {"core", QJsonObject{{"version", "test"}}},
                    {"status", QJsonObject{{"State", "connected"}}}};
                socket->write(QJsonDocument(response).toJson(QJsonDocument::Compact) + '\n');
                socket->flush();
            });
        });
        const auto query = [changed](std::function<void(qint64)> result) {
            result(QCoreApplication::applicationPid() + (changed ? 1 : 0));
        };
        backend.busy_ = true;
        backend.reconcileLinuxService(QCoreApplication::applicationPid(), endpoint, query);
        require(waitFor([&] { return !backend.busy(); }), "healthy service recovery completes");
        require(*commands == QStringList{"hello", "status"}, "reconciliation sends no stop/start/recover commands");
        require(backend.interruptedRecovery() == changed && backend.failed() == changed,
                "only stable live service identity clears recovery gate");
        require(QFile::exists(DevelopmentCore::recoveryJournalPath()) == changed,
                "changed service keeps journal; healthy stable service clears it");
    }
    static void blockedWithoutCleanup(DevelopmentCore &backend) {
        backend.busy_ = true;
        backend.restoreService_ = true;
        backend.phase_ = DevelopmentCore::Phase::Verifying;
        backend.exitPhase_ = DevelopmentCore::Phase::Idle;
        backend.verifiedLock(true);
        require(backend.failed() && !backend.busy() && backend.interruptedRecovery(),
                "absent daemon and free lock do not prove interrupted cleanup");
        require(QFile::exists(DevelopmentCore::recoveryJournalPath()), "unconfirmed cleanup retains journal");
        require(backend.status().contains("unconfirmed"), "unconfirmed cleanup explains emergency recovery");
    }
    static void peerMismatch(DevelopmentCore &backend) {
        QLocalServer server;
        const QString endpoint = "recovery-peer-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        require(server.listen(endpoint), "recovery peer fixture");
        const auto accepted = std::make_shared<bool>(false);
        const auto received = std::make_shared<QByteArray>();
        QObject::connect(&server, &QLocalServer::newConnection, &server, [&server, accepted, received] {
            *accepted = true;
            auto *socket = server.nextPendingConnection();
            if (!socket) return; // Windows may remove an already disconnected pipe.
            socket->setParent(&server);
            *received += socket->readAll();
            QObject::connect(socket, &QLocalSocket::readyRead, &server, [socket, received] {
                *received += socket->readAll();
            });
        });
        backend.busy_ = true;
        backend.reconcileLinuxService(QCoreApplication::applicationPid() + 1, endpoint);
        require(waitFor([&] { return !backend.busy(); }), "mismatched service peer terminates inspection");
        require(backend.failed() && backend.interruptedRecovery(), "foreign peer cannot clear interrupted journal");
        require(QFile::exists(DevelopmentCore::recoveryJournalPath()), "foreign peer retains journal");
        require(waitFor([&] { return *accepted; }), "inspection reached fixture endpoint");
        require(received->isEmpty(), "no hello or mutation sent to mismatched service peer");
    }
};

static void testRouting() {
    QLocalServer first;
    QLocalServer second;
    require(first.listen("bimeron-test-" + QUuid::createUuid().toString()), "first server");
    require(second.listen("bimeron-test-" + QUuid::createUuid().toString()), "second server");
    int firstRequests = 0;
    int secondRequests = 0;
    const auto serve = [](QLocalServer &server, int &requests) {
        QObject::connect(&server, &QLocalServer::newConnection, &server, [&server, &requests] {
            auto *socket = server.nextPendingConnection();
            QObject::connect(socket, &QLocalSocket::readyRead, socket, [socket, &requests] {
                if (!socket->canReadLine()) return;
                const auto request = QJsonDocument::fromJson(socket->readLine()).object();
                ++requests;
                socket->write(QJsonDocument(QJsonObject{{"version", 1}, {"id", request.value("id")}}).toJson(QJsonDocument::Compact) + '\n');
            });
        });
    };
    serve(first, firstRequests);
    serve(second, secondRequests);
    CoreClient client;
    int replies = 0;
    int errors = 0;
    QObject::connect(&client, &CoreClient::replied, &client, [&] { ++replies; });
    QObject::connect(&client, &CoreClient::unavailable, &client, [&] { ++errors; });
    client.setEndpoint(first.serverName(), QCoreApplication::applicationPid());
    client.request("hello");
    require(waitFor([&] { return replies == 1; }), "matching owner must receive hello");
    client.setEndpoint(second.serverName(), QCoreApplication::applicationPid() + 1000000);
    client.request("hello");
    require(waitFor([&] { return errors == 1; }), "wrong owner must be rejected");
    require(secondRequests == 0, "wrong owner must not receive a command");
    client.setEndpoint(first.serverName());
    client.request("hello", {}, 50);
    client.setEndpoint(second.serverName(), QCoreApplication::applicationPid());
    client.request("hello");
    require(waitFor([&] { return replies == 2; }), "switch must route to new endpoint");
    require(firstRequests >= 1 && firstRequests <= 2 && secondRequests == 1, "new request must reach only the new endpoint");
    QElapsedTimer elapsed;
    elapsed.start();
    waitFor([&] { return elapsed.elapsed() > 80; });
    require(errors == 1, "old timeout must not report an error after switching");
}

// A fixture endpoint under a production identity policy. This unprivileged
// test process can never satisfy it, so no request byte may reach the endpoint.
static void testServerIdentity() {
#ifndef Q_OS_WIN
    if (geteuid() == 0) { puts("SKIP server identity rejection: root satisfies the socket policy"); return; }
    QTemporaryDir directory;
    require(directory.isValid(), "squatted socket directory");
#endif
    using Policy = ControlServerIdentity::Endpoint;
    for (const Policy policy : {Policy::Service, Policy::Console}) {
#ifndef Q_OS_WIN
        if (policy == Policy::Console) continue; // Linux has no console daemon pipe.
        const QString name = directory.filePath("control.sock");
#else
        const QString name = "bimeron-squat-" + QUuid::createUuid().toString(QUuid::Id128);
#endif
        QLocalServer squatter;
        require(squatter.listen(name), "squatted endpoint");
        const auto received = std::make_shared<QByteArray>();
        QObject::connect(&squatter, &QLocalServer::newConnection, &squatter, [&squatter, received] {
            while (auto *socket = squatter.nextPendingConnection()) {
                *received += socket->readAll();
                QObject::connect(socket, &QLocalSocket::readyRead, &squatter, [socket, received] { *received += socket->readAll(); });
            }
        });
        CoreClient client;
        // The console policy also binds the launched process; this one never matches.
        client.setEndpoint(name, policy == Policy::Console ? QCoreApplication::applicationPid() + 1000000 : 0);
        client.setIdentityPolicyForTesting(policy);
        int failures = 0, replies = 0;
        CoreClient::Failure reason = CoreClient::Failure::Transport;
        QString message;
        QObject::connect(&client, &CoreClient::replied, &client, [&] { ++replies; });
        QObject::connect(&client, &CoreClient::failed, &client, [&](const QString &, CoreClient::Failure value, const QString &text) {
            ++failures; reason = value; message = text;
        });
        require(client.request("start", {{"profile", "SENTINEL"}}), "request accepted for verification");
        require(waitFor([&] { return failures == 1; }), "squatted endpoint fails verification");
        require(reason == CoreClient::Failure::Untrusted && replies == 0, "identity failure is reported as Untrusted");
        require(message.contains("control_server_untrusted"), "identity failure carries the catalog code");
        QElapsedTimer settle;
        settle.start();
        waitFor([&] { return settle.elapsed() > 200; });
        require(received->isEmpty(), "squatted endpoint receives no request bytes");
    }
}

int main(int argc, char **argv) {
    if (argc == 3 && std::strcmp(argv[1], "subscription") == 0 && std::strcmp(argv[2], "preview") == 0) {
        QFile input;
        if (!input.open(stdin, QIODevice::ReadOnly)) return 1;
        const auto document = QJsonDocument::fromJson(input.read(XraySubscription::MaxBytes + 1));
        const auto entries = document.isObject() ? QJsonArray{document.object()} : document.array();
        if (entries.isEmpty()) return 1;
        QJsonArray results;
        for (int row = 0; row < entries.size(); ++row) results.append(QJsonObject{{"index", row}});
        const QJsonObject preview{{"version", 1}, {"sourceShape", document.isObject() ? "object" : "array"},
            {"normalized", QString::fromUtf8(document.toJson(QJsonDocument::Compact))}, {"entries", results}};
        const auto output = QJsonDocument(preview).toJson(QJsonDocument::Compact);
        QThread::msleep(300);
        return std::fwrite(output.constData(), 1, output.size(), stdout) == size_t(output.size()) ? 0 : 1;
    }
    // Manual VM acceptance helpers for docs/control-server-identity.md; CTest never runs them.
    if (argc >= 2 && std::strcmp(argv[1], "--control-probe") == 0) {
        QCoreApplication app(argc, argv);
        CoreClient client;
        client.setEndpoint(argc >= 3 ? QString::fromLocal8Bit(argv[2]) : QString(), argc >= 4 ? QByteArray(argv[3]).toLongLong() : 0);
        int result = -1;
        QObject::connect(&client, &CoreClient::replied, &app, [&](const QString &, const QJsonObject &response) {
            std::printf("REPLIED core=%s\n", qPrintable(response.value("core").toObject().value("version").toString()));
            result = 0;
        });
        QObject::connect(&client, &CoreClient::failed, &app, [&](const QString &, CoreClient::Failure reason, const QString &message) {
            std::printf("FAILED reason=%s message=%s\n", QMetaEnum::fromType<CoreClient::Failure>().valueToKey(int(reason)), qPrintable(message));
            result = 2;
        });
        std::printf("PROBE pid=%lld\n", QCoreApplication::applicationPid());
        client.request("hello");
        waitFor([&] { return result >= 0; }, 10000);
        std::fflush(stdout);
        return result < 0 ? 3 : result;
    }
#ifdef Q_OS_WIN
    // Holds an extra instance of an existing pipe (the held-instance spoof) and
    // reports the bytes each client process wrote to it.
    if (argc == 4 && std::strcmp(argv[1], "--control-hold") == 0) {
        const std::wstring name = (QStringLiteral("\\\\.\\pipe\\") + QString::fromLocal8Bit(argv[2])).toStdWString();
        const ULONGLONG deadline = GetTickCount64() + ULONGLONG(QByteArray(argv[3]).toInt()) * 1000;
        QMap<qint64, qint64> bytes;
        int connections = 0;
        // Each replacement instance is created before the previous one closes, so
        // the pipe object (and its SYSTEM owner) survives the service stopping.
        QString lastOwner;
        const auto createInstance = [&]() -> HANDLE {
            HANDLE instance = CreateNamedPipeW(name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
                PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                PIPE_UNLIMITED_INSTANCES, 16 * 1024, 16 * 1024, 0, nullptr);
            if (instance == INVALID_HANDLE_VALUE) return instance;
            const QString owner = ControlServerIdentity::observePipe(reinterpret_cast<quintptr>(instance),
                ControlServerIdentity::Endpoint::Fixture).owner;
            if (owner != lastOwner) {
                std::printf("HOLDING %s owner=%s\n", argv[2], qPrintable(owner));
                std::fflush(stdout);
                lastOwner = owner;
            }
            return instance;
        };
        HANDLE pipe = createInstance();
        if (pipe == INVALID_HANDLE_VALUE) {
            std::printf("HOLD FAILED error=%lu\n", GetLastError());
            return 1;
        }
        while (GetTickCount64() < deadline) {
            HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            OVERLAPPED operation{};
            operation.hEvent = event;
            bool connected = ConnectNamedPipe(pipe, &operation) || GetLastError() == ERROR_PIPE_CONNECTED;
            if (!connected && GetLastError() == ERROR_IO_PENDING) {
                const ULONGLONG now = GetTickCount64();
                if (WaitForSingleObject(event, DWORD(deadline > now ? deadline - now : 0)) == WAIT_OBJECT_0) {
                    DWORD ignored = 0;
                    connected = GetOverlappedResult(pipe, &operation, &ignored, FALSE);
                } else {
                    CancelIoEx(pipe, &operation);
                    DWORD ignored = 0;
                    GetOverlappedResult(pipe, &operation, &ignored, TRUE);
                }
            }
            if (connected) {
                ++connections;
                ULONG client = 0;
                GetNamedPipeClientProcessId(pipe, &client);
                bytes[client] += 0;
                // Collect whatever the client writes within one second.
                const ULONGLONG readDeadline = GetTickCount64() + 1000;
                char buffer[4096];
                while (GetTickCount64() < readDeadline) {
                    ResetEvent(event);
                    OVERLAPPED read{};
                    read.hEvent = event;
                    DWORD transferred = 0;
                    if (!ReadFile(pipe, buffer, sizeof(buffer), &transferred, &read)) {
                        if (GetLastError() != ERROR_IO_PENDING) break;
                        if (WaitForSingleObject(event, DWORD(readDeadline - qMin(readDeadline, GetTickCount64()))) != WAIT_OBJECT_0) {
                            CancelIoEx(pipe, &read);
                            GetOverlappedResult(pipe, &read, &transferred, TRUE);
                            break;
                        }
                        if (!GetOverlappedResult(pipe, &read, &transferred, FALSE)) break;
                    }
                    if (!transferred) break;
                    bytes[client] += transferred;
                }
            }
            CloseHandle(event);
            HANDLE replacement = connected && GetTickCount64() < deadline ? createInstance() : INVALID_HANDLE_VALUE;
            DisconnectNamedPipe(pipe);
            CloseHandle(pipe);
            pipe = replacement;
            if (pipe == INVALID_HANDLE_VALUE) break;
        }
        if (pipe != INVALID_HANDLE_VALUE) CloseHandle(pipe);
        std::printf("HOLD connections=%d\n", connections);
        for (auto it = bytes.cbegin(); it != bytes.cend(); ++it)
            std::printf("HOLD client=%lld bytes=%lld\n", it.key(), it.value());
        std::fflush(stdout);
        return 0;
    }
#endif
    if (argc == 4 && std::strcmp(argv[1], "--control-squat") == 0) {
        QCoreApplication app(argc, argv);
        QLocalServer server;
        server.setSocketOptions(QLocalServer::WorldAccessOption);
        if (!server.listen(QString::fromLocal8Bit(argv[2]))) {
            std::printf("LISTEN FAILED %s\n", qPrintable(server.errorString()));
            return 1;
        }
        // Bytes received per client process, so other local clients can be told apart.
        QMap<qint64, qint64> bytes;
        int connections = 0;
        QObject::connect(&server, &QLocalServer::newConnection, &app, [&] {
            while (auto *socket = server.nextPendingConnection()) {
                ++connections;
                qint64 client = 0;
#ifdef Q_OS_WIN
                ULONG pid = 0;
                if (GetNamedPipeClientProcessId(reinterpret_cast<HANDLE>(socket->socketDescriptor()), &pid)) client = pid;
#else
                quint32 uid = 0;
                ControlServerIdentity::peerCredentials(int(socket->socketDescriptor()), &uid, &client);
#endif
                bytes[client] += socket->readAll().size();
                QObject::connect(socket, &QLocalSocket::readyRead, &app, [&bytes, socket, client] { bytes[client] += socket->readAll().size(); });
            }
        });
        std::printf("LISTENING %s\n", argv[2]);
        std::fflush(stdout);
        QTimer::singleShot(QByteArray(argv[3]).toInt() * 1000, &app, &QCoreApplication::quit);
        app.exec();
        std::printf("SQUAT connections=%d\n", connections);
        for (auto it = bytes.cbegin(); it != bytes.cend(); ++it)
            std::printf("SQUAT client=%lld bytes=%lld\n", it.key(), it.value());
        std::fflush(stdout);
        return 0;
    }

#ifdef Q_OS_WIN
    if (argc >= 2 && std::strcmp(argv[1], "--bootstrap-pipe-child") == 0) {
        QCoreApplication app(argc, argv);
        QLocalServer server;
        server.setSocketOptions(QLocalServer::UserAccessOption);
        require(server.listen(QString::fromLocal8Bit(argv[2])), "private pipe listen");
        QTimer::singleShot(30000, &app, &QCoreApplication::quit);
        return app.exec();
    }
    if (argc == 2 && std::strcmp(argv[1], "--bootstrap-auth-success") == 0) {
        QCoreApplication app(argc, argv);
        const QString exe = app.applicationFilePath();
        const QString pipe = "bootstrap-auth-" + QUuid::createUuid().toString(QUuid::Id128);
        auto spawn = [&](const QString &name) {
            QString command = '"' + QDir::toNativeSeparators(exe) + "\" --bootstrap-pipe-child " + name;
            STARTUPINFOW startup{}; startup.cb = sizeof(startup);
            PROCESS_INFORMATION process{};
            require(CreateProcessW(nullptr, reinterpret_cast<wchar_t *>(command.data()), nullptr, nullptr,
                FALSE, 0, nullptr, nullptr, &startup, &process), "spawn harmless same-image child");
            CloseHandle(process.hThread);
            return process;
        };
        auto process = spawn(pipe);
        auto unrelated = spawn(pipe + "-other");
        auto *socket = new QLocalSocket;
        require(waitFor([&] {
            if (socket->state() == QLocalSocket::ConnectedState) return true;
            socket->abort(); socket->connectToServer(pipe);
            return socket->waitForConnected(100);
        }, 10000), "connect private pipe");
        ULONG peer = 0;
        require(GetNamedPipeServerProcessId(reinterpret_cast<HANDLE>(socket->socketDescriptor()), &peer)
            && peer == process.dwProcessId, "real pipe server PID");
        const auto trust = [&](const QString &path) {
            return QDir::cleanPath(path).compare(QDir::cleanPath(exe), Qt::CaseInsensitive) == 0;
        };
        const auto parent = reinterpret_cast<quintptr>(GetCurrentProcess());
        const quintptr owned = RepairBootstrap::detail::authenticatedChild(parent, peer, exe, trust);
        require(owned != 0, "authenticate live child");
        require(!RepairBootstrap::detail::authenticatedChild(reinterpret_cast<quintptr>(unrelated.hProcess), peer, exe, trust),
            "unrelated parent rejected");
        require(!RepairBootstrap::detail::authenticatedChild(parent, peer, exe, [](const QString &) { return false; }),
            "wrong trusted image rejected");
        QTemporaryDir temporary;
        QFile wrong(temporary.filePath("wrong-image"));
        require(wrong.open(QIODevice::WriteOnly), "wrong payload");
        wrong.write("wrong"); wrong.close();
        require(!RepairBootstrap::detail::authenticatedChild(parent, peer, wrong.fileName(), trust), "wrong image bytes rejected");
        CloseHandle(process.hProcess);
        HANDLE handle = reinterpret_cast<HANDLE>(owned);
        require(GetProcessId(handle) == peer && WaitForSingleObject(handle, 0) == WAIT_TIMEOUT,
            "owned handle survives launching handle close");
        RepairBootstrap::bindOwnedChild(socket, owned);
        HANDLE terminator = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, peer);
        require(terminator && TerminateProcess(terminator, 0) && WaitForSingleObject(terminator, 5000) == WAIT_OBJECT_0,
            "stop harmless child");
        require(!RepairBootstrap::detail::authenticatedChild(parent, peer, exe, trust), "exited child rejected");
        CloseHandle(terminator);
        delete socket;
        DWORD flags = 0;
        require(!GetHandleInformation(handle, &flags) && GetLastError() == ERROR_INVALID_HANDLE,
            "socket destruction closes owned handle");
        TerminateProcess(unrelated.hProcess, 0);
        WaitForSingleObject(unrelated.hProcess, 5000);
        CloseHandle(unrelated.hProcess);
        puts("PASS bootstrap authentication and handle ownership");
        return 0;
    }
#endif
    if (argc == 2 && std::strcmp(argv[1], "--bootstrap-auth-rejection") == 0) {
        QCoreApplication app(argc, argv);
        require(RepairBootstrap::authenticatedChild(0, 0) == 0, "null parent rejected");
#ifdef Q_OS_WIN
        DWORD before = 0, after = 0;
        // Initialize Qt resource/security lookup caches before measuring per-call leaks.
        require(RepairBootstrap::authenticatedChild(reinterpret_cast<quintptr>(GetCurrentProcess()),
            GetCurrentProcessId()) == 0, "initial self-process authentication rejected");
        require(GetProcessHandleCount(GetCurrentProcess(), &before), "read initial handle count");
        for (int i = 0; i < 256; ++i)
            require(RepairBootstrap::authenticatedChild(reinterpret_cast<quintptr>(GetCurrentProcess()),
                GetCurrentProcessId()) == 0, "self cannot authenticate as bootstrap child");
        require(GetProcessHandleCount(GetCurrentProcess(), &after), "read final handle count");
        require(after == before, "rejected authentication leaks no native handles");
#endif
        return 0;
    }
    if (argc == 3 && std::strcmp(argv[1], "--repair-probe-fixture") == 0) {
        if (std::strcmp(argv[2], "failed") == 0) { std::fprintf(stderr, "password=secret-probe-fixture"); return 7; }
        if (std::strcmp(argv[2], "missing") == 0) { std::fprintf(stderr, "service not installed"); return 1; }
        const char *namedStates[] = {"stopped", "start_pending", "stop_pending", "running", "continue_pending", "pause_pending", "paused"};
        for (int code = 1; code <= 7; ++code) {
            if (QString::fromLocal8Bit(argv[2]) == QString("named-%1").arg(code)) {
                std::printf("Service state: %d (%s)\n", code, namedStates[code - 1]); return 0;
            }
        }
        if (std::strcmp(argv[2], "mismatched") == 0) { std::puts("Service state: 4 (stopped)"); return 0; }
        if (std::strcmp(argv[2], "extra") == 0) { std::puts("Service state: 4 (running)\nextra"); return 0; }
        if (std::strcmp(argv[2], "unknown-state") == 0) { std::puts("Service state: 8 (unknown)"); return 0; }
        if (std::strcmp(argv[2], "stopped") == 0) { std::printf("Service state: 1\n"); return 0; }
        if (std::strcmp(argv[2], "starting") == 0) { std::printf("Service state: 2\n"); return 0; }
        if (std::strcmp(argv[2], "stopping") == 0) { std::printf("Service state: 3\n"); return 0; }
        std::printf("%s", std::strcmp(argv[2], "valid") == 0 ? "Service state: 4\n" : "invalid: 4\n");
        return 0;
    }

    // This fixture emulates a Core that validates profiles without a WG bridge.
    if (argc == 2 && std::strcmp(argv[1], "wireguard") == 0) {
        std::fputs("unknown command\n", stderr);
        return 1;
    }
    if (argc == 3 && std::strcmp(argv[1], "validate") == 0) {
        QFile file(QString::fromLocal8Bit(argv[2]));
        if (!file.open(QIODevice::ReadOnly)) return 1;
        const QByteArray text = file.readAll();
        if (text.contains("fixture-delay")) QThread::msleep(200);
        return text.contains("fixture-reject") ? 1 : 0;
    }
    // Synthetic database validator for the shared manager fixtures; inert unless requested.
    if (argc == 5 && std::strcmp(argv[1], "geodata") == 0 && std::strcmp(argv[2], "groups") == 0
        && qEnvironmentVariableIsSet("BIMERON_FAKE_GEODATA")) {
        const QByteArray mode = qgetenv("BIMERON_FAKE_GEODATA");
        if (mode == "unsupported") { std::fprintf(stderr, "error: unknown command\n"); return 1; }
        if (mode == "rejected") {
            std::puts(R"({"version":1,"groups":[],"error":"request failed","details":{"code":"geodata_invalid","kind":"geoip"},)"
                      R"("problems":[{"code":"geodata_invalid","message":"geoip: unsupported protobuf wire type 7"}]})");
            return 0;
        }
        std::puts(std::strcmp(argv[3], "geoip") == 0 ? R"({"version":1,"groups":["private","ru"]})"
                                                      : R"({"version":1,"groups":["github"]})");
        return 0;
    }
    if (qEnvironmentVariableIsSet("BIMERON_FAKE_GEODATA_RECONNECT")) {
        if (argc == 2 && std::strcmp(argv[1], "document") == 0) {
            QFile input;
            if (!input.open(stdin, QIODevice::ReadOnly)) return 1;
            const auto request = QJsonDocument::fromJson(input.readAll()).object();
            QString profile = request.value("profile").toString();
            QJsonArray rules;
            if (profile.contains("\nGeoIP=ru\n"))
                rules.append(QJsonObject{{"enabled", true}, {"matcher", "GeoIP"}, {"value", "ru"}});
            if (profile.contains("\nGeoSite=github\n"))
                rules.append(QJsonObject{{"enabled", true}, {"matcher", "GeoSite"}, {"value", "github"}});
            for (const auto &item : request.value("operations").toArray()) {
                const auto operation = item.toObject();
                const QString key = operation.value("key").toString();
                const QString field = key + "=" + operation.value("value").toString();
                const QRegularExpression existing("(?m)^" + QRegularExpression::escape(key) + "=.*$");
                if (profile.contains(existing)) profile.replace(existing, field);
                else profile += "\n[" + operation.value("section").toString() + "]\n" + field + "\n";
            }
            const auto response = QJsonDocument(QJsonObject{{"version", 1}, {"profile", profile}, {"rules", rules}});
            std::puts(response.toJson(QJsonDocument::Compact).constData());
            return 0;
        }
        if (argc == 4 && std::strcmp(argv[1], "validate") == 0 && std::strcmp(argv[2], "--json") == 0) {
            std::puts(R"({"version":1})");
            return 0;
        }
    }
    // The fixture CLI behaves like a Core without the error catalog
    // (`errors --json`), so the GUI keeps its legacy validation flow.
    if (argc == 3 && std::strcmp(argv[1], "errors") == 0) return 1;
    if (argc == 2 && std::strcmp(argv[1], "version") == 0) {
        printf("integration-fixture\n");
        return 0;
    }
    if (argc == 2 && std::strcmp(argv[1], "daemon") == 0) return 1;
    if (argc == 3 && std::strcmp(argv[1], "service") == 0) {
        QFile state("/run/bimeron-desktop-integration-service");
        if (!state.open(QIODevice::ReadOnly)) return 1;
        const QByteArray current = state.readAll();
        state.close();
        if (std::strcmp(argv[2], "status") == 0) {
            if (current == "absent") { fprintf(stderr, "service not installed\n"); return 1; }
            printf("service: %s\n", current.constData());
            return 0;
        }
        if (QFile::exists(QString("/run/bimeron-desktop-integration-fail-") + argv[2])) return 1;
        if (!state.open(QIODevice::WriteOnly | QIODevice::Truncate)) return 1;
        state.write(std::strcmp(argv[2], "start") == 0 ? "4" : "1");
        return 0;
    }
#ifdef Q_OS_WIN
    if (qgetenv("QT_QPA_PLATFORM") == "offscreen" && qEnvironmentVariableIsEmpty("QT_QPA_FONTDIR"))
        qputenv("QT_QPA_FONTDIR", QDir(qEnvironmentVariable("WINDIR")).filePath("Fonts").toUtf8());
#endif
    if (!QtPlatformPreflight::requestedPlatformAvailable()) return 1;
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QTemporaryDir temporary;
    require(temporary.isValid(), "temporary settings");
#ifdef Q_OS_WIN
    if (app.arguments().contains("--visual-check") || app.arguments().contains("--pending-restore-startup")) {
        // Repair resets the endpoint. Keep even the first automatic hello off the installed service.
        const auto pipe = "bimeron-test-" + QUuid::createUuid().toString(QUuid::Id128);
        app.setProperty("testSystemPipe", pipe);
        require(CoreClient::systemEndpoint() == pipe, "private default Core endpoint");
    }
#endif
    QCoreApplication::setOrganizationName("BimeronTests");
    QCoreApplication::setApplicationName("DeveloperMode-" + QUuid::createUuid().toString());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    // No network database checks, and no shipped databases unless a fixture provides them.
    qputenv("BIMERON_DISABLE_GEODATA_UPDATES", "1");
    qputenv("BIMERON_BUNDLED_GEODATA", temporary.filePath("no-bundled-geodata").toUtf8());
    if (app.arguments().contains("--reconnect-policy-test")) {
        require(app.arguments().contains("--visual-check"), "reconnect tests require visual-check mode");
        ReconnectPolicyTest::run();
        require(ReconnectPolicyTest::failures == 0, "reconnect policy model");
        ConnectionManagementTest::reconnectPolicyView();
        return 0;
    }
    if (app.arguments().contains("--ssh-operation-check")) {
        require(app.arguments().contains("--visual-check"), "SSH fixture requires isolated visual-check mode");
        ConnectionManagementTest::sshAuthentication();
        return 0;
    }
#ifdef Q_OS_WIN
    if (app.arguments().contains("--conditional-repair-test")) {
        require(app.arguments().contains("--visual-check"), "conditional repair requires isolated settings");
        ConnectionManagementTest::conditionalRepairAvailability();
        ConnectionManagementTest::conditionalRepairPipe();
        ConnectionManagementTest::guardedRepairRouting();
        return 0;
    }
    if (app.arguments().contains("--dns-recovery-hint-test")) {
        require(app.arguments().contains("--visual-check"), "DNS recovery hint requires isolated settings");
        ConnectionManagementTest::captivePortalHint();
        return 0;
    }
    if (app.arguments().contains("--wintun-reset-check")) {
        require(app.arguments().contains("--visual-check"), "Wintun reset fixture requires visual-check mode");
        ConnectionManagementTest::wintunReset();
        return 0;
    }
    if (app.arguments().contains("--emergency-network-recovery-test")) {
        require(app.arguments().contains("--visual-check"), "emergency tests require isolated visual-check mode");
        ConnectionManagementTest::reconnectPolicyView();
        ConnectionManagementTest::emergencyRecoveryView();
        return 0;
    }
#endif
    if (app.arguments().contains("--ipc-error-privacy-test")) {
        require(app.arguments().contains("--visual-check"), "IPC error tests require isolated visual-check mode");
        ConnectionManagementTest::ipcErrorPrivacy();
        return 0;
    }
    if (app.arguments().contains("--internet-reachability-test")) {
        require(app.arguments().contains("--visual-check"), "reachability fixture requires visual-check mode");
        ConnectionManagementTest::internetReachability();
        return 0;
    }
    if (app.arguments().contains("--ssconf-consent-test")) {
        require(app.arguments().contains("--visual-check"), "SSConf test requires isolated visual-check mode");
        ConnectionManagementTest::ssconfConsent();
        return 0;
    }
    if (app.arguments().contains("--wireguard-runtime-test")) {
        require(app.arguments().contains("--visual-check"), "WireGuard runtime tests require isolated visual-check mode");
        ConnectionManagementTest::wireGuardReservedRuntime();
        return 0;
    }
    if (app.arguments().contains("--service-and-ping-test")) {
        require(app.arguments().contains("--visual-check"), "service and ping tests require isolated visual-check mode");
        ConnectionManagementTest::startupPreparation();
        ConnectionManagementTest::endpointPingLayout();
        ConnectionManagementTest::serviceManagementFreshCheck();
        return 0;
    }
    if (app.arguments().contains("--xray-redirect-test")) {
        ConnectionManagementTest::xrayHttpsRedirects();
        return 0;
    }
    const bool packagedImport = app.arguments().contains("--xray-packaged-import");
    if (app.arguments().contains("--xray-subscription-edit")) {
        ConnectionManagementTest::connectedProfileSelection();
        ConnectionManagementTest::xraySubscriptionEdit();
        ConnectionManagementTest::xrayManagedHttps();
        return 0;
    }
    if (app.arguments().contains("--shared-only")) {
        require(app.arguments().contains("--visual-check"), "shared GeoData tests require isolated visual-check mode");
        ConnectionManagementTest::sharedGeoDataPreparation();
        return 0;
    }
    if (packagedImport || app.arguments().contains("--xray-packaged-file")) {
        require(app.arguments().contains("--visual-check"), "packaged import requires isolated visual-check mode");
        ConnectionManagementTest::xrayPackagedImport(packagedImport);
        return 0;
    }
    if (app.arguments().contains("--xray-jsonc-candidate")) {
        require(!qEnvironmentVariable("BIMERON_XRAY_JSONC_CORE").isEmpty(), "provide the syntax-capable Core CLI");
        ConnectionManagementTest::xrayJsoncCandidate();
        return 0;
    }
    if (app.arguments().contains("--xray-candidate")) {
        const auto replacement = qEnvironmentVariable("BIMERON_XRAY_CANDIDATE_REFRESH_SOURCE");
        if (replacement.isEmpty()) ConnectionManagementTest::xrayCandidate();
        else ConnectionManagementTest::xrayCandidateScheduledRefresh(replacement);
        return 0;
    }
    const bool importCandidateHttps = app.arguments().contains("--xray-candidate-import-https");
    const bool resumeCandidateHttps = app.arguments().contains("--xray-candidate-resume-https");
    if (importCandidateHttps || resumeCandidateHttps) {
        require(QFileInfo(qEnvironmentVariable("XDG_DATA_HOME")).isAbsolute(),
            "provide an isolated absolute XDG_DATA_HOME");
        QCoreApplication::setApplicationName("DesktopXrayCandidate");
        ConnectionManagementTest::xrayCandidate(importCandidateHttps, resumeCandidateHttps);
        return 0;
    }
#ifdef Q_OS_WIN
    if (app.arguments().contains("--managed-update-menu")) {
        ConnectionManagementTest::managedUpdateMenu();
        return 0;
    }
#endif
#ifdef BIMERON_RESTORE_TARGET_SHA256
    if (app.arguments().contains("--pending-restore-startup")) {
        ConnectionManagementTest::pendingRepairTransport();
        return 0;
    }
#endif
    if (app.arguments().contains("--repair-quit-ownership")) {
        ConnectionManagementTest::repairQuitOwnership();
        return 0;
    }
    {
        const QString journal = DevelopmentCore::recoveryJournalPath();
        require(QDir().mkpath(QFileInfo(journal).absolutePath()), "journal directory");
        for (const QByteArray record : {QByteArray("invalid"),
                QJsonDocument(QJsonObject{{"version", 1}, {"transition", QUuid::createUuid().toString()},
                    {"originalServiceState", "running"}, {"stage", "launching"},
                    {"path", "must-not-execute"}, {"pid", 42}}).toJson(QJsonDocument::Compact)}) {
            QFile file(journal);
            require(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "write interrupted journal");
            require(file.write(record) == record.size(), "write entire journal");
            file.close();
            DevelopmentCore interrupted(temporary.filePath("must-not-execute"));
            require(interrupted.interruptedRecovery() && interrupted.failed(), "journal blocks normal backend control");
            require(!interrupted.local() && interrupted.processId() == 0 && interrupted.endpoint().isEmpty(),
                    "journal never adopts a path, PID or endpoint");
            require(!interrupted.recoveryDiagnostic().isEmpty(), "journal has an actionable diagnostic");
            bool inspected = false;
            interrupted.inspectSystemStart([&](bool allowed, const QString &message) {
                require(!allowed && !message.isEmpty(), "interrupted journal blocks automatic service start");
                inspected = true;
            });
            require(waitFor([&] { return inspected; }), "startup guard is asynchronous and bounded");
            inspected = false;
            interrupted.inspectSystemStart([&](DevelopmentCore::StartInspection result) {
                require(result.reason == DevelopmentCore::StartBlock::LifecycleConflict,
                        "interrupted journal is lifecycle uncertainty, not inferred network damage");
                inspected = true;
            });
            require(waitFor([&] { return inspected; }), "typed journal inspection completes");
            DevelopmentRecoveryTest::blockedWithoutCleanup(interrupted);
            DevelopmentRecoveryTest::peerMismatch(interrupted);
            interrupted.select(QCoreApplication::applicationFilePath());
            require(interrupted.interruptedRecovery() && !interrupted.busy() && !interrupted.local(),
                    "new local selection cannot bypass interrupted recovery");
            require(QFile::exists(journal), "failed selection retains recovery record");
            DevelopmentRecoveryTest::brokerFinalization(interrupted);
        }
        DevelopmentCore restored(temporary.filePath("must-not-execute"));
        DevelopmentRecoveryTest::healthyService(restored, true);
        DevelopmentRecoveryTest::healthyService(restored, false);
    }
    DevelopmentRecoveryTest::typedInspection(temporary.filePath("must-not-execute"));
    const int examples = app.arguments().indexOf("--diagnostic-examples");
    if (examples >= 0) return ConnectionManagementTest::diagnosticExamples(app.arguments().value(examples + 1));
    const int recoveryGeometry = app.arguments().indexOf("--recovery-geometry");
    if (recoveryGeometry >= 0)
        return ConnectionManagementTest::recoveryGeometry(app, app.arguments().value(recoveryGeometry + 1));
    const int profileGeometry = app.arguments().indexOf("--profile-geometry");
    if (profileGeometry >= 0)
        return ConnectionManagementTest::profileGeometry(app, app.arguments().value(profileGeometry + 1));
    const int quitFixture = app.arguments().indexOf("--connection-quit");
    if (quitFixture >= 0)
        return ConnectionManagementTest::quitFixture(app, app.arguments().value(quitFixture + 1) == "stop",
            app.arguments().contains("--managed-update-exit"));
    const int preview = app.arguments().indexOf("--connection-preview");
    if (preview >= 0)
        return ConnectionManagementTest::preview(app, app.arguments().value(preview + 1), app.arguments().value(preview + 2));
    const int integration = app.arguments().indexOf("--integration-core");
    if (integration >= 0) {
        require(integration + 1 < app.arguments().size(), "integration core path");
        require(QFile::exists("/run/bimeron-desktop-integration-service"), "integration requires isolated /run sentinel");
        DevelopmentCore backend(QCoreApplication::applicationFilePath());
        for (const QByteArray initial : {QByteArray("4"), QByteArray("1"), QByteArray("absent")}) {
            QFile state("/run/bimeron-desktop-integration-service");
            require(state.open(QIODevice::WriteOnly | QIODevice::Truncate), "service fixture");
            state.write(initial);
            state.close();
            backend.select(app.arguments().at(integration + 1));
            require(waitFor([&] { return !backend.busy(); }, 25000), "local startup timeout");
            if (backend.failed()) qFatal("%s", qPrintable(backend.status()));
            require(backend.local() && backend.processId() > 0, "real daemon must be active");
            CoreClient client;
            bool hello = false;
            QObject::connect(&client, &CoreClient::replied, &client, [&](const QString &, const QJsonObject &response) {
                hello = !response.value("core").toObject().value("version").toString().isEmpty();
            });
            client.setEndpoint(backend.endpoint(), backend.processId());
            client.request("hello");
            require(waitFor([&] { return hello; }), "GUI IPC must reach the real daemon");
            backend.select({});
            require(waitFor([&] { return !backend.busy(); }, 25000), "local cleanup timeout");
            if (backend.failed()) qFatal("%s", qPrintable(backend.status()));
            require(!backend.needsCleanup() && !backend.local(), "daemon must exit and restoration must finish");
            require(state.open(QIODevice::ReadOnly), "restored service fixture");
            require(state.readAll() == initial, "prior service state must be restored");
        }
        const auto setState = [](const QByteArray &value) {
            QFile state("/run/bimeron-desktop-integration-service");
            require(state.open(QIODevice::WriteOnly | QIODevice::Truncate), "service state write");
            state.write(value);
        };
        setState("4");
        backend.select(QCoreApplication::applicationFilePath());
        require(waitFor([&] { return !backend.busy(); }, 25000), "failed startup rollback timeout");
        require(backend.failed() && !backend.needsCleanup(), "failed startup must restore service without adopting another daemon");
        backend.select(app.arguments().at(integration + 1));
        require(waitFor([&] { return !backend.busy(); }, 25000) && !backend.failed(), "restart after failed startup");
        backend.select(app.arguments().at(integration + 1));
        require(waitFor([&] { return !backend.busy(); }, 25000) && !backend.failed(), "local-to-local transition");
#ifdef Q_OS_LINUX
        const int lock = open("/run/bimeron/vpn.lock", O_CREAT | O_RDWR, 0600);
        require(lock >= 0 && flock(lock, LOCK_EX | LOCK_NB) == 0, "hold VPN session lock");
        backend.select({});
        require(waitFor([&] { return !backend.busy(); }, 25000), "held-lock cleanup timeout");
        require(backend.failed() && backend.needsCleanup(), "held lock must block system restoration");
        QFile stopped("/run/bimeron-desktop-integration-service");
        require(stopped.open(QIODevice::ReadOnly) && stopped.readAll() == "1", "service must remain stopped while lock is held");
        require(flock(lock, LOCK_UN) == 0, "release VPN session lock");
        close(lock);
        backend.select({});
        require(waitFor([&] { return !backend.busy(); }, 25000) && !backend.failed(), "held-lock restoration retry");
        require(!backend.needsCleanup(), "retry must finish restoration");
        backend.select(app.arguments().at(integration + 1));
        require(waitFor([&] { return !backend.busy(); }, 25000) && !backend.failed(), "restart after held-lock retry");
#endif
        QFile fault("/run/bimeron-desktop-integration-fail-start");
        require(fault.open(QIODevice::WriteOnly), "restoration fault");
        fault.close();
        backend.select({});
        require(waitFor([&] { return !backend.busy(); }, 25000), "failed restoration timeout");
        require(backend.failed() && backend.needsCleanup() && !backend.local(), "failed restoration must retain retry state");
        setState("4");
        backend.select({});
        require(waitFor([&] { return !backend.busy(); }, 25000), "restoration retry timeout");
        require(!backend.failed() && !backend.needsCleanup(), "already-running service must complete restoration without another start");
        require(fault.remove(), "clear restoration fault");
        return 0;
    }
    if (app.arguments().contains("--development")) {
        MainWindow window;
        require(window.findChild<QStackedWidget *>("mainPages")->count() == 5, "restart must expose development tab");
        require(window.findChild<QStackedWidget *>("mainPages")->currentIndex() == 4, "restart must select development tab");
        const QString screenshot = qEnvironmentVariable("BIMERON_TEST_SCREENSHOT");
        if (!screenshot.isEmpty()) {
            window.show();
            QCoreApplication::processEvents();
            require(window.grab().save(screenshot), "development screenshot");
        }
        auto *pathField = window.findChild<QLineEdit *>("developmentPath");
        require(pathField && pathField->text().isEmpty(), "first unlock must have no remembered path");
        auto *modified = window.findChild<QLabel *>("developmentModified");
        auto *backendChoice = window.findChild<QComboBox *>("developmentBackend");
        require(modified && backendChoice && modified->isHidden(), "system selection must hide local file time");
        backendChoice->setCurrentIndex(1);
        pathField->setText(QCoreApplication::applicationFilePath());
        require(!modified->isHidden() && modified->text().contains(QLocale().toString(
            QFileInfo(pathField->text()).lastModified().toLocalTime(), QLocale::ShortFormat)),
            "local file modification time must be displayed");
        QMetaObject::invokeMethod(pathField, "editingFinished");
        pathField->setText(temporary.filePath("missing-core"));
        require(modified->text().contains("unavailable"), "missing file must not show stale modification time");
        QMetaObject::invokeMethod(pathField, "editingFinished");
        MainWindow reopened;
        require(reopened.findChild<QLineEdit *>("developmentPath")->text() == QCoreApplication::applicationFilePath(),
                "later unlock must restore the last valid path");
        require(reopened.findChild<QComboBox *>("developmentBackend")->currentIndex() == 0,
                "remembered path must not select local core");
        require(reopened.findChild<QLabel *>("developmentModified")->isHidden(),
                "remembered path must not expose local file time while System is selected");
        require(!reopened.findChild<DevelopmentCore *>()->local(), "remembered path must not launch a daemon");
        QFile receipt(qEnvironmentVariable("BIMERON_TEST_RESTART_RECEIPT"));
        require(receipt.open(QIODevice::WriteOnly), "restart receipt");
        receipt.write("development");
        return 0;
    }
    testRouting();
    testServerIdentity();
    NativeIKEv2TransportTest::run();
    NativeIKEv2SessionTest::run();
    ConnectionManagementTest::profileGeometry(app, temporary.filePath("profile-geometry.png"));
    ConnectionManagementTest::endpointPingLayout();
#ifdef Q_OS_WIN
    ConnectionManagementTest::wintunModeSelector();
    ConnectionManagementTest::wintunReset();
#endif
    ConnectionManagementTest::diagnosticContract();
    ConnectionManagementTest::run();
    ConnectionManagementTest::geoDataReconnect();
    ConnectionManagementTest::serviceManagementFreshCheck();
    ConnectionManagementTest::serviceDialogPlacement();
    ConnectionManagementTest::geoDataManagerStates();
    ConnectionManagementTest::autoConnectSelector();
    ConnectionManagementTest::xraySubscriptionFromAddProfile();
    ConnectionManagementTest::xraySubscriptionNavigation();
    ConnectionManagementTest::xraySubscriptionSummaryFlags();
    ConnectionManagementTest::profileEditorInlineFlag();
    ConnectionManagementTest::connectedProfileSelection();
    ConnectionManagementTest::xraySubscriptionEdit();
    ConnectionManagementTest::xrayManagedHttps();
    ConnectionManagementTest::xrayJsoncCandidate();
    ConnectionManagementTest::geoDataDefaults();
    ConnectionManagementTest::geoDataRoutingNotice();
    ConnectionManagementTest::sharedGeoDataPreparation();
    ConnectionManagementTest::settingsGeoDataChecking();
    ConnectionManagementTest::ipcErrorPrivacy();
    ConnectionManagementTest::reconnectProgress();
    ConnectionManagementTest::captivePortalHint();
    ConnectionManagementTest::wireGuardReservedRuntime();
    ReconnectPolicyTest::run();
    require(ReconnectPolicyTest::failures == 0, "reconnect policy model");
    CoreUpdatePromptTest::run();
    require(CoreUpdatePromptTest::failures == 0, "core update prompt");
    ConnectionManagementTest::reconnectPolicyView();
#ifdef Q_OS_WIN
    ConnectionManagementTest::emergencyRecoveryView();
#endif
    ConnectionManagementTest::inactiveSessionProfileRemoval();
    DevelopmentCore backend(temporary.filePath("missing-helper"));
    bool completed = false;
    QObject::connect(&backend, &DevelopmentCore::completed, &backend, [&](bool success) {
        require(!success, "invalid executable must fail");
        completed = true;
    });
    backend.select("relative-core");
    require(completed && !backend.busy() && !backend.needsCleanup(), "invalid path cannot acquire a daemon or service");
    const QString receipt = temporary.filePath("restart");
    qputenv("BIMERON_TEST_RESTART_RECEIPT", receipt.toUtf8());
    MainWindow window;
    auto *client = window.findChild<CoreClient *>();
    require(client, "window IPC client");
    const QString isolatedEndpoint = "bimeron-redaction-" + QUuid::createUuid().toString();
    client->setEndpoint(isolatedEndpoint);
    client->replied("hello", QJsonObject{{"instance", "redaction"}, {"status", QJsonObject{{"State", "disconnected"}}}});
    const QJsonObject secretEvent{{"Code", "future://SENTINEL"}, {"Message", "Password = SENTINEL"}};
    const QJsonObject freeTextEvent{{"Message", "SENTINEL"}};
    client->replied("events", QJsonObject{{"instance", "redaction"}, {"status", QJsonObject{{"State", "disconnected"}}}, {"events", QJsonArray{
        QJsonObject{{"event", secretEvent}}, QJsonObject{{"event", freeTextEvent}}}}});
    client->setEndpoint(isolatedEndpoint);
    client->replied("status", QJsonObject{{"instance", "redaction"}, {"status", QJsonObject{{"State", "failed"}, {"LastError", "{\"answers\":[\"SENTINEL\"]}"}}}});
    client->setEndpoint(isolatedEndpoint);
    const QString fallback = QCoreApplication::translate("MainWindow", "The requested action could not be completed.");
    bool diagnosticShown = false;
    QTimer::singleShot(0, [&] {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        require(box, "Core error dialog");
        diagnosticShown = box->text() == fallback && box->detailedText().isEmpty() && box->textFormat() == Qt::PlainText;
        box->accept();
    });
    client->replied("start", QJsonObject{{"instance", "redaction"}, {"status", QJsonObject{{"State", "failed"}}}, {"error", "UNKNOWN_IPC_MARKER"}});
    require(diagnosticShown, "unknown IPC error uses the plain-text fallback");
    const auto *log = window.findChild<QTextEdit *>("journalLog");
    require(log && log->toPlainText().contains(fallback) && !log->toPlainText().contains("UNKNOWN_IPC_MARKER"), "Journal records the fallback and omits the unknown IPC error");
    client->setEndpoint(isolatedEndpoint);
#ifdef Q_OS_WIN
    window.setProperty("developmentRestartWithoutElevation", true);
#endif
    auto *pages = window.findChild<QStackedWidget *>("mainPages");
    require(pages && pages->count() == 4, "ordinary launch must hide development");
    auto *label = window.findChild<QLabel *>("desktopVersion");
    require(label && label->cursor().shape() == Qt::ArrowCursor && label->toolTip().isEmpty(), "activation must have no affordance");
    const auto release = [label](Qt::MouseButton button) {
        QMouseEvent event(QEvent::MouseButtonRelease, QPointF(1, 1), QPointF(1, 1), button, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(label, &event);
    };
    release(Qt::RightButton);
    for (int click = 0; click < 4; ++click) release(Qt::LeftButton);
    require(pages->count() == 4 && !QFile::exists(receipt), "first four clicks must be silent");
    QTimer::singleShot(0, &app, [&] { release(Qt::LeftButton); });
    QTimer::singleShot(5000, &app, [] { qFatal("unlock did not restart"); });
    app.exec();
    require(waitFor([&] { return QFile::exists(receipt); }, 5000), "fifth click must launch development session");
    return 0;
}
