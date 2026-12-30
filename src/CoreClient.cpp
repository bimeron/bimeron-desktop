#include "CoreClient.h"

#ifdef BIMERON_CONTROL_FIXTURE_ENDPOINTS
#include <QCoreApplication>
#endif
#include <QFileInfo>
#include <QJsonDocument>
#include <QTimer>
#include <QUuid>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include "RecoveryProof.h"
#include <QEventLoop>
#endif

using namespace ControlServerIdentity;

CoreClient::CoreClient(QObject *parent) : QObject(parent) {}

QString CoreClient::systemEndpoint() {
#ifdef Q_OS_WIN
#ifdef BIMERON_CONTROL_FIXTURE_ENDPOINTS
    const auto fixture = qApp ? qApp->property("testSystemPipe").toString() : QString{};
    if (!fixture.isEmpty()) return fixture;
#endif
    return windowsServicePipe;
#elif defined(Q_OS_LINUX)
    return unixControlSocket;
#else
    return QStringLiteral("/var/run/bimeron/control.sock");
#endif
}

QString CoreClient::endpoint() const {
    return endpoint_.isEmpty() ? systemEndpoint() : endpoint_;
}

Endpoint CoreClient::policy() const {
#ifdef Q_OS_WIN
    const Endpoint production = classifyWindows(endpoint());
#else
    const Endpoint production = classifyUnix(endpoint());
#endif
#ifdef BIMERON_CONTROL_FIXTURE_ENDPOINTS
    if (testPolicy_ != Endpoint::Unknown) return testPolicy_;
    if (production == Endpoint::Unknown) return Endpoint::Fixture;
#endif
    return production;
}

void CoreClient::setSocket(QLocalSocket *socket) {
    socket_ = socket;
#if defined(Q_OS_WIN) && (defined(BIMERON_EXPERIMENTAL_RECOVERY_PROOF) || defined(BIMERON_CONTROL_FIXTURE_ENDPOINTS))
    emit busyChanged();
#endif
}

void CoreClient::setEndpoint(const QString &endpoint, qint64 expectedProcess) {
    if (socket_) {
        socket_->disconnect(this);
        socket_->abort();
        socket_->deleteLater();
        setSocket(nullptr);
    }
    input_.clear();
    endpoint_ = endpoint;
    expectedProcess_ = expectedProcess;
}

#ifdef Q_OS_WIN
QByteArray CoreClient::recoveryEvidence(PipeObservation &service, const QByteArray &request, int timeoutMs) {
    if (timeoutMs <= 0 || timeoutMs > 6000) return {};
    QDeadlineTimer deadline(timeoutMs, Qt::PreciseTimer);
    CoreClient client;
    client.setEndpoint(windowsServicePipe, service.serviceProcess);
    QString command = "hello";
    QJsonObject args;
    if (!request.isEmpty()) {
        args = BrokerProof::frame(request, 1024);
        command = "verify_recovery_broker";
        if (!service.serviceProcess || args.value("command") != command
            || BrokerProof::proofRequest(args.value("id").toString(), args.value("nonce").toString(),
                                        args.value("recovery_identity").toObject()) != request) return {};
    }
    QEventLoop loop;
    bool ok = false;
    connect(&client, &CoreClient::replied, &loop, [&] { ok = true; loop.quit(); });
    connect(&client, &CoreClient::failed, &loop, &QEventLoop::quit);
    if (client.request(command, args, timeoutMs, Qt::PreciseTimer) && client.busy())
        loop.exec(QEventLoop::ExcludeUserInputEvents);
    if (!ok || deadline.hasExpired() || serviceTrust(client.observedService_, service.serviceProcess) != ServiceTrust::Trusted)
        return {};
    service = client.observedService_;
    return client.input_;
}
#endif

