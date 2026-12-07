#pragma once

#include "CoreUpdate.h"
#include <QJsonObject>
#include <QRegularExpression>

namespace MsiCoreUpdateRole {
// expected and key must originate in the trusted source and prepared artifacts.
inline bool verify(const QByteArray &bytes, const QByteArray &signature, const QByteArray &key,
                   qint64 floor, const QJsonObject &expected) {
    QJsonObject role;
    if (bytes.size() > 4096 || QString::fromUtf8(bytes).toUtf8() != bytes ||
        !CoreUpdate::verifySignedJson(bytes, signature, {key}, &role, nullptr) ||
        role != expected) return false;

    // Qt collapses duplicate names. This schema is flat, so every member contributes
    // exactly one unquoted colon. JSON syntax has already been checked.
    int members = 0;
    bool quoted = false;
    bool escaped = false;
    for (const char c : bytes) {
        if (escaped) escaped = false;
        else if (quoted && c == '\\') escaped = true;
        else if (c == '"') quoted = !quoted;
        else if (!quoted && c == ':') ++members;
    }
    const auto sequence = role.value("release_sequence").toInteger(-1);
    const bool archiveRole = role.value("schema") == QJsonValue(2) && role.value("role") == "coordinator";
    if (role.size() != (archiveRole ? 15 : 14) || members != role.size() || sequence <= 0 || sequence < floor ||
        (!archiveRole && role.value("schema") != QJsonValue(1)) || role.value("kind") != "msi_core_update_role" ||
        role.value("operation") != "msi_core_update" ||
        (role.value("role") != "coordinator" && role.value("role") != "updater") ||
        (role.value("architecture") != "amd64" && role.value("architecture") != "arm64") ||
        role.value("image_name").toString().isEmpty()) return false;

    static const QRegularExpression digest(QStringLiteral(R"(\A[0-9a-f]{64}\z)"));
    if (archiveRole && !digest.match(role.value("runtime_archive_sha256").toString()).hasMatch()) return false;
    for (const char *name : {"desktop_manifest_sha256", "core_manifest_sha256", "msi_sha256",
                             "source_core_sha256", "target_core_sha256", "image_sha256"}) {
        if (!digest.match(role.value(name).toString()).hasMatch()) return false;
    }
    return true;
}
}
