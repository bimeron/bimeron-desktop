#include "CoreClient.h"
#include "PinnedRepairImage.h"
#include "TrustedCore.h"
#include <QApplication>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QLabel>
#include <QLocalServer>
#include <QLocalSocket>
#include <QTemporaryDir>
#include <QRegularExpression>
#include <shlobj.h>
#include <QThread>
#include <QUuid>
#include <shellapi.h>
#include <cstdio>

namespace {
using PinnedRepairImage::Handle;

struct FileId {
    QString volume, file;
    bool operator==(const FileId &) const = default;
};

FileId identify(HANDLE file) {
    FILE_ID_INFO info{};
    if (!GetFileInformationByHandleEx(file, FileIdInfo, &info, sizeof(info))) return {};
    const QByteArray id(reinterpret_cast<const char *>(info.FileId.Identifier), 16);
    if (!info.VolumeSerialNumber || id == QByteArray(16, 0)) return {};
    return {QString::number(info.VolumeSerialNumber, 16).rightJustified(16, '0'), QString::fromLatin1(id.toHex())};
}

QString registeredBroker() {
    QString result;
    wchar_t *root = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_ProgramFiles, 0, nullptr, &root))) return {};
    const auto prefix = QDir::fromNativeSeparators(QString::fromWCharArray(root)) + '/';
    CoTaskMemFree(root);
    for (auto view : {KEY_WOW64_64KEY, KEY_WOW64_32KEY}) {
        HKEY key = nullptr;
        const auto opened = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"Software\\Bimeron Network\\Repair",
                                          0, KEY_READ | view, &key);
        if (opened == ERROR_FILE_NOT_FOUND) continue;
        if (opened != ERROR_SUCCESS) return {};
        wchar_t value[32768]{};
        DWORD bytes = sizeof(value);
        const auto read = RegGetValueW(key, nullptr, L"InstallDirectory", RRF_RT_REG_SZ, nullptr, value, &bytes);
        RegCloseKey(key);
        if (read != ERROR_SUCCESS || bytes != (wcslen(value) + 1) * sizeof(wchar_t)) return {};
        auto dir = QDir::fromNativeSeparators(QString::fromWCharArray(value));
        if (dir.endsWith('/')) dir.chop(1);
        if (!dir.startsWith(prefix, Qt::CaseInsensitive) || QDir::cleanPath(dir) != dir || dir.mid(2).contains(':')
            || GetDriveTypeW(QDir::toNativeSeparators(dir.left(3)).toStdWString().c_str()) != DRIVE_FIXED
            || !TrustedCore::protectedDirectory(dir)) return {};
        const auto path = QDir::cleanPath(dir + "/repair/bimeron-repair.exe");
        if (!result.isEmpty() && result.compare(path, Qt::CaseInsensitive)) return {};
        result = path;
    }
    return result;
}

QJsonObject request(const QString &command, const QJsonObject &args) {
    CoreClient client;
    QEventLoop loop;
    QJsonObject result;
    QObject::connect(&client, &CoreClient::replied, &loop, [&](const QString &, const QJsonObject &reply) {
        result = reply;
        loop.quit();
    });
    QObject::connect(&client, &CoreClient::failed, &loop, &QEventLoop::quit);
    QDeadlineTimer deadline(6000, Qt::PreciseTimer);
    if (client.request(command, args, 6000, Qt::PreciseTimer) && client.busy())
        loop.exec(QEventLoop::ExcludeUserInputEvents);
    if (deadline.hasExpired() || result.value("id") != client.lastRequestId() || result.value("version") != 1)
        return {};
    return result;
}

bool matches(const QJsonObject &r, const QString &instance, const QString &nonce,
             DWORD pid, const FileId &expected, bool copy) {
    if (!pid || expected.file.isEmpty() || r.value("instance") != instance || r.value("nonce") != nonce
        || r.value("broker_pid") != QJsonValue(qint64(pid)) || r.value("verified") != QJsonValue(!copy)) return false;
    const auto status = r.value("ntstatus").toString();
    if (copy)
        return r.size() == 8 && r.value("error") == "image_mismatch" && !r.contains("file_id")
            && !r.contains("volume_serial") && QRegularExpression(R"(\A[0-9a-f]{8}\z)").match(status).hasMatch()
            && status != "00000000" && status != "c0000022";
    return r.size() == 9 && status == "00000000" && !r.contains("error")
        && r.value("volume_serial") == expected.volume && r.value("file_id") == expected.file;
}