bool CoreClient::request(const QString &command, const QJsonObject &arguments, int timeoutMs, std::optional<Qt::TimerType> timerType) {
    if (socket_)
        return false;
    command_ = command;
    input_.clear();
#ifdef BIMERON_BROKER_PROOF_TEST
    requestId_ = QUuid::createUuid().toString(QUuid::Id128);
#else
    requestId_ = QUuid::createUuid().toString(QUuid::WithoutBraces).left(32);
#endif
#ifdef Q_OS_WIN
    if (command == "verify_recovery_broker") requestId_ = arguments.value("id").toString();
#endif
    QJsonObject body{{"version", 1}, {"id", requestId_}, {"command", command}};
    for (auto it = arguments.begin(); it != arguments.end(); ++it)
        body.insert(it.key(), it.value());
    QByteArray payload = QJsonDocument(body).toJson(QJsonDocument::Compact) + '\n';
    if (payload.size() > 16 * 1024) {
        const QString message = tr("The core request exceeds the allowed size");
        emit failed(command, Failure::TooLarge, message);
        emit unavailable(message);
        return false;
    }

    QByteArray pendingStart;
    QString startId;
    const QString instance = arguments.value("instance").toString();
    if (arguments.contains("socks_auth")) {
        const auto auth = arguments.value("socks_auth").toObject();
        const auto validCredential = [](const QJsonValue &value) {
            const QString text = value.toString();
            return !text.isEmpty() && text.toUtf8().size() <= 255
                && QString::fromUtf8(text.toUtf8()) == text;
        };
        if (command != "start" || instance.isEmpty() || auth.size() != 2
            || !validCredential(auth.value("username")) || !validCredential(auth.value("password"))
            || arguments.contains("id") || arguments.contains("command") || arguments.contains("version")) {
            const QString message = tr("Invalid authenticated Core start request");
            emit failed(command, Failure::InvalidResponse, message);
            emit unavailable(message);
            return false;
        }
        pendingStart.swap(payload);
        startId = requestId_;
        requestId_ = QUuid::createUuid().toString(QUuid::WithoutBraces).left(32);
        const QJsonObject hello{{"version", 1}, {"id", requestId_}, {"command", "hello"},
                                {"socks_auth_start_v1", true}};
        payload = QJsonDocument(hello).toJson(QJsonDocument::Compact) + '\n';
    }

    setSocket(new QLocalSocket(this));
    auto *current = socket_;
    current->setReadBufferSize(256 * 1024 + 1);
    connect(current, &QLocalSocket::readyRead, this, [this, current, pendingStart, startId, instance]() mutable {
        if (socket_ != current) return;
        input_ += current->readAll();
        if (input_.size() > 256 * 1024) {
            finishError(tr("The core response exceeds the allowed size"), Failure::TooLarge);
            return;
        }
        const qsizetype lf = input_.indexOf('\n');
        if (lf < 0)
            return;
        QJsonParseError error;
        const auto document = QJsonDocument::fromJson(input_.left(lf), &error);
        if (error.error != QJsonParseError::NoError || !document.isObject()) {
            finishError(tr("Core returned invalid JSON"), Failure::InvalidResponse);
            return;
        }
        const QJsonObject response = document.object();
        if (response.value("version") != QJsonValue(1)) {
            finishError(tr("The GUI and core protocol versions are incompatible"), Failure::Incompatible);
            return;
        }
        if (response.value("id").toString() != requestId_) {
            finishError(tr("Incompatible response from core"), Failure::InvalidResponse);
            return;
        }
        if (!pendingStart.isEmpty()) {
            const auto capabilities = response.value("capabilities").toObject();
            if (response.contains("error") || response.value("instance") != QJsonValue(instance)
                || capabilities.value("socks_auth_start_v1") != QJsonValue(1)
                || response.value("socks_auth_start_v1") != QJsonValue(true)
                || input_.size() != lf + 1 || current->state() != QLocalSocket::ConnectedState) {
                finishError(tr("Core did not confirm authenticated start"), Failure::Incompatible);
                return;
            }
            input_.clear();
            requestId_ = startId;
            QByteArray frame;
            frame.swap(pendingStart);
            if (current->write(frame) != frame.size()) {
                finishError(tr("Core unavailable"));
                return;
            }
            current->flush();
            return;
        }
        const QString command = command_;
        socket_->disconnect(this);
        socket_->deleteLater();
        setSocket(nullptr);
        emit replied(command, response);
    });
    connect(current, &QLocalSocket::errorOccurred, this, [this, current](QLocalSocket::LocalSocketError error) {
        if (socket_ == current)
            finishError(error == QLocalSocket::SocketAccessError ? tr("Access to Core was denied") : tr("Core unavailable"),
                        error == QLocalSocket::SocketAccessError ? Failure::AccessDenied : Failure::Transport);
    });
    const auto timeout = [this, current] {
        if (socket_ == current)
            finishError(tr("Core did not respond in time"), Failure::Timeout);
    };
    if (timerType) QTimer::singleShot(timeoutMs, *timerType, current, timeout);
    else QTimer::singleShot(timeoutMs, current, timeout);
    connectVerified(current, payload, timeoutMs);
    return true;
}

