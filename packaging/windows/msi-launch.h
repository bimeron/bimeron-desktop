#pragma once

#include "installer-preflight-digest.h"
#include <QDir>
#include <shellapi.h>
#include <cstring>

namespace MsiHandoff {
// The final implicit NUL completes the REG_MULTI_SZ double terminator.
inline constexpr wchar_t amcacheRename[] =
    LR"(*1\??\C:\Windows\appcompat\Programs\Amcache.hve.tmp)" L"\0"
    LR"(*1!\??\C:\Windows\appcompat\Programs\Amcache.hve)" L"\0";

inline bool managedRenameClear(LSTATUS status, DWORD type, const BYTE *data, DWORD bytes) {
    return status == ERROR_FILE_NOT_FOUND ||
           (status == ERROR_SUCCESS && type == REG_MULTI_SZ && bytes == sizeof(amcacheRename)
            && std::memcmp(data, amcacheRename, bytes) == 0);
}

inline bool rebootPending(bool managedTerminal = false) {
    for (const auto *path : {
            LR"(SOFTWARE\Microsoft\Windows\CurrentVersion\Component Based Servicing\RebootPending)",
            LR"(SOFTWARE\Microsoft\Windows\CurrentVersion\WindowsUpdate\Auto Update\RebootRequired)"}) {
        HKEY key = nullptr;
        const auto result = RegOpenKeyExW(HKEY_LOCAL_MACHINE, path, 0, KEY_QUERY_VALUE, &key);
        if (result == ERROR_SUCCESS) RegCloseKey(key);
        if (result != ERROR_FILE_NOT_FOUND && result != ERROR_PATH_NOT_FOUND) return true;
    }
    if (managedTerminal) {
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, LR"(SYSTEM\CurrentControlSet\Control\Session Manager)",
                          0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return true;
        // RegQueryValueExW preserves the stored length, including malformed terminators.
        BYTE data[sizeof(amcacheRename)]{};
        DWORD bytes = sizeof(data), type = 0;
        const auto status = RegQueryValueExW(key, L"PendingFileRenameOperations", nullptr, &type, data, &bytes);
        RegCloseKey(key);
        return !managedRenameClear(status, type, data, bytes);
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
