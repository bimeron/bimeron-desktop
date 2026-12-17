#include <QtGlobal>
#include <QScopeGuard>
#ifdef Q_OS_WIN
#include "../src/WindowsLocalSocksAuthBackend.h"
using Backend = WindowsLocalSocksAuthBackend;
#else
#include "../src/LinuxLocalSocksAuthBackend.h"
using Backend = LinuxLocalSocksAuthBackend;
#endif

int main() {
    if (qgetenv("RUNNER_ENVIRONMENT") != "github-hosted" ||
        qgetenv("BIMERON_STORE_SMOKE") != "1") return 1;

    Backend backend;
    const auto id = QUuid::createUuid();
    const QString name = QStringLiteral("ci-user"), secret = QStringLiteral("ci-password");
    QString user, password;
    if (!backend.create(id, name, secret)) return 2;
    auto cleanup = qScopeGuard([&] { backend.erase(id); });
    if (!backend.load(id, user, password) || user != name || password != secret) return 3;
    if (!backend.erase(id)) return 4;
    cleanup.dismiss();
    return backend.load(id, user, password) ? 5 : 0;
}