// The server identity is verified before the first byte is written. A failed
// check closes the endpoint and never falls back to another one.
void CoreClient::connectVerified(QLocalSocket *socket, const QByteArray &payload, int timeoutMs, quint64 pipeDeadline) {
    const Endpoint kind = policy();
    if (kind == Endpoint::Unknown) { finishUntrusted(QStringLiteral("unrecognized control endpoint")); return; }
#ifndef Q_OS_WIN
    Q_UNUSED(pipeDeadline);
#endif
#ifdef Q_OS_WIN
    // Open the pipe directly: QLocalSocket cannot request identification-only
    // SQOS, which keeps the server from impersonating this user. GENERIC_READ
    // includes the READ_CONTROL needed to read the pipe owner.
    const QString name = endpoint();
    const std::wstring path = (name.startsWith(QStringLiteral("\\\\")) ? name : QStringLiteral("\\\\.\\pipe\\") + name).toStdWString();
    const ULONGLONG now = GetTickCount64();
    const ULONGLONG deadline = pipeDeadline ? pipeDeadline : now + ULONGLONG(qBound(0, timeoutMs, 5000));
    HANDLE pipe = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                              FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        if (error == ERROR_ACCESS_DENIED) { finishError(tr("Access to Core was denied"), Failure::AccessDenied); return; }
        if (error != ERROR_PIPE_BUSY) { finishError(tr("Core unavailable")); return; }
        if (now >= deadline) { finishError(tr("Core did not respond in time"), Failure::Timeout); return; }

        // A stalled service can leave every pipe instance in use. Keep the UI
        // event loop running while waiting for a fresh authenticated connection.
        const QString requestId = requestId_;
        QTimer::singleShot(int(qMin<ULONGLONG>(50, deadline - now)), this,
            [this, socket, payload, timeoutMs, deadline, requestId] {
                if (socket_ == socket && requestId_ == requestId)
                    connectVerified(socket, payload, timeoutMs, deadline);
            });
        return;
    }
    QString mismatch;
    Failure failure = Failure::Untrusted;
    quintptr serverProcess = 0; // Console daemon: retained while the socket lives.
    if (kind == Endpoint::Service) {
        const PipeObservation observed = observePipe(reinterpret_cast<quintptr>(pipe), kind);
        observedService_ = observed;
        if (serviceTrust(observed, quint32(expectedProcess_), &mismatch) == ServiceTrust::NotRunning)
            failure = Failure::ServiceNotRunning;
        if (!mismatch.isEmpty() && legacyServiceOwner(observed))
            mismatch += QStringLiteral("; the service predates server identity checks and needs to be updated or repaired");
    } else if (kind == Endpoint::Console) {
        mismatch = consoleMismatch(observePipe(reinterpret_cast<quintptr>(pipe), kind, &serverProcess),
                                   currentUserSid(), quint32(expectedProcess_));
    } else if (expectedProcess_) {
        ULONG server = 0;
        if (!GetNamedPipeServerProcessId(pipe, &server) || qint64(server) != expectedProcess_)
            mismatch = QStringLiteral("server process %1, expected %2").arg(server).arg(expectedProcess_);
    }
    if (!mismatch.isEmpty()) {
        if (serverProcess) CloseHandle(reinterpret_cast<HANDLE>(serverProcess));
        CloseHandle(pipe);
        finishUntrusted(mismatch, failure);
        return;
    }
    // The verified daemon process handle lives as long as this connection, so
    // its process ID cannot be reused while requests are exchanged.
    if (serverProcess)
        connect(socket, &QObject::destroyed, [serverProcess] { CloseHandle(reinterpret_cast<HANDLE>(serverProcess)); });
    // QLocalSocket takes ownership of the verified overlapped handle.
    if (!socket->setSocketDescriptor(reinterpret_cast<qintptr>(pipe), QLocalSocket::ConnectedState, QIODevice::ReadWrite)) {
        finishError(tr("Core unavailable"));
        return;
    }
    socket->write(payload);
    socket->flush();
#else
    Q_UNUSED(timeoutMs);
    const QString path = endpoint();
    if (kind == Endpoint::Console) { finishUntrusted(QStringLiteral("unrecognized control endpoint")); return; }
    if (kind == Endpoint::Service) {
        QString diagnostic;
        switch (pathState(observePath(QFileInfo(path).path(), path), &diagnostic)) {
        case PathState::Missing: finishError(tr("Core unavailable")); return;
        case PathState::Untrusted: finishUntrusted(diagnostic); return;
        case PathState::Trusted: break;
        }
    }
    connect(socket, &QLocalSocket::connected, this, [this, socket, payload, kind] {
        if (socket_ != socket) return;
        quint32 uid = 0;
        qint64 pid = 0;
        const bool readable = peerCredentials(int(socket->socketDescriptor()), &uid, &pid);
        QString mismatch;
        if (kind == Endpoint::Service) mismatch = peerMismatch(readable, uid, pid, expectedProcess_);
        else if (expectedProcess_ && (!readable || pid != expectedProcess_))
            mismatch = QStringLiteral("peer process %1, expected %2").arg(pid).arg(expectedProcess_);
        if (!mismatch.isEmpty()) { finishUntrusted(mismatch); return; }
        socket->write(payload);
        socket->flush();
    });
    socket->connectToServer(path, QIODevice::ReadWrite);
#endif
}

void CoreClient::finishUntrusted(const QString &diagnostic, Failure reason) {
    finishError(tr("The Core control server could not be verified; nothing was sent (control_server_untrusted): %1")
                    .arg(diagnostic), reason);
}

void CoreClient::finishError(const QString &message, Failure reason) {
    if (!socket_)
        return;
    socket_->disconnect(this);
    socket_->abort();
    socket_->deleteLater();
    setSocket(nullptr);
    emit failed(command_, reason, message);
    emit unavailable(message);
}
