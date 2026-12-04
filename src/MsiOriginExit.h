#pragma once

#include <QDeadlineTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>

// The caller verifies the connected peer against the retained process before use.
namespace MsiOriginExit {
inline QByteArray frame(const QString &operation, const QString &instance, const QString &stage) {
    return QJsonDocument(QJsonObject{{"contract", 1}, {"operation_id", operation},
        {"source_instance", instance}, {"stage", stage}}).toJson(QJsonDocument::Compact) + '\n';
}

inline bool send(QLocalSocket &socket, const QByteArray &frame) {
    QDeadlineTimer deadline(3000);
    if (socket.write(frame) != frame.size()) return false;
    while (socket.bytesToWrite())
        if (deadline.hasExpired() || !socket.waitForBytesWritten(int(deadline.remainingTime()))) return false;
    return true;
}

inline bool receive(QLocalSocket &socket, const QByteArray &expected, void (*trace)(const wchar_t *, long long, long long) = nullptr) {
    QDeadlineTimer deadline(3000);
    QByteArray bytes;
    while (bytes.size() < expected.size() && !deadline.hasExpired()) {
        if (!socket.bytesAvailable() && !socket.waitForReadyRead(int(deadline.remainingTime()))) {
            if (trace) trace(L"receive.wait_false", socket.bytesAvailable(), socket.error());
            return false;
        }
        bytes += socket.read(expected.size() + 1 - bytes.size());
        if (!expected.startsWith(bytes)) { if (trace) trace(L"receive.mismatch", bytes.size(), expected.size()); return false; }
    }
    const auto extra = socket.bytesAvailable();
    if (trace) trace(L"receive.end", bytes.size(), extra);
    return bytes == expected && !extra;
}
}
