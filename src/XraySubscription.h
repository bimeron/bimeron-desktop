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

inline bool validEntries(const QJsonArray &entries) {
    if (entries.isEmpty()) return false;
    for (const auto &entry : entries) {
        const auto outbounds = entry.toObject().value("outbounds").toArray();
        if (outbounds.isEmpty()) return false;
        for (const auto &outbound : outbounds)
            if (outbound.toObject().value("protocol").toString().isEmpty()) return false;
    }
    return true;
}

inline QJsonArray parse(const QByteArray &bytes, bool mixed = false) {
    if (bytes.size() > MaxBytes
        || (sourceStart(bytes) == '{' && !bytes.startsWith("\xef\xbb\xbf") && bytes.size() > MaxBytes - 2)) return {};
    const auto document = QJsonDocument::fromJson(bytes);
    const auto entries = document.isObject() ? QJsonArray{document.object()} : document.array();
    return mixed || validEntries(entries) ? entries : QJsonArray{};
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

inline QJsonArray readFile(const QString &path, QByteArray *payload = nullptr, bool mixed = false) {
    if (!QFileInfo(path).isFile()) return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const auto bytes = file.read(MaxBytes + 1);
    if (file.error() != QFileDevice::NoError) return {};
    const auto entries = parse(bytes, mixed);
    if (payload && !entries.isEmpty()) *payload = bytes;
    return entries;
}

inline bool validUrl(const QUrl &url) {
    return url.isValid() && url.scheme() == "https" && !url.host().isEmpty()
        && url.userInfo().isEmpty() && !url.hasFragment();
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
    static const QSet<QString> utility{"freedom", "blackhole", "dns", "loopback"};
    QStringList protocols;
    for (const auto &outbound : entry.toObject().value("outbounds").toArray()) {
        const QString protocol = outbound.toObject().value("protocol").toString().toLower();
        if (utility.contains(protocol)) continue;
        const QString label = labels.value(protocol, QObject::tr("Unknown protocol"));
        if (!protocols.contains(label)) protocols.append(label);
    }
    return protocols.isEmpty() ? QObject::tr("Unknown protocol") : protocols.join(QStringLiteral(" + "));
}

}
