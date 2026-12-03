#pragma once

#include "installer-preflight-digest.h"
#include <QDir>
#include <shellapi.h>

namespace MsiHandoff {
inline bool rebootPending() {
    for (const auto *path : {
            LR"(SOFTWARE\Microsoft\Windows\CurrentVersion\Component Based Servicing\RebootPending)",
            LR"(SOFTWARE\Microsoft\Windows\CurrentVersion\WindowsUpdate\Auto Update\RebootRequired)"}) {
        HKEY key = nullptr;
        const auto result = RegOpenKeyExW(HKEY_LOCAL_MACHINE, path, 0, KEY_QUERY_VALUE, &key);
        if (result == ERROR_SUCCESS) RegCloseKey(key);
        if (result != ERROR_FILE_NOT_FOUND && result != ERROR_PATH_NOT_FOUND) return true;
    }
    DWORD bytes = 0;
    const auto result = RegGetValueW(HKEY_LOCAL_MACHINE, LR"(SYSTEM\CurrentControlSet\Control\Session Manager)",
                                     L"PendingFileRenameOperations", RRF_RT_REG_MULTI_SZ,
                                     nullptr, nullptr, &bytes);
    return result != ERROR_FILE_NOT_FOUND && result != ERROR_PATH_NOT_FOUND;
}

inline InstallerPreflight::FileHandle startInstaller(const QString &path) {
    wchar_t systemDirectory[MAX_PATH]{};
    const auto length = GetSystemDirectoryW(systemDirectory, std::size(systemDirectory));
    if (!length || length >= std::size(systemDirectory) || path.contains('"')) return {};
    const std::wstring executable = std::wstring(systemDirectory) + LR"(\msiexec.exe)";
    const auto arguments = (QStringLiteral("/i \"%1\" /qb! /norestart").arg(QDir::toNativeSeparators(path))).toStdWString();
    SHELLEXECUTEINFOW call{};
    call.cbSize = sizeof(call);
    call.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    call.lpVerb = L"runas";
    call.lpFile = executable.c_str();
    call.lpParameters = arguments.c_str();
    call.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&call) || !call.hProcess) return {};
    return InstallerPreflight::FileHandle(call.hProcess);
}
}
