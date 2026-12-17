#pragma once
#include "LocalSocksAuthBinding.h"
#include <QJsonObject>

inline bool prepareLocalSocksStart(LocalSocksAuthBinding &binding, bool canSend, QJsonObject &request) {
    QString username, password;
    switch (binding.load(username, password, canSend)) {
    case LocalSocksAuthBinding::LoadResult::Disabled: return true;
    case LocalSocksAuthBinding::LoadResult::Error: return false;
    case LocalSocksAuthBinding::LoadResult::Loaded:
        request.insert("socks_auth", QJsonObject{{"username", username}, {"password", password}});
        return true;
    }
    return false;
}
