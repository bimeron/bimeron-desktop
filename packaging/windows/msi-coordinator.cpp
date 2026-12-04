#include "ControlServerIdentity.h"
#include "LocalMsiOffer.h"
#include "HeldStagedMsi.h"
#include <shlobj.h>
#include "MsiOriginExit.h"
#include "msi-launch.h"
#include <msi.h>
#include "msi-handoff-outcome.h"
#include "msi-handoff-lab-process.h"
#include "MsiCoordinatorAssociation.h"
#include <QCoreApplication>
#include <QTextStream>
#include <tlhelp32.h>

namespace {
QString previousProduct() {
    constexpr auto upgrade = L"{E93DE42D-1F4F-4227-8056-1086581CCE51}";
    wchar_t product[39]{}, extra[39]{};
    if (MsiEnumRelatedProductsW(upgrade, 0, 0, product) != ERROR_SUCCESS ||
        MsiEnumRelatedProductsW(upgrade, 0, 1, extra) != ERROR_NO_MORE_ITEMS) return {};
    DWORD length = 0;
    if (MsiGetProductInfoExW(product, nullptr, MSIINSTALLCONTEXT_MACHINE, L"PackageCode",
                             nullptr, &length) != ERROR_SUCCESS || !length) return {};
    return QString::fromWCharArray(product);
}

QString registeredGui(const QJsonObject &target) {
    const auto product = target.value("product_code").toString().toStdWString();
    const auto component = target.value("gui_component_code").toString().toStdWString();
    wchar_t package[64]{}, path[32768]{};
    DWORD length = std::size(package);
    if (MsiGetProductInfoExW(product.c_str(), nullptr, MSIINSTALLCONTEXT_MACHINE, L"PackageCode",
                             package, &length) != ERROR_SUCCESS ||
        QString::fromWCharArray(package, length) != target.value("package_code").toString()) return {};
    length = std::size(path);
    if (MsiGetComponentPathExW(product.c_str(), component.c_str(), nullptr, MSIINSTALLCONTEXT_MACHINE,
                              path, &length) != INSTALLSTATE_LOCAL) return {};
    return QString::fromWCharArray(path, length);
}
}

