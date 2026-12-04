#include "MsiExitTrace.h"
#include "ControlServerIdentity.h"
#include "LocalMsiOffer.h"
#include "HeldStagedMsi.h"
#include <shlobj.h>
#include "MsiOriginExit.h"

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
    if (guiRaw == INVALID_HANDLE_VALUE) { MsiExitTrace::mark(L"origin.open_failed", GetLastError()); return 6; }
    InstallerPreflight::FileHandle guiPipe(guiRaw);
    if (!gui.setSocketDescriptor(qintptr(guiRaw), QLocalSocket::ConnectedState, QIODevice::ReadWrite)) { MsiExitTrace::mark(L"origin.adopt_failed", gui.error()); return 6; }
    guiPipe.release();
    ULONG guiPid = 0;
    if (!GetNamedPipeServerProcessId(reinterpret_cast<HANDLE>(gui.socketDescriptor()), &guiPid)) {
        MsiExitTrace::mark(L"origin.peer_failed", GetLastError());
        return 6;
    }
    MsiExitTrace::mark(L"origin.peer", guiPid, originPid);
    if (guiPid != originPid || MsiExitTrace::wait(L"origin.initial_wait", origin.get(), 0) != WAIT_TIMEOUT) return 6;
    if (!MsiOriginExit::send(gui, MsiOriginExit::frame(args[3], args[2], "prepared_exit_request"))) {
        MsiExitTrace::mark(L"origin.request_failed", gui.error(), gui.bytesToWrite());
        return 6;
    }
    const bool ack = MsiOriginExit::receive(gui, MsiOriginExit::frame(args[3], args[2], "exit_ack"), MsiExitTrace::mark);
    MsiExitTrace::mark(L"origin.ack", ack, gui.state());
    if (!ack || MsiExitTrace::wait(L"origin.final_wait", origin.get(), 15000) != WAIT_OBJECT_0) return 6;
    const auto exitCode = MsiHandoff::observedExit(origin.get());
    const bool admitted = session.originExited(true, exitCode);
    MsiExitTrace::mark(L"origin.exit", exitCode ? static_cast<long long>(*exitCode) : -1, admitted);
    if (!admitted) return 6;
    using Result = MsiCoordinatorAssociation::InstallResult;
    HWND window = CreateWindowExW(WS_EX_APPWINDOW, L"STATIC", L"Checking the Desktop update...",
        WS_OVERLAPPED | WS_CAPTION | WS_VISIBLE | SS_CENTER, CW_USEDEFAULT, CW_USEDEFAULT,
        480, 100, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!window) return 7;
    Result result = Result::Unknown;
    launchOffer.launchOnce(stagePath, staged, [&](const QString &, HANDLE) {
        result = session.execute(staged, [&] {
            SetWindowTextW(window, L"Installing the Desktop update...");
            UpdateWindow(window);
        });
        return true;
    });
    SetWindowTextW(window, result == Result::Success ? L"Desktop installation verified." :
        result == Result::Blocked ? L"Desktop installation failed." :
        L"Installation outcome unknown. Check update history.");
    UpdateWindow(window);
    QTimer::singleShot(4000, &app, &QCoreApplication::quit);
    app.exec();
    DestroyWindow(window);
    return result == Result::Success ? 0 : result == Result::Blocked ? 9 : 8;
}
