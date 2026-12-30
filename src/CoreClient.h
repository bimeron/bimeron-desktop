#pragma once

#define BIMERON_CORECLIENT_SOCKS_AUTH_START_V1 1

#include "ControlServerIdentity.h"

#include <QJsonObject>
#include <QLocalSocket>
#include <QObject>
#include <optional>

class CoreClient final : public QObject {
    Q_OBJECT
public:
    // Untrusted and ServiceNotRunning: the endpoint failed the server identity
    // check and nothing was written (control_server_untrusted). ServiceNotRunning
    // means SCM reports no running BimeronCore process for the service pipe; it
    // is presented like a service that is not running yet.
    enum class Failure { Transport, AccessDenied, Timeout, Incompatible, InvalidResponse, Untrusted, TooLarge,
                         ServiceNotRunning };
    Q_ENUM(Failure)
    explicit CoreClient(QObject *parent = nullptr);
    bool busy() const { return socket_ != nullptr; }
    const QString &lastRequestId() const { return requestId_; }
    static QString systemEndpoint();
#ifdef Q_OS_WIN
    // Empty request selects a fresh hello. The only other permitted request is a broker proof.
    static QByteArray recoveryEvidence(ControlServerIdentity::PipeObservation &service,
                                       const QByteArray &request = {}, int timeoutMs = 6000);
#endif
    void setEndpoint(const QString &endpoint = {}, qint64 expectedProcess = 0);
    void cancel() { setEndpoint(endpoint_, expectedProcess_); }
    bool request(const QString &command, const QJsonObject &arguments = {}, int timeoutMs = 5000,
                 std::optional<Qt::TimerType> timerType = std::nullopt);
#ifdef BIMERON_CONTROL_FIXTURE_ENDPOINTS
    // Applies a production identity policy to a fixture endpoint.
    void setIdentityPolicyForTesting(ControlServerIdentity::Endpoint policy) { testPolicy_ = policy; }
#endif

signals:
    void busyChanged();
    void replied(QString command, QJsonObject response);
    void unavailable(QString message);
    void failed(QString command, CoreClient::Failure reason, QString message);

private:
    void setSocket(QLocalSocket *socket);
    QString endpoint() const;
    ControlServerIdentity::Endpoint policy() const;
    void finishError(const QString &message, Failure reason = Failure::Transport);
    void finishUntrusted(const QString &diagnostic, Failure reason = Failure::Untrusted);
    void connectVerified(QLocalSocket *socket, const QByteArray &payload, int timeoutMs, quint64 pipeDeadline = 0);

    QLocalSocket *socket_ = nullptr;
    QByteArray input_;
#ifdef Q_OS_WIN
    ControlServerIdentity::PipeObservation observedService_;
#endif
    QString command_;
    QString requestId_;
    QString endpoint_;
    qint64 expectedProcess_ = 0;
#ifdef BIMERON_CONTROL_FIXTURE_ENDPOINTS
    ControlServerIdentity::Endpoint testPolicy_ = ControlServerIdentity::Endpoint::Unknown;
#endif
};
