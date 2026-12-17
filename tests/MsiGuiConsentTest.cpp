#include "MsiGuiConsent.h"
#include <QAbstractButton>
#include <QMenu>
#include <QKeyEvent>
#include <QApplication>
#include <QLocalServer>
#include <QTimer>
#include <future>
#include <thread>

namespace {
const QString operation(32, 'a'), instance(32, 'b'), digest(64, 'c');
const QString pipeName = QUuid::createUuid().toString(QUuid::Id128);
struct Counts { int queries = 0, applies = 0, dialogs = 0; } counts;

void serve(std::promise<bool> ready) {
    QLocalServer server;
    ready.set_value(server.listen(pipeName));
    for (int pass = 0; pass < 2; ++pass) {
        if (!server.waitForNewConnection(5000)) return;
        auto *socket = server.nextPendingConnection();
        while (socket->state() == QLocalSocket::ConnectedState) {
            if (!socket->canReadLine() && !socket->waitForReadyRead(5000)) break;
            if (!socket->canReadLine()) continue;
            const auto frame = QJsonDocument::fromJson(socket->readLine()).object();
            if (frame["command"] == "apply_msi_core_update") ++counts.applies;
            if (frame["command"] != "query_msi_core_update" || frame["operation_id"] != operation ||
                frame["source_instance"] != instance || frame["payload"] != QJsonValue(QJsonObject{}))
                qFatal("Unexpected request");
            ++counts.queries;
            auto response = frame;
            response.remove("command");
            response.remove("payload");
            response["core_phase"] = "eligible";
            response["msi_outcome"] = "terminal_success";
            response["consent_target"] = QJsonObject{{"target_core_version", "1.2.3"}, {"target_core_sha256", digest}};
            socket->write(QJsonDocument(response).toJson(QJsonDocument::Compact) + '\n');
            socket->flush();
        }
    }
}
}

quint32 MsiGuiConsent::connectTestSource(QLocalSocket &socket) {
    socket.connectToServer(pipeName);
    ULONG pid = 0;
    if (!socket.waitForConnected(5000) ||
        !GetNamedPipeServerProcessId(reinterpret_cast<HANDLE>(socket.socketDescriptor()), &pid) ||
        pid != GetCurrentProcessId()) return 0;
    return pid;
}

void exerciseReviewMenu(QMenu *menu, QAction *review) {
    QDir state(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation));
    std::promise<bool> ready;
    auto listening = ready.get_future();
    std::thread worker(serve, std::move(ready));
    if (!listening.get()) qFatal("Fixture could not listen");
    for (int pass = 0; pass < 2; ++pass) {
        QTimer::singleShot(0, [] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!box || !box->text().contains(operation) || !box->text().contains(digest))
                qFatal("Missing eligible operation dialog");
            ++counts.dialogs;
            box->button(QMessageBox::No)->click();
        });
        menu->setActiveAction(review);
        QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QApplication::sendEvent(menu, &enter);
        QSettings consent(state.filePath("msi-apply.ini"), QSettings::IniFormat);
        if (consent.status() != QSettings::NoError || !consent.allKeys().isEmpty())
            qFatal("Consent store is unreadable or contains a record");
    }
    worker.join();
    if (counts.dialogs != 2 || counts.queries != 2 || counts.applies != 0) qFatal("Unexpected review counts");
    qInfo("Review=2 No=2 Query=%d Apply=%d consent_records=0", counts.queries, counts.applies);
}