int main(int argc, char **argv) {
    if (!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32)) return 2;
    qunsetenv("QT_PLUGIN_PATH");
    qunsetenv("QT_QPA_PLATFORM_PLUGIN_PATH");
    QCoreApplication app(argc, argv);
    QCoreApplication::setLibraryPaths({QCoreApplication::applicationDirPath()});
    const auto args = app.arguments();
    if (args.size() == 2 && args[1] == "--loaded-modules") {
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
        if (snapshot == INVALID_HANDLE_VALUE) return 2;
        InstallerPreflight::FileHandle held(snapshot);
        MODULEENTRY32W module{};
        module.dwSize = sizeof(module);
        if (!Module32FirstW(snapshot, &module)) return 2;
        QTextStream report(stdout);
        do { report << QString::fromWCharArray(module.szExePath) << '\n'; }
        while (Module32NextW(snapshot, &module));
        return GetLastError() == ERROR_NO_MORE_FILES ? 0 : 2;
    }
    using namespace ControlServerIdentity;
    if (args.size() != 6 || args[1] != "--prepare" || !lowerHex(args[2], 32) || !lowerHex(args[3], 32)) return 2;
    const auto origin = MsiHandoff::inheritedHandle(args[4]);
    if (!origin || QString::number(quintptr(origin.get())) != args[4]) return 2;
    const DWORD originPid = GetProcessId(origin.get());
    DWORD originSession = 0, ownSession = 0;
    if (!originPid || originPid == GetCurrentProcessId() || WaitForSingleObject(origin.get(), 0) != WAIT_TIMEOUT ||
        !ProcessIdToSessionId(originPid, &originSession) || !ProcessIdToSessionId(GetCurrentProcessId(), &ownSession)
        || !ownSession || ownSession != originSession) return 2;
    auto offer = LocalMsiOffer::open(args[5]);
    if (!offer.file) return 3;
    const auto raw = CreateFileW(LR"(\\.\pipe\Bimeron.Core.MsiUpdate.V1)", 0x12019b, 0,
        nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
    if (raw == INVALID_HANDLE_VALUE) return 4;
    InstallerPreflight::FileHandle pipe(raw);
    const auto peer = observePipe(quintptr(raw), Endpoint::Service);
    if (serviceTrust(peer, 0) != ServiceTrust::Trusted) return 4;
    auto socket = std::make_unique<QLocalSocket>();
    if (!socket->setSocketDescriptor(qintptr(raw), QLocalSocket::ConnectedState, QIODevice::ReadWrite)) return 4;
    pipe.release();
    MsiCoordinatorAssociation session(std::move(socket), args[3], args[2]);
    if (WaitForSingleObject(origin.get(), 0) != WAIT_TIMEOUT) return 5;
    offer.prepare.insert("origin_gui_process_handle", args[4]);
    QJsonObject staged;
    if (!session.prepare(offer.prepare, offer.documents, QUuid::createUuid(), &staged)) return 5;
    PWSTR root = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_ProgramFiles, 0, nullptr, &root))) return 5;
    const auto stagePath = QDir::toNativeSeparators(QString::fromWCharArray(root) +
        "/Bimeron Core/msi-offers/" + args[3] + "/offer.msi");
    CoTaskMemFree(root);
    auto launchOffer = HeldStagedMsi::open(stagePath, staged);
    const auto oldProduct = previousProduct();
    wchar_t originalPath[32768]{};
    DWORD originalLength = std::size(originalPath);
    if (!launchOffer.file || staged.value("sha256") != offer.target.value("sha256") ||
        oldProduct.isEmpty() || oldProduct == offer.target.value("product_code").toString() ||
        !QueryFullProcessImageNameW(origin.get(), 0, originalPath, &originalLength)) return 5;
    QLocalSocket gui;
    const auto guiName = (QStringLiteral(R"(\\.\pipe\Bimeron.Desktop.MsiOrigin.)") + args[3]).toStdWString();
    const HANDLE guiRaw = CreateFileW(guiName.c_str(), 0x12019b, 0, nullptr, OPEN_EXISTING,
        FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
    if (guiRaw == INVALID_HANDLE_VALUE) return 6;
    InstallerPreflight::FileHandle guiPipe(guiRaw);
    if (!gui.setSocketDescriptor(qintptr(guiRaw), QLocalSocket::ConnectedState, QIODevice::ReadWrite)) return 6;
    guiPipe.release();
    ULONG guiPid = 0;
    if (!GetNamedPipeServerProcessId(reinterpret_cast<HANDLE>(gui.socketDescriptor()), &guiPid) ||
        guiPid != originPid || WaitForSingleObject(origin.get(), 0) != WAIT_TIMEOUT ||
        !MsiOriginExit::send(gui, MsiOriginExit::frame(args[3], args[2], "prepared_exit_request")) ||
        !MsiOriginExit::receive(gui, MsiOriginExit::frame(args[3], args[2], "exit_ack")) ||
        WaitForSingleObject(origin.get(), 15000) != WAIT_OBJECT_0 ||
        !session.originExited(true, MsiHandoff::observedExit(origin.get()))) return 6;
    InstallerPreflight::FileHandle installer;
    if (!launchOffer.launchOnce(stagePath, staged, [&](const QString &path, HANDLE) {
        installer = MsiHandoff::startInstaller(path);
        return bool(installer);
    })) return 7;
    if (WaitForSingleObject(installer.get(), INFINITE) != WAIT_OBJECT_0) return 8;
    const auto exit = MsiHandoff::observedExit(installer.get());
    if (!exit) return 8;
    DWORD length = 0;
    const auto oldStatus = MsiGetProductInfoExW(oldProduct.toStdWString().c_str(), nullptr,
        MSIINSTALLCONTEXT_MACHINE, L"PackageCode", nullptr, &length);
    const QString path = registeredGui(offer.target);
    const QString digest = offer.target.value("gui_sha256").toString();
    HeldStagedMsi guiImage;
    if (!path.isEmpty() && path == QString::fromWCharArray(originalPath, originalLength)) {
        auto pinned = InstallerPreflight::openPinnedFile(path.toStdWString(), digest.toStdString());
        if (pinned) guiImage = HeldStagedMsi::open(path, HeldStagedMsi::identity(pinned.get(), digest));
    }
    const bool reboot = MsiHandoff::rebootPending(true);
    const QJsonValue unknown(QJsonValue::Null);
    const QJsonObject launch{{"msi_handle", QString::number(quintptr(launchOffer.file.get()))},
        {"process_handle", QString::number(quintptr(installer.get()))}, {"msi_path", stagePath},
        {"msi_sha256", staged.value("sha256")}, {"argv", QJsonArray{"/i", stagePath, "/qb!", "/norestart"}}};
    const QJsonObject terminal{{"exit_code", qint64(*exit)},
        {"old_registered", oldStatus == ERROR_UNKNOWN_PRODUCT ? QJsonValue(false) :
            oldStatus == ERROR_SUCCESS ? QJsonValue(true) : unknown},
        {"new_registered", guiImage.file ? QJsonValue(true) : unknown},
        {"gui_sha256", guiImage.file ? QJsonValue(digest) : unknown}, {"reboot_pending", reboot}};
    const auto result = MsiHandoff::terminalResult(exit, oldStatus == ERROR_UNKNOWN_PRODUCT, bool(guiImage.file), reboot);
    const bool eligible = result == MsiHandoff::MsiResult::Success;
    const QString outcome = eligible ? "terminal_success" :
        result == MsiHandoff::MsiResult::Failure ? "terminal_failure" : "unverifiable_final";
    if (!session.recordTerminal({{"launch", launch}, {"terminal", terminal}}, outcome,
                                eligible ? "eligible" : "blocked")) return 8;
    // SOURCE alone launches and enrolls the verified target GUI after durable success.
    return eligible ? 0 : 9;
}
