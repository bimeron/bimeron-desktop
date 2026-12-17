#pragma once
#include "LocalSocksAuthBinding.h"
#include <windows.h>
#include <wincred.h>
#include <QJsonArray>
#include <QJsonDocument>

class WindowsLocalSocksAuthBackend final : public LocalSocksAuthBackend {
public:
    struct Api {
        decltype(&CredWriteW) write = CredWriteW;
        decltype(&CredReadW) read = CredReadW;
        decltype(&CredDeleteW) remove = CredDeleteW;
        decltype(&CredFree) free = CredFree;
    };
    WindowsLocalSocksAuthBackend() = default;
    explicit WindowsLocalSocksAuthBackend(Api api) : api(api) {}

    bool create(QUuid item, const QString &username, const QString &password) override {
        if (item.isNull()) return false;
        auto name = target(item);
        auto blob = QJsonDocument(QJsonArray{username, password}).toJson(QJsonDocument::Compact);
        CREDENTIALW entry{};
        entry.Type = CRED_TYPE_GENERIC;
        entry.TargetName = name.data();
        entry.Persist = CRED_PERSIST_LOCAL_MACHINE;
        entry.CredentialBlob = reinterpret_cast<BYTE *>(blob.data());
        bool saved = false;
        if (blob.size() <= CRED_MAX_CREDENTIAL_BLOB_SIZE) {
            entry.CredentialBlobSize = static_cast<DWORD>(blob.size());
            saved = api.write(&entry, 0);
        }
        SecureZeroMemory(blob.data(), blob.size());
        return saved;
    }

    bool erase(QUuid item) override {
        if (item.isNull()) return false;
        const auto name = target(item);
        return api.remove(name.c_str(), CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
    }

    bool load(QUuid item, QString &username, QString &password) {
        username.clear();
        password.clear();
        if (item.isNull()) return false;
        const auto name = target(item);
        PCREDENTIALW entry = nullptr;
        if (!api.read(name.c_str(), CRED_TYPE_GENERIC, 0, &entry)) return false;
        QJsonArray pair;
        if (entry->Type == CRED_TYPE_GENERIC && entry->TargetName && name == entry->TargetName &&
            entry->CredentialBlob && entry->CredentialBlobSize <= CRED_MAX_CREDENTIAL_BLOB_SIZE) {
            const auto bytes = QByteArray::fromRawData(
                reinterpret_cast<const char *>(entry->CredentialBlob), entry->CredentialBlobSize);
            pair = QJsonDocument::fromJson(bytes).array();
        }
        api.free(entry);
        if (pair.size() != 2 || !pair[0].isString() || !pair[1].isString()) return false;
        username = pair[0].toString();
        password = pair[1].toString();
        return true;
    }
private:
    Api api;
    static std::wstring target(QUuid item) {
        return (QStringLiteral("Bimeron/SOCKS/") + item.toString(QUuid::WithoutBraces)).toStdWString();
    }
};
