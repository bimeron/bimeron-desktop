#pragma once

#include <QLocalSocket>
#include <qt_windows.h>

namespace BrokerProof {
struct FileId {
    QString volume, file;
    bool operator==(const FileId &) const = default;
};

inline FileId identify(HANDLE file) {
    FILE_ID_INFO info{};
    if (!GetFileInformationByHandleEx(file, FileIdInfo, &info, sizeof(info))) return {};
    const QByteArray id(reinterpret_cast<const char *>(info.FileId.Identifier), 16);
    if (!info.VolumeSerialNumber || id == QByteArray(16, 0)) return {};
    return {QString::number(info.VolumeSerialNumber, 16).rightJustified(16, '0'), QString::fromLatin1(id.toHex())};
}

inline bool livePeer(QLocalSocket &pipe, qintptr descriptor, HANDLE process, DWORD pid) {
    ULONG peer = 0;
    return pid && pipe.state() == QLocalSocket::ConnectedState && pipe.socketDescriptor() == descriptor
        && GetNamedPipeServerProcessId(reinterpret_cast<HANDLE>(descriptor), &peer) && peer == pid
        && WaitForSingleObject(process, 0) == WAIT_TIMEOUT && GetProcessId(process) == pid
        && !pipe.bytesAvailable() && !pipe.bytesToWrite();
}
}
