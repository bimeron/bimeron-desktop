#pragma once

#include "MsiUpdateWire.h"
#include "../packaging/windows/installer-preflight-digest.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>

// The coordinator owns this offer through terminal reporting. Only SOURCE
// signature/identity verification and a durable prepared receipt allow launch.
struct LocalMsiOffer {
    InstallerPreflight::FileHandle file;
    QString path;
    QJsonObject prepare;
    QJsonObject target;
    QByteArray documents;

    static LocalMsiOffer open(const QString &selected) {
        LocalMsiOffer offer;
        const auto path = QDir::toNativeSeparators(QDir::cleanPath(selected));
        if (path.size() < 4 || path[1] != ':' || path[2] != '\\' ||
            GetDriveTypeW(path.left(3).toStdWString().c_str()) != DRIVE_FIXED ||
            !path.endsWith(".msi", Qt::CaseInsensitive)) return {};
        auto openFile = [](const QString &name) -> InstallerPreflight::FileHandle {
            HANDLE raw = CreateFileW(name.toStdWString().c_str(), GENERIC_READ, FILE_SHARE_READ,
                                     nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
            if (raw == INVALID_HANDLE_VALUE) return {};
            InstallerPreflight::FileHandle handle(raw);
            BY_HANDLE_FILE_INFORMATION info{};
            if (GetFileType(raw) != FILE_TYPE_DISK || !GetFileInformationByHandle(raw, &info) ||
                (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) return {};
            return handle;
        };
        offer.file = openFile(path);
        if (!offer.file) return {};
        wchar_t finalPath[32768]{};
        const DWORD n = GetFinalPathNameByHandleW(offer.file.get(), finalPath, 32768, FILE_NAME_NORMALIZED);
        if (!n || n >= 32768 || QString::fromWCharArray(finalPath, n) != QStringLiteral("\\\\?\\") + path) return {};
        offer.path = path;
        const auto read = [&](const QString &name, DWORD limit) -> QByteArray {
            auto handle = openFile(name);
            LARGE_INTEGER size{};
            if (!handle || !GetFileSizeEx(handle.get(), &size) || size.QuadPart <= 0 || size.QuadPart > limit) return {};
            QByteArray data(int(size.QuadPart), Qt::Uninitialized);
            DWORD got = 0;
            return ReadFile(handle.get(), data.data(), DWORD(data.size()), &got, nullptr) &&
                   got == DWORD(data.size()) ? data : QByteArray{};
        };
        const char *roles[] = {"desktop_manifest", "core_manifest", "coordinator_role", "updater_role"};
        std::array<MsiUpdateWire::SignedDocument, 4> docs;
        QJsonArray lengths;
        for (size_t i = 0; i < docs.size(); ++i) {
            const auto name = path + "." + QLatin1String(roles[i]) + ".json";
            docs[i] = {read(name, i < 2 ? 65536 : 4096), read(name + ".sig", 89)};
            lengths.append(int(docs[i].bytes.size()));
            offer.prepare.insert(QLatin1String(roles[i]) + "_sha256",
                QString::fromLatin1(QCryptographicHash::hash(docs[i].bytes, QCryptographicHash::Sha256).toHex()));
        }
        offer.target = QJsonDocument::fromJson(docs[0].bytes).object().value("msi").toObject();
        offer.documents = MsiUpdateWire::prepareDocuments(docs);
        if (offer.documents.isEmpty()) return {};
        offer.prepare.insert("document_lengths", lengths);
        offer.prepare.insert("msi_path", path);
        offer.prepare.insert("msi_file_handle", QString::number(quintptr(offer.file.get())));
        return offer;
    }
};
