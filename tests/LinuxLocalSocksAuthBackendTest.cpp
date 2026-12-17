#include "../src/LinuxLocalSocksAuthBackend.h"
#include <QHash>
#include <QtTest>

struct FakeService {
    static inline QHash<QByteArray, QByteArray> records;
    static bool store(const QByteArray &id, const QByteArray &value) {
        records.insert(id, value);
        return true;
    }
    static QByteArray lookup(const QByteArray &id) { return records.value(id); }
    static bool remove(const QByteArray &id) { records.remove(id); return true; }
};

class LinuxLocalSocksAuthBackendTest : public QObject {
    Q_OBJECT
private slots:
    void lifecycle() {
        LinuxLocalSocksAuthAdapter<FakeService> backend;
        const QUuid id = QUuid::createUuid(), other = QUuid::createUuid();
        const QString name = QString::fromUtf8("u\xc3\xa9"), secret = QStringLiteral("p\0\"\n");
        QString u, p;
        QVERIFY(backend.create(id, name, secret));
        QVERIFY(backend.create(other, "other", "private"));
        QVERIFY(FakeService::records.contains(id.toByteArray(QUuid::WithoutBraces)));
        QVERIFY(backend.load(id, u, p));
        QCOMPARE(u, name);
        QCOMPARE(p, secret);
        QVERIFY(backend.erase(id));
        QVERIFY(backend.erase(id));
        QVERIFY(!backend.load(id, u, p));
        QVERIFY(u.isEmpty() && p.isEmpty());
        QVERIFY(backend.load(other, u, p));
        QCOMPARE(p, QStringLiteral("private"));
        FakeService::records[other.toByteArray(QUuid::WithoutBraces)] = "[1,2]";
        QVERIFY(!backend.load(other, u, p));
        QVERIFY(u.isEmpty() && p.isEmpty());
        QVERIFY(!backend.create({}, name, secret));
        QVERIFY(!backend.erase({}));
        QVERIFY(!backend.load({}, u, p));
    }
};
QTEST_APPLESS_MAIN(LinuxLocalSocksAuthBackendTest)
#include "LinuxLocalSocksAuthBackendTest.moc"
