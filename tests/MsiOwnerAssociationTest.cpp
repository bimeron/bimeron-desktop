#include "MsiCoordinatorAssociation.h"
#include <QCoreApplication>
#include <QLocalServer>
#include <future>
#include <thread>

static bool scenario(bool deny, bool wrongId) {
    const QString name = "Bimeron.QA91." + QUuid::createUuid().toString(QUuid::Id128);
    std::promise<bool> ready;
    auto listening = ready.get_future();
    std::promise<void> consumed;
    auto received = consumed.get_future();
    bool serverOk = false;
    std::jthread server([&] {
        QLocalServer listener;
        ready.set_value(listener.listen(name));
        if (!listener.waitForNewConnection(3000)) return;
        std::unique_ptr<QLocalSocket> peer(listener.nextPendingConnection());
        for (int step = 0; step < 2; ++step) {
            while (!peer->canReadLine()) if (!peer->waitForReadyRead(3000)) return;
            auto req = QJsonDocument::fromJson(peer->readLine()).object();
            if (req.take("command") != (step ? "execute_msi_core_update" : "prepare_msi_core_update")) return;
            const auto payload = req.take("payload").toObject();
            if (!step) {
                if (!peer->bytesAvailable() && !peer->waitForReadyRead(3000)) return;
                if (peer->read(1) != "x") return;
            } else if (payload.size() != 2 || !payload.contains("origin_exit") || !payload.contains("staged_msi")) return;
            QByteArray batch;
            auto reply = [&](const char *outcome, const char *phase) {
                req["msi_outcome"] = outcome;
                req["core_phase"] = phase;
                if (step && wrongId) req["id"] = "foreign";
                batch += QJsonDocument(req).toJson(QJsonDocument::Compact) + '\n';
            };
            if (!step) reply("pending", "prepared");
            else if (deny) reply("terminal_failure", "blocked");
            else { reply("pending", "installing"); reply("terminal_success", "eligible"); }
            if (peer->write(batch) != batch.size()) return;
            while (peer->bytesToWrite()) if (!peer->waitForBytesWritten(3000)) return;
        }
        serverOk = received.wait_for(std::chrono::seconds(12)) == std::future_status::ready;
    });
    if (!listening.get()) return false;
    auto socket = std::make_unique<QLocalSocket>();
    socket->connectToServer(name);
    if (!socket->waitForConnected(3000)) return false;
    MsiCoordinatorAssociation session(std::move(socket), "operation", "instance");
    if (!session.prepare({}, "x") || !session.originExited(true, 0)) return false;
    int progress = 0;
    using Result = MsiCoordinatorAssociation::InstallResult;
    auto r = session.execute({}, [&]{ ++progress; });
    consumed.set_value();
    server.join();
    return serverOk && progress == (!deny && !wrongId) &&
        r == (wrongId ? Result::Unknown : deny ? Result::Blocked : Result::Success) &&
        session.execute({}, []{}) == Result::Unknown;
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    return scenario(false, false) && scenario(true, false) && scenario(false, true) ? 0 : 1;
}
