#pragma once

#include "TrustedCore.h"
#include <QDir>
#include <shlobj.h>

namespace BrokerProof {
inline QString registeredBroker() {
    QString result;
    wchar_t *root = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_ProgramFiles, 0, nullptr, &root))) return {};
    const auto prefix = QDir::fromNativeSeparators(QString::fromWCharArray(root)) + '/';
    CoTaskMemFree(root);
    for (auto view : {KEY_WOW64_64KEY, KEY_WOW64_32KEY}) {
        HKEY key = nullptr;
        const auto opened = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"Software\\Bimeron Network\\Repair",
                                          0, KEY_READ | view, &key);
        if (opened == ERROR_FILE_NOT_FOUND) continue;
        if (opened != ERROR_SUCCESS) return {};
        wchar_t value[32768]{};
        DWORD bytes = sizeof(value);
        const auto read = RegGetValueW(key, nullptr, L"InstallDirectory", RRF_RT_REG_SZ, nullptr, value, &bytes);
        RegCloseKey(key);
        if (read != ERROR_SUCCESS || bytes != (wcslen(value) + 1) * sizeof(wchar_t)) return {};
        auto dir = QDir::fromNativeSeparators(QString::fromWCharArray(value));
        if (dir.endsWith('/')) dir.chop(1);
        if (!dir.startsWith(prefix, Qt::CaseInsensitive) || QDir::cleanPath(dir) != dir || dir.mid(2).contains(':')
            || GetDriveTypeW(QDir::toNativeSeparators(dir.left(3)).toStdWString().c_str()) != DRIVE_FIXED
            || !TrustedCore::protectedDirectory(dir)) return {};
        const auto path = QDir::cleanPath(dir + "/repair/bimeron-repair.exe");
        if (!result.isEmpty() && result.compare(path, Qt::CaseInsensitive)) return {};
        result = path;
    }
    return result;
}
}
