#include "ControlServerIdentity.h"
#include "LocalMsiOffer.h"
#include "MsiOriginExit.h"
#include "msi-handoff-outcome.h"
#include "msi-handoff-lab-process.h"
#include "MsiCoordinatorAssociation.h"
#include <QCoreApplication>
#include <QTextStream>
#include <tlhelp32.h>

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
    if (!session.prepare(offer.prepare, offer.documents)) return 5;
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
        MsiHandoff::observedExit(origin.get()) != 0UL) return 6;
    // MSI execution requires the approved SOURCE provenance and terminal verifier.
    return 6;
}
