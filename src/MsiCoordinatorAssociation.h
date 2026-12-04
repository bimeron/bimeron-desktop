#pragma once

#include <QDeadlineTimer>
#include <QEventLoop>
#include <QTimer>
#include <functional>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QUuid>
#include <memory>
#include <optional>

// The caller authenticates and transfers this exact connected socket for
// the entire MSI attempt. This client never opens or replaces the connection.
class MsiCoordinatorAssociation final {
public:
    MsiCoordinatorAssociation(std::unique_ptr<QLocalSocket> socket, QString operation, QString instance)
        : socket_(std::move(socket)), operation_(std::move(operation)), instance_(std::move(instance)) {
        if (socket_) socket_->setReadBufferSize(65537);
    }
    Q_DISABLE_COPY_MOVE(MsiCoordinatorAssociation)

    bool prepare(const QJsonObject &payload, const QByteArray &documents, const QUuid &correlation = QUuid::createUuid(), QJsonObject *staged = nullptr) {
        if (phase_ != Fresh) return false;
        phase_ = Finished;
        if (documents.isEmpty() || documents.size() > 139620 ||
            !exchange("prepare_msi_core_update", payload, documents, "pending", "prepared", correlation, staged)) return false;
        phase_ = Prepared;
        return true;
    }

    enum class InstallResult { Success, Blocked, Unknown };

    InstallResult execute(const QJsonObject &staged, const std::function<void()> &installing) {
        if (phase_ != OriginExited) return InstallResult::Unknown;
        phase_ = Finished;
        const auto id = QUuid::createUuid().toString(QUuid::Id128);
        const QJsonObject payload{{"origin_exit", QJsonObject{{"ack", true}, {"exit_code", 0}}},
                                  {"staged_msi", staged}};
        const QJsonObject request{{"contract", 1}, {"command", "execute_msi_core_update"}, {"id", id},
                                  {"operation_id", operation_}, {"source_instance", instance_}, {"payload", payload}};
        const auto frame = QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n';
        if (!socket_ || socket_->state() != QLocalSocket::ConnectedState || socket_->bytesAvailable() ||
            socket_->bytesToWrite() || socket_->write(frame) != frame.size()) return InstallResult::Unknown;
        QDeadlineTimer sendDeadline(10000);
        while (socket_->bytesToWrite()) {
            if (sendDeadline.hasExpired() || !socket_->waitForBytesWritten(int(sendDeadline.remainingTime())))
                return InstallResult::Unknown;
        }
        bool started = false;
        QDeadlineTimer deadline(10000);
        while (true) {
            if (!socket_->canReadLine()) {
                if (socket_->bytesAvailable() >= 65536 || socket_->state() != QLocalSocket::ConnectedState)
                    return InstallResult::Unknown;
                if (socket_->bytesAvailable() && deadline.isForever()) deadline = QDeadlineTimer(10000);
                if (deadline.hasExpired()) return InstallResult::Unknown;
                QEventLoop loop;
                QTimer timer;
                timer.setSingleShot(true);
                QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
                QObject::connect(socket_.get(), &QLocalSocket::readyRead, &loop, &QEventLoop::quit);
                QObject::connect(socket_.get(), &QLocalSocket::disconnected, &loop, &QEventLoop::quit);
                if (!deadline.isForever()) timer.start(int(deadline.remainingTime()));
                loop.exec();
                continue;
            }
            const auto line = socket_->readLine(65537);
            if (!line.endsWith('\n') || line.size() > 65536 || !line.isValidUtf8() || line.count(':') != 6)
                return InstallResult::Unknown;
            auto reply = QJsonDocument::fromJson(line).object();
            const auto outcome = reply.take("msi_outcome").toString();
            const auto phase = reply.take("core_phase").toString();
            if (reply != QJsonObject{{"contract", 1}, {"id", id}, {"operation_id", operation_},
                                     {"source_instance", instance_}}) return InstallResult::Unknown;
            if (!started && outcome == "pending" && phase == "installing") {
                started = true;
                installing();
                deadline = QDeadlineTimer(QDeadlineTimer::Forever);
                continue;
            }
            if (socket_->bytesAvailable()) return InstallResult::Unknown;
            if (started && outcome == "terminal_success" && phase == "eligible") return InstallResult::Success;
            if (outcome == "terminal_failure" && phase == "blocked") return InstallResult::Blocked;
            return InstallResult::Unknown;
        }
    }

    bool originExited(bool acknowledged, std::optional<unsigned long> observedExit) {
        if (phase_ != Prepared || !acknowledged || observedExit != 0UL) return false;
        phase_ = OriginExited;
        return true;
    }

private:
    bool exchange(const QString &command, const QJsonObject &payload, const QByteArray &documents,
                  const QString &outcome, const QString &corePhase, const QUuid &correlation = QUuid::createUuid(), QJsonObject *staged = nullptr) {
        if (correlation.isNull()) return false;
        const auto id = correlation.toString(QUuid::Id128);
        const QJsonObject request{{"contract", 1}, {"command", command}, {"id", id},
            {"operation_id", operation_}, {"source_instance", instance_}, {"payload", payload}};
        const auto frame = QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n';
        const auto expected = QJsonObject{{"contract", 1}, {"id", id}, {"operation_id", operation_},
            {"source_instance", instance_}, {"msi_outcome", outcome}, {"core_phase", corePhase}};
        if (!socket_ || frame.size() > 65536 || socket_->state() != QLocalSocket::ConnectedState ||
            socket_->bytesAvailable() || socket_->bytesToWrite()) return false;
        QDeadlineTimer deadline(10000, Qt::PreciseTimer);
        const auto bytes = frame + documents;
        if (socket_->write(bytes) != bytes.size()) return false;
        while (socket_->bytesToWrite()) {
            if (deadline.hasExpired() || !socket_->waitForBytesWritten(int(deadline.remainingTime()))) return false;
        }
        QByteArray reply;
        while (!deadline.hasExpired()) {
            if (!socket_->bytesAvailable() && !socket_->waitForReadyRead(int(deadline.remainingTime()))) return false;
            reply += socket_->read(65537 - reply.size());
            if (reply.size() > 65536 || socket_->bytesAvailable()) return false;
            if (!reply.contains('\n')) continue;
            // All six response values are fixed protocol atoms or hex IDs.
            // Counting separators also rejects duplicate members collapsed by Qt.
            auto received = QJsonDocument::fromJson(reply).object();
            QJsonObject descriptor;
            if (staged) descriptor = received.take("staged_msi").toObject();
            if (staged && descriptor.size() != 3) return false;
            const bool valid = reply.endsWith('\n') && reply.count('\n') == 1 && reply.count(':') == (staged ? 10 : 6) &&
                   reply.isValidUtf8() && received == expected;
            if (valid && staged) *staged = descriptor;
            return valid;
        }
        return false;
    }

    const std::unique_ptr<QLocalSocket> socket_;
    const QString operation_, instance_;
    enum Phase { Fresh, Prepared, OriginExited, Finished } phase_ = Fresh;
};
