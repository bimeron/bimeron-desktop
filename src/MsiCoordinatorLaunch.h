#pragma once

#include "ControlServerIdentity.h"
#include "TrustedCore.h"
#include "../packaging/windows/installer-preflight-digest.h"
#include "../packaging/windows/msi-handoff-lab-process.h"
#include <QUuid>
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

inline bool start(const QString &msi, const QJsonObject &hello, const QJsonObject &expected) {
    const auto slot = descriptor(hello);
    if (slot.isEmpty() || slot != expected) return false;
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
    const auto args = TrustedCore::windowsCommandLine({QString::fromStdWString(native), "--prepare",
        hello.value("instance").toString(), QUuid::createUuid().toString(QUuid::Id128),
        QString::number(quintptr(inherited)), QDir::toNativeSeparators(msi)}).toStdWString();
    const auto directory = QDir::toNativeSeparators(root).toStdWString();
    return bool(MsiHandoff::startLabProcess(native, args, &inherited, 1,
        CREATE_UNICODE_ENVIRONMENT | CREATE_NO_WINDOW, env.data(), directory.c_str()));
}
}
