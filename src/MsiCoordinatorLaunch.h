#pragma once
#include "MsiExitTrace.h"

#include "ControlServerIdentity.h"
#include "TrustedCore.h"
#include "../packaging/windows/installer-preflight-digest.h"
#include "../packaging/windows/msi-handoff-lab-process.h"
#include <QUuid>
#include <QLocalServer>
#include "MsiOriginExit.h"
#include "MsiGuiConsent.h"
#include <QDir>
#include <QJsonObject>
#include <shlobj.h>
#include <vector>

namespace MsiCoordinatorLaunch {
inline QJsonObject descriptor(const QJsonObject &hello) {
    const auto error = hello.value("error");
    if (!error.isUndefined() && !error.isNull() && error != QJsonValue("")) return {};
    const auto contract = hello.value("capabilities").toObject().value("msi_core_update_contract");
    const auto slot = hello.value("msi_core_update_coordinator").toObject();
    if (!ControlServerIdentity::lowerHex(hello.value("instance").toString(), 32) ||
        contract != QJsonValue(1) || slot.size() != 2 ||
        !ControlServerIdentity::lowerHex(slot.value("runtime_archive_sha256").toString(), 64) ||
        !ControlServerIdentity::lowerHex(slot.value("image_sha256").toString(), 64)) return {};
    return slot;
}

inline bool start(const QString &msi, const QString &operation, const QJsonObject &hello, const QJsonObject &expected, QLocalSocket &association) {
    const auto slot = descriptor(hello);
    if (!ControlServerIdentity::lowerHex(operation, 32) || slot.isEmpty() || slot != expected) return false;
    PWSTR nativeRoot = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_ProgramFiles, KF_FLAG_DEFAULT, nullptr, &nativeRoot))) return false;
    QString root = QDir::fromNativeSeparators(QString::fromWCharArray(nativeRoot));
    CoTaskMemFree(nativeRoot);
    std::vector<InstallerPreflight::FileHandle> directories;
    for (const auto &part : QStringList{QString(), "Bimeron Core", "coordinators",
                                        slot.value("runtime_archive_sha256").toString()}) {
        if (!part.isEmpty()) root += '/' + part;
        HANDLE raw = CreateFileW(QDir::toNativeSeparators(root).toStdWString().c_str(),
            FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (raw == INVALID_HANDLE_VALUE) return false;
        directories.emplace_back(raw);
        BY_HANDLE_FILE_INFORMATION info{};
        if (!GetFileInformationByHandle(raw, &info) || !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    }
    const QString exe = root + "/bimeron-msi-coordinator.exe";
    const auto native = QDir::toNativeSeparators(exe).toStdWString();
    if (!TrustedCore::protectedExecutable(exe)) return false;
    auto image = InstallerPreflight::openPinnedFile(native, slot.value("image_sha256").toString().toStdString());
    if (!image) return false;

    wchar_t windows[MAX_PATH]{}, system[MAX_PATH]{};
    const auto winLength = GetWindowsDirectoryW(windows, MAX_PATH);
    const auto sysLength = GetSystemDirectoryW(system, MAX_PATH);
    if (!winLength || winLength >= MAX_PATH || !sysLength || sysLength >= MAX_PATH) return false;
    std::wstring env;
    for (const auto &entry : {std::wstring(L"PATH=") + system, std::wstring(L"SystemRoot=") + windows,
                              std::wstring(L"WINDIR=") + windows}) {
        env += entry;
        env.push_back(0);
    }
    env.push_back(0);
    HANDLE inherited = nullptr;
    if (!DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &inherited,
                         SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, TRUE, 0)) return false;
    InstallerPreflight::FileHandle origin(inherited);
    const auto instance = hello.value("instance").toString();
    QLocalServer rendezvous;
    rendezvous.setSocketOptions(QLocalServer::UserAccessOption);
    const auto channel = QStringLiteral("Bimeron.Desktop.MsiOrigin.") + operation;
    if (!rendezvous.listen(channel)) return false;
    const auto args = TrustedCore::windowsCommandLine({QString::fromStdWString(native), "--prepare",
        instance, operation, QString::number(quintptr(inherited)), QDir::toNativeSeparators(msi)}).toStdWString();
    const auto directory = QDir::toNativeSeparators(root).toStdWString();
    InstallerPreflight::FileHandle thread;
    auto child = MsiHandoff::startLabProcess(native, args, &inherited, 1,
        CREATE_UNICODE_ENVIRONMENT | CREATE_NO_WINDOW | CREATE_SUSPENDED, env.data(), directory.c_str(), &thread);
    if (!child) return false;
    const auto id = QUuid::createUuid().toString(QUuid::Id128);
    const QJsonObject request{{"contract", 1}, {"id", id}, {"operation_id", operation}, {"source_instance", instance},
        {"command", "register_msi_coordinator"}, {"payload", QJsonObject{{"process_handle", QString::number(quintptr(child.get()))}}}};
    const QJsonObject enrolled{{"contract", 1}, {"id", id}, {"operation_id", operation}, {"source_instance", instance},
        {"msi_outcome", "not_started"}, {"core_phase", "coordinator_enrolled"}};
    if (MsiGuiConsent::exchange(association, QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n') != enrolled ||
        ResumeThread(thread.get()) != 1) {
        TerminateProcess(child.get(), ERROR_CANCELLED);
        return false;
    }
    QDeadlineTimer deadline(30000);
    while (!rendezvous.hasPendingConnections() && !deadline.hasExpired()) {
        if (WaitForSingleObject(child.get(), 0) != WAIT_TIMEOUT) return false;
        rendezvous.waitForNewConnection(int(qMin<qint64>(100, deadline.remainingTime())));
    }
    std::unique_ptr<QLocalSocket> socket(rendezvous.nextPendingConnection());
    rendezvous.close();
    ULONG pid = 0;
    if (!socket) { MsiExitTrace::mark(L"child.no_connection", 0); return false; }
    if (!GetNamedPipeClientProcessId(reinterpret_cast<HANDLE>(socket->socketDescriptor()), &pid)) {
        MsiExitTrace::mark(L"child.peer_failed", GetLastError());
        return false;
    }
    const DWORD expectedPid = GetProcessId(child.get());
    MsiExitTrace::mark(L"child.peer", pid, expectedPid);
    if (pid != expectedPid || MsiExitTrace::wait(L"child.initial_wait", child.get(), 0) != WAIT_TIMEOUT) return false;
    if (!MsiOriginExit::receive(*socket, MsiOriginExit::frame(operation, instance, "prepared_exit_request"), MsiExitTrace::mark)) return false;
    const bool sent = MsiOriginExit::send(*socket, MsiOriginExit::frame(operation, instance, "exit_ack"));
    MsiExitTrace::mark(L"child.ack_send", sent, sent ? socket->bytesToWrite() : static_cast<qint64>(socket->error()));
    return sent;
}
}
