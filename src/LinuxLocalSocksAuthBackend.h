#pragma once
#include "LocalSocksAuthBinding.h"
#include <QJsonArray>
#include <QJsonDocument>

struct LinuxSecretService {
    static bool store(const QByteArray &id, const QByteArray &value);
    static QByteArray lookup(const QByteArray &id);
    static bool remove(const QByteArray &id);
};

template<class Service>
class LinuxLocalSocksAuthAdapter final : public LocalSocksAuthBackend {
public:
    bool create(QUuid item, const QString &username, const QString &password) override {
        if (item.isNull()) return false;
        const QJsonDocument pair(QJsonArray{username, password});
        return Service::store(item.toByteArray(QUuid::WithoutBraces), pair.toJson(QJsonDocument::Compact));
    }

    bool load(QUuid item, QString &username, QString &password) {
        username.clear();
        password.clear();
        if (item.isNull()) return false;
        const auto pair = QJsonDocument::fromJson(Service::lookup(item.toByteArray(QUuid::WithoutBraces))).array();
        if (pair.size() != 2 || !pair.at(0).isString() || !pair.at(1).isString()) return false;
        username = pair.at(0).toString();
        password = pair.at(1).toString();
        return true;
    }

    bool erase(QUuid item) override {
        return !item.isNull() && Service::remove(item.toByteArray(QUuid::WithoutBraces));
    }
};

using LinuxLocalSocksAuthBackend = LinuxLocalSocksAuthAdapter<LinuxSecretService>;