bool livePeer(QLocalSocket &pipe, qintptr descriptor, HANDLE process, DWORD pid) {
    ULONG peer = 0;
    return pid && pipe.state() == QLocalSocket::ConnectedState && pipe.socketDescriptor() == descriptor
        && GetNamedPipeServerProcessId(reinterpret_cast<HANDLE>(descriptor), &peer) && peer == pid
        && WaitForSingleObject(process, 0) == WAIT_TIMEOUT && GetProcessId(process) == pid
        && !pipe.bytesAvailable() && !pipe.bytesToWrite();
}

bool selfTest() {
    QTemporaryDir directory;
    const auto path = QCoreApplication::applicationFilePath();
    const auto copyPath = directory.filePath("copy.exe");
    QFile self(path);
    QCryptographicHash sha(QCryptographicHash::Sha256);
    if (!directory.isValid() || !self.open(QIODevice::ReadOnly) || !sha.addData(&self)) return false;
    self.close();
    if (!QFile::copy(path, copyPath)) return false;
    auto first = PinnedRepairImage::open(path, sha.result().toHex());
    auto second = PinnedRepairImage::open(copyPath, sha.result().toHex());
    if (!first || !second || identify(first.get()).file.isEmpty() || identify(second.get()).file.isEmpty()
        || identify(first.get()) == identify(second.get()) || PinnedRepairImage::open(copyPath, QByteArray(64, '0'))) return false;

    QLocalServer server;
    QLocalSocket client;
    const auto name = "BrokerProofTest." + QUuid::createUuid().toString(QUuid::Id128);
    client.connectToServer(name, QIODevice::ReadOnly);
    if (client.state() != QLocalSocket::UnconnectedState || client.error() != QLocalSocket::ServerNotFoundError
        || !server.listen(name)) return false;
    client.connectToServer(name, QIODevice::ReadOnly);
    if (!client.waitForConnected(1000) || !server.waitForNewConnection(1000)) return false;
    auto *peer = server.nextPendingConnection();
    if (!peer || client.isWritable() || peer->bytesAvailable()
        || !livePeer(client, client.socketDescriptor(), GetCurrentProcess(), GetCurrentProcessId())
        || livePeer(client, client.socketDescriptor(), GetCurrentProcess(), GetCurrentProcessId() + 1)
        || livePeer(client, -1, GetCurrentProcess(), GetCurrentProcessId())) return false;
    client.close();
    if (peer->state() != QLocalSocket::UnconnectedState && !peer->waitForDisconnected(1000)) return false;
    if (peer->bytesAvailable()) return false;

    const FileId file{"0123456789abcdef", QString(32, 'f')};
    QJsonObject reply{{"version", 1}, {"id", "test"}, {"instance", "a"}, {"nonce", "b"}, {"verified", true},
                      {"broker_pid", 7}, {"ntstatus", "00000000"}, {"volume_serial", file.volume}, {"file_id", file.file}};
    auto accepts = [&](bool copy) { return matches(reply, "a", "b", 7, file, copy); };
    if (!accepts(false) || accepts(true)) return false;
    for (const auto &key : {"instance", "nonce", "verified", "broker_pid", "file_id", "volume_serial", "ntstatus"}) {
        const auto saved = reply.take(key);
        reply.insert(key, "wrong");
        if (accepts(false)) return false;
        reply.insert(key, saved);
    }
    reply.remove("volume_serial");
    reply.remove("file_id");
    reply["verified"] = false;
    reply["error"] = "image_mismatch";
    if (accepts(true)) return false;
    reply["ntstatus"] = "c0000001";
    if (!accepts(true) || accepts(false)) return false;
    reply["ntstatus"] = "c0000022";
    return !accepts(true);
}

