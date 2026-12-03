#pragma once

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <array>

namespace MsiUpdateWire {
enum class GuiRequest { Query, Apply };

inline QByteArray guiFrame(GuiRequest request, const QString &id, const QString &operationId,
                           const QString &sourceInstance, bool consent, const QString &digest = {}) {
    static const QRegularExpression identifier(QStringLiteral(R"(\A[0-9a-f]{32}\z)"));
    if (!identifier.match(id).hasMatch() || !identifier.match(operationId).hasMatch()
        || !identifier.match(sourceInstance).hasMatch() || consent != (request == GuiRequest::Apply))
        return {};
    QJsonObject payload;
    static const QRegularExpression sha(QStringLiteral(R"(\A[0-9a-f]{64}\z)"));
    if ((consent && !sha.match(digest).hasMatch()) || (!consent && !digest.isEmpty())) return {};
    if (consent) payload = QJsonObject{{"consent", true}, {"target_core_sha256", digest}};
    const QJsonObject frame{{"contract", 1}, {"id", id}, {"operation_id", operationId},
        {"source_instance", sourceInstance}, {"payload", payload},
        {"command", consent ? "apply_msi_core_update" : "query_msi_core_update"}};
    return QJsonDocument(frame).toJson(QJsonDocument::Compact) + '\n';
}

struct SignedDocument {
    QByteArray bytes;
    QByteArray signature;
};

// prepare declares the four byte lengths separately. Each document is followed
// immediately by its signature, in parent Desktop/Core, coordinator/updater order.
inline QByteArray prepareDocuments(const std::array<SignedDocument, 4> &documents) {
    constexpr std::array<int, 4> limits{65536, 65536, 4096, 4096};
    QByteArray body;
    for (size_t i = 0; i < documents.size(); ++i) {
        const auto &[bytes, signature] = documents[i];
        if (bytes.isEmpty() || bytes.size() > limits[i] || signature.size() != 89 ||
            !signature.endsWith('\n')) return {};
        const auto encoded = signature.first(88);
        const auto raw = QByteArray::fromBase64(encoded);
        if (raw.size() != 64 || raw.toBase64() != encoded) return {};
        body += bytes;
        body += signature;
    }
    return body;
}
}
