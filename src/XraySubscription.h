#pragma once

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QHash>
#include <QStringList>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QUrl>

namespace XraySubscription {
inline constexpr qsizetype MaxBytes = 4 * 1024 * 1024;
inline constexpr qsizetype MaxPreviewBytes = 6 * MaxBytes + 1024 * 1024;

inline char sourceStart(QByteArrayView bytes) {
    if (bytes.startsWith("\xef\xbb\xbf")) bytes = bytes.sliced(3);
    for (char ch : bytes) {
        if (ch != ' ' && ch != '\r' && ch != '\n' && ch != '\t') return ch;
    }
    return '\0';
}

inline QByteArray coreSource(const QByteArray &bytes) {
    if (sourceStart(bytes) != '{') return bytes;
    const auto offset = bytes.startsWith("\xef\xbb\xbf") ? 3 : 0;
    return "[" + bytes.mid(offset) + "]";
}

inline bool utilityProtocol(const QString &protocol) {
    static const QSet<QString> utility{"direct", "block", "dns", "freedom", "blackhole", "loopback"};
    return utility.contains(protocol);
}

inline bool usableEntry(const QJsonValue &entry) {
    const auto endpoint = [](const QJsonObject &server) {
        const int port = server.value("port").toInt();
        return !server.value("address").toString().trimmed().isEmpty() && port > 0 && port <= 65535;
    };
    bool proxy = false;
    for (const auto &value : entry.toObject().value("outbounds").toArray()) {
        const auto outbound = value.toObject();
        const auto protocol = outbound.value("protocol").toString().trimmed().toLower();
        if (protocol.isEmpty()) return false;
        if (utilityProtocol(protocol)) continue;
        proxy = true;
        const auto settings = outbound.value("settings").toObject();
        if (protocol == "hysteria") {
            if (!endpoint(settings) || outbound.value("streamSettings").toObject().value("hysteriaSettings")
                .toObject().value("auth").toString().isEmpty()) return false;
        } else if (protocol == "vless" || protocol == "vmess") {
            const auto targets = settings.value("vnext").toArray();
            if (targets.isEmpty()) {
                if (!endpoint(settings) || settings.value("id").toString().isEmpty()) return false;
            }
            for (const auto &target : targets) {
                const auto server = target.toObject();
                const auto users = server.value("users").toArray();
                if (!endpoint(server) || users.isEmpty()) return false;
                for (const auto &user : users)
                    if (user.toObject().value("id").toString().isEmpty()) return false;
            }
        } else if (protocol == "shadowsocks" || protocol == "trojan" || protocol == "socks" || protocol == "http") {
            const auto usableServer = [&](const QJsonObject &server) {
                return endpoint(server) && ((protocol != "trojan" && protocol != "shadowsocks")
                    || !server.value("password").toString().isEmpty())
                    && (protocol != "shadowsocks" || !server.value("method").toString().isEmpty());
            };
            const auto servers = settings.value("servers").toArray();
            if (servers.isEmpty() && !usableServer(settings)) return false;
            for (const auto &server : servers)
                if (!usableServer(server.toObject())) return false;
        }
    }
    return proxy;
}

inline QJsonArray strictProjection(const QByteArray &bytes) {
    if (bytes.size() > MaxBytes) return {};
    const auto document = QJsonDocument::fromJson(bytes);
    return document.isObject() ? QJsonArray{document.object()} : document.array();
}

inline QJsonArray parse(const QByteArray &bytes, bool mixed = false) {
    if (bytes.size() > MaxBytes
        || (sourceStart(bytes) == '{' && !bytes.startsWith("\xef\xbb\xbf") && bytes.size() > MaxBytes - 2)) return {};
    const auto entries = strictProjection(bytes);
    if (mixed) return entries;
    for (const auto &entry : entries)
        if (usableEntry(entry)) return entries;
    return {};
}

inline QString diagnosticCode(const QString &code) {
    static const QSet<QString> allowed{"entry_invalid", "duplicate_key", "unsupported_xray_feature",
        "unresolved_outbound_tag", "missing_geodata"};
    return allowed.contains(code) ? code : QStringLiteral("entry_invalid");
}

struct SourcePreview {
    QByteArray normalized;
    QJsonArray entries;
    QJsonArray results;
    bool single = false;
};

inline SourcePreview sourcePreview(const QByteArray &output) {
    if (output.size() > MaxPreviewBytes) return {};
    const auto root = QJsonDocument::fromJson(output).object();
    const auto shape = root.value("sourceShape").toString();
    if (root.value("version").toInt() != 1 || root.contains("error")
        || (shape != "object" && shape != "array") || !root.value("normalized").isString()
        || !root.value("entries").isArray()) return {};
    const auto normalized = root.value("normalized").toString().toUtf8();
    if (sourceStart(normalized) != (shape == "object" ? '{' : '[')) return {};
    const auto entries = strictProjection(normalized);
    const auto results = root.value("entries").toArray();
    if (entries.isEmpty() || entries.size() > 256 || results.size() != entries.size()) return {};
    for (int index = 0; index < results.size(); ++index) {
        const auto result = results.at(index).toObject();
        if (result.value("index").toInt(-1) != index || result.contains("record")
            || (result.contains("label") && !result.value("label").isString())
            || (result.contains("diagnostic") && !result.value("diagnostic").toObject().value("code").isString()))
            return {};
    }
    return {normalized, entries, results, shape == "object"};
}

inline QJsonArray importedEntries(const QByteArray &output, int count) {
    const auto root = QJsonDocument::fromJson(output).object();
    const auto entries = root.value("entries").toArray();
    if (root.value("version").toInt() != 1 || root.contains("error")
        || entries.size() != count || count <= 0) return {};
    for (int row = 0; row < entries.size(); ++row) {
        const auto entry = entries.at(row).toObject();
        const bool runnable = entry.contains("record");
        if (entry.value("index").toInt(-1) != row || runnable == entry.contains("diagnostic")) return {};
        if (runnable) {
            const auto record = entry.value("record").toObject();
            if (record.value("version").toInt() != 1 || record.value("kind").toString() != "XRAY_JSON"
                || !record.value("config").isObject()) return {};
        } else if (entry.value("diagnostic").toObject().value("code").toString().isEmpty()) return {};
    }
    return entries;
}

inline QJsonObject importedEntry(const QByteArray &output, int count, int selected) {
    if (selected < 0 || selected >= count) return {};
    const auto entries = importedEntries(output, count);
    return entries.isEmpty() ? QJsonObject{} : entries.at(selected).toObject();
}

inline int uniqueMatch(const QJsonArray &entries, const QJsonValue &selected) {
    int match = -1;
    for (int row = 0; row < entries.size(); ++row) {
        if (entries.at(row) != selected) continue;
        if (match >= 0) return -1;
        match = row;
    }
    return match;
}

inline QByteArray readSourceFile(const QString &path) {
    if (!QFileInfo(path).isFile()) return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const auto bytes = file.read(MaxBytes + 1);
    return file.error() == QFileDevice::NoError && bytes.size() <= MaxBytes ? bytes : QByteArray{};
}

inline QJsonArray readFile(const QString &path, QByteArray *payload = nullptr, bool mixed = false) {
    const auto bytes = readSourceFile(path);
    const auto entries = parse(bytes, mixed);
    if (payload && !entries.isEmpty()) *payload = bytes;
    return entries;
}

inline bool validUrl(const QUrl &url) {
    return url.isValid() && url.scheme() == "https" && !url.host().isEmpty()
        && !url.authority(QUrl::FullyEncoded).contains('@') && !url.hasFragment();
}

inline bool sameHttpsOrigin(const QUrl &left, const QUrl &right) {
    return left.host() == right.host() && left.port(443) == right.port(443);
}

inline QString entryName(const QJsonValue &entry, int row) {
    const QString remarks = entry.toObject().value("remarks").toString().simplified().left(256);
    return remarks.isEmpty() ? QObject::tr("Profile %1").arg(row + 1) : remarks;
}

inline QString protocolLabel(const QJsonValue &entry) {
    static const QHash<QString, QString> labels{
        {"vless", "VLESS"}, {"vmess", "VMess"}, {"shadowsocks", "Shadowsocks"},
        {"trojan", "Trojan"}, {"hysteria", "Hysteria"}, {"hysteria2", "Hysteria2"},
        {"socks", "SOCKS5"}, {"http", "HTTP"}, {"wireguard", "WireGuard"},
        {"tuic", "TUIC"}, {"ssh", "SSH"}
    };
    QStringList protocols;
    for (const auto &outbound : entry.toObject().value("outbounds").toArray()) {
        const QString protocol = outbound.toObject().value("protocol").toString().toLower();
        if (utilityProtocol(protocol)) continue;
        const QString label = labels.value(protocol, QObject::tr("Unknown protocol"));
        if (!protocols.contains(label)) protocols.append(label);
    }
    return protocols.isEmpty() ? QObject::tr("Unknown protocol") : protocols.join(QStringLiteral(" + "));
}

}