bool probe(bool copy, QJsonObject &log) {
    log["step"] = "limited_gui";
    TOKEN_ELEVATION elevation{};
    DWORD size = 0;
    HANDLE raw = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &raw)) return false;
    Handle token(raw);
    if (!GetTokenInformation(raw, TokenElevation, &elevation, sizeof(elevation), &size)
        || elevation.TokenIsElevated || !TrustedCore::protectedExecutable(QCoreApplication::applicationFilePath())) return false;
    log["step"] = "registered_broker";
    const auto path = registeredBroker();
    if (path.isEmpty() || !TrustedCore::protectedExecutable(path)) return false;
    const auto exe = copy ? QFileInfo(path).dir().filePath("bimeron-repair-copy.exe") : path;
    if (!TrustedCore::protectedExecutable(exe)) return false;
    auto installed = PinnedRepairImage::open(path, BROKER_SHA256);
    auto launched = PinnedRepairImage::open(exe, BROKER_SHA256);
    if (!installed || !launched) return false;
    const auto expected = identify(installed.get()), actual = identify(launched.get());
    if (expected.file.isEmpty() || actual.file.isEmpty() || expected.volume != actual.volume
        || (expected == actual) == copy) return false;
    log["volume_serial"] = expected.volume;
    log["installed_id"] = expected.file;
    log["launch_id"] = actual.file;
    log["sha256"] = BROKER_SHA256;
    log["step"] = "hello";
    const auto hello = request("hello", {});
    const auto instance = hello.value("instance").toString();
    if (hello.contains("error") || !QRegularExpression(R"(\A[0-9a-f]{32}\z)").match(instance).hasMatch()) return false;
    const auto nonce = QUuid::createUuid().toString(QUuid::Id128);
    const auto args = TrustedCore::windowsCommandLine({"repair-session-v3", nonce,
        QString::number(GetCurrentProcessId()), instance}).toStdWString();
    const auto file = QDir::toNativeSeparators(exe).toStdWString();
    const auto dir = QDir::toNativeSeparators(QFileInfo(exe).absolutePath()).toStdWString();
    QLabel owner("Bimeron broker image test. No recovery commands.");
    owner.show();
    QApplication::processEvents();
    log["step"] = "uac";
    SHELLEXECUTEINFOW launch{};
    launch.cbSize = sizeof(launch);
    launch.fMask = SEE_MASK_NOCLOSEPROCESS;
    launch.hwnd = reinterpret_cast<HWND>(owner.winId());
    launch.lpVerb = L"runas";
    launch.lpFile = file.c_str();
    launch.lpDirectory = dir.c_str();
    launch.lpParameters = args.c_str();
    launch.nShow = SW_HIDE;
    if (!ShellExecuteExW(&launch) || !launch.hProcess) return false;
    Handle process(launch.hProcess);
    const DWORD pid = GetProcessId(process.get());
    log["launch_pid"] = qint64(pid);
    log["step"] = "pipe";
    QLocalSocket pipe;
    QDeadlineTimer connectBudget(5000, Qt::PreciseTimer);
    while (pid && !connectBudget.hasExpired() && WaitForSingleObject(process.get(), 0) == WAIT_TIMEOUT) {
        pipe.connectToServer("Bimeron.Repair." + nonce, QIODevice::ReadOnly);
        if (pipe.state() == QLocalSocket::ConnectedState) break;
        if (pipe.state() == QLocalSocket::ConnectingState) {
            if (pipe.waitForConnected(100)) break;
            return false;
        }
        if (pipe.error() != QLocalSocket::ServerNotFoundError) return false;
        QThread::msleep(40);
    }
    const auto descriptor = pipe.socketDescriptor();
    if (pipe.isWritable() || !livePeer(pipe, descriptor, process.get(), pid)) return false;
    log["read_only_pipe"] = true;
    log["peer_pid"] = qint64(pid);
    log["step"] = "proof";
    QElapsedTimer elapsed;
    elapsed.start();
    const auto reply = request("probe_recovery_broker", {{"nonce", nonce}, {"instance", instance}});
    log["proof_ms"] = elapsed.elapsed();
    for (const auto &key : {"verified", "broker_pid", "error", "ntstatus", "volume_serial", "file_id"})
        if (reply.contains(key)) log["service_" + QString(key)] = reply.value(key);
    const bool alive = livePeer(pipe, descriptor, process.get(), pid);
    log["peer_still_live"] = alive;
    const bool valid = alive && identify(installed.get()) == expected && identify(launched.get()) == actual
        && matches(reply, instance, nonce, pid, expected, copy);
    pipe.close();
    DWORD code = 0;
    if (pipe.state() != QLocalSocket::UnconnectedState
        || WaitForSingleObject(process.get(), 2000) != WAIT_OBJECT_0
        || !GetExitCodeProcess(process.get(), &code)) return false;
    // The pinned probe exits successfully only after reading zero bytes and EOF.
    log["broker_exit"] = qint64(code);
    return valid && code == 0;
}
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() != 2) return 2;
    if (args[1] == "--self-test") return selfTest() ? 0 : 1;
    if (args[1] != "--installed" && args[1] != "--copy") return 2;
    QJsonObject log{{"mode", args[1]}, {"gui_pid", qint64(GetCurrentProcessId())}};
    const bool ok = probe(args[1] == "--copy", log);
    log["passed"] = ok;
    puts(QJsonDocument(log).toJson(QJsonDocument::Compact).constData());
    return ok ? 0 : 1;
}
