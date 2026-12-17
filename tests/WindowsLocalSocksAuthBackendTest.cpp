#include "../src/WindowsLocalSocksAuthBackend.h"
#include <QtTest>

namespace {
std::wstring key;
QByteArray value;
CREDENTIALW returned{};
int releases;
BOOL WINAPI writeFake(PCREDENTIALW entry, DWORD flags) {
    if (flags || entry->UserName || entry->Comment || entry->Type != CRED_TYPE_GENERIC ||
        entry->Persist != CRED_PERSIST_LOCAL_MACHINE) return FALSE;
    key = entry->TargetName;
    value = QByteArray(reinterpret_cast<char *>(entry->CredentialBlob), entry->CredentialBlobSize);
    return TRUE;
}
BOOL WINAPI readFake(LPCWSTR name, DWORD type, DWORD flags, PCREDENTIALW *out) {
    if (flags || type != CRED_TYPE_GENERIC || key != name) return FALSE;
    returned.TargetName = key.data();
    returned.Type = type;
    returned.CredentialBlob = reinterpret_cast<BYTE *>(value.data());
    returned.CredentialBlobSize = static_cast<DWORD>(value.size());
    *out = &returned;
    return TRUE;
}
BOOL WINAPI removeFake(LPCWSTR name, DWORD type, DWORD flags) {
    if (flags || type != CRED_TYPE_GENERIC) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    if (key != name) { SetLastError(ERROR_NOT_FOUND); return FALSE; }
    key.clear();
    return TRUE;
}
void WINAPI freeFake(PVOID ptr) { QCOMPARE(ptr, static_cast<void *>(&returned)); ++releases; }
}

class WindowsLocalSocksAuthBackendTest : public QObject {
    Q_OBJECT
private slots:
    void lifecycle() {
        WindowsLocalSocksAuthBackend backend({writeFake, readFake, removeFake, freeFake});
        const auto id = QUuid::createUuid();
        const auto other = QUuid::createUuid();
        const QString user = QStringLiteral("fake\u03bb");
        const QString secret = QStringLiteral("fake\0password");
        QString u, p;
        QVERIFY(!backend.create({}, user, secret));
        QVERIFY(!backend.erase({}));
        QVERIFY(backend.create(id, user, secret));
        QCOMPARE(QString::fromStdWString(key), "Bimeron/SOCKS/" + id.toString(QUuid::WithoutBraces));
        QVERIFY(backend.erase(other));
        QVERIFY(backend.load(id, u, p));
        QCOMPARE(u, user);
        QCOMPARE(p, secret);
        QVERIFY(!backend.load(other, u, p));
        QVERIFY(u.isEmpty() && p.isEmpty());
        QVERIFY(!backend.create(other, user, QString(3000, 'x')));
        value = "[1,2]";
        QVERIFY(!backend.load(id, u, p));
        QCOMPARE(releases, 2);
        QVERIFY(backend.erase(id));
        QVERIFY(backend.erase(id));
        QVERIFY(!backend.load(id, u, p));
    }
};
QTEST_APPLESS_MAIN(WindowsLocalSocksAuthBackendTest)
#include "WindowsLocalSocksAuthBackendTest.moc"
