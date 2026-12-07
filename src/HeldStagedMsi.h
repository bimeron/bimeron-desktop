#pragma once

#include "../packaging/windows/installer-preflight-digest.h"
#include <QDir>
#include <QJsonObject>
#include <vector>

struct HeldStagedMsi {
    std::vector<InstallerPreflight::FileHandle> directories;
    InstallerPreflight::FileHandle file;

    static QJsonObject identity(HANDLE handle, const QString &digest) {
        FILE_ID_INFO id{};
        if (!GetFileInformationByHandleEx(handle, FileIdInfo, &id, sizeof(id))) return {};
        return {{"volume_serial", QString::number(id.VolumeSerialNumber, 16).rightJustified(16, '0')},
                {"file_id", QString::fromLatin1(QByteArray(reinterpret_cast<const char *>(id.FileId.Identifier), 16).toHex())},
                {"sha256", digest}};
    }

    template<class Launch>
    bool launchOnce(const QString &path, const QJsonObject &descriptor, Launch launch) {
        if (!file || attempted) return false;
        attempted = true;
        auto current = open(path, descriptor);
        if (!current.file || identity(file.get(), descriptor.value("sha256").toString()) != descriptor)
            return false;
        return launch(path, file.get());
    }

private:
    bool attempted = false;
public:
    // SOURCE owns the protected tree. Keep each traversed directory and the
    // verified leaf open until the original installer process reaches terminal.
    static HeldStagedMsi open(const QString &nativePath, const QJsonObject &expected) {
        HeldStagedMsi held;
        const QString path = QDir::fromNativeSeparators(nativePath);
        if (path.size() < 4 || path.mid(1, 2) != ":/" || QDir::cleanPath(path) != path ||
            GetDriveTypeW(path.left(3).toStdWString().c_str()) != DRIVE_FIXED) return {};
        for (qsizetype end = path.indexOf('/'); end >= 0; end = path.indexOf('/', end + 1)) {
            const auto dir = QDir::toNativeSeparators(path.left(end == 2 ? 3 : end)).toStdWString();
            HANDLE raw = CreateFileW(dir.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
                nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
            if (raw == INVALID_HANDLE_VALUE) return {};
            held.directories.emplace_back(raw);
            BY_HANDLE_FILE_INFORMATION info{};
            if (!GetFileInformationByHandle(raw, &info) || !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) return {};
        }
        const QString digest = expected.value("sha256").toString();
        held.file = InstallerPreflight::openPinnedFile(nativePath.toStdWString(), digest.toStdString(), GENERIC_READ, FILE_FLAG_OPEN_REPARSE_POINT);
        BY_HANDLE_FILE_INFORMATION info{};
        if (!held.file || !GetFileInformationByHandle(held.file.get(), &info) ||
            info.nNumberOfLinks != 1 || (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
            expected.size() != 3 || identity(held.file.get(), digest) != expected) return {};
        return held;
    }
};
