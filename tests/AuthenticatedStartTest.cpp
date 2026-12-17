#include "CoreClient.h"
#include "LocalSocksAuthStart.h"
#include <QTemporaryDir>

#include <QJsonDocument>
#include <QLocalServer>
#include <QSignalSpy>
#include <QTest>
#include <QUuid>

class AuthenticatedStartTest : public QObject {
    Q_OBJECT
private slots:
    void exchange_data() {
        QTest::addColumn<QString>("scenario");
        for (const char *name : {"success", "legacy", "missing_ack", "wrong_type", "changed_instance",
                                 "disconnect", "wrong_peer", "ordinary"})
            QTest::newRow(name) << QString::fromLatin1(name);
    }
    void exchange() {
        QFETCH(QString, scenario);
        QLocalServer server;
        QVERIFY(server.listen("bimeron-" + QUuid::createUuid().toString(QUuid::WithoutBraces)));
        CoreClient client;
        client.setEndpoint(server.serverName(), QCoreApplication::applicationPid() + (scenario == "wrong_peer"));
        QSignalSpy replies(&client, &CoreClient::replied);
        QSignalSpy failures(&client, &CoreClient::failed);
        int connections = 0;
        QList<QJsonObject> frames;
        connect(&server, &QLocalServer::newConnection, this, [&] {
            ++connections;
            auto *peer = server.nextPendingConnection();
            connect(peer, &QLocalSocket::readyRead, peer, [&, peer] {
                while (peer->canReadLine()) {
                    const auto frame = QJsonDocument::fromJson(peer->readLine()).object();
                    frames.append(frame);
                    QJsonObject reply{{"version", 1}, {"id", frame.value("id")}, {"instance", "fixture"}};
                    if (frame.value("command") == "hello") {
                        if (scenario == "disconnect") { peer->abort(); return; }
                        if (scenario != "legacy")
                            reply.insert("capabilities", QJsonObject{{"socks_auth_start_v1", 1}});
                        if (scenario != "missing_ack")
                            reply.insert("socks_auth_start_v1", scenario == "wrong_type" ? QJsonValue(1) : QJsonValue(true));
                        if (scenario == "changed_instance") reply.insert("instance", "other");
                    }
                    peer->write(QJsonDocument(reply).toJson(QJsonDocument::Compact) + '\n');
                    peer->flush();
                }
            });
        });
        QJsonObject args{{"config", "fixture.yml"}, {"instance", "fixture"}};
        struct TestBackend final : LocalSocksAuthBackend {
            QUuid stored;
            QString username, password;
            bool create(QUuid id, const QString &u, const QString &p) override {
                stored = id; username = u; password = p;
                return true;
            }
            bool load(QUuid id, QString &u, QString &p) override {
                if (id != stored) return false;
                u = username; p = password;
                return true;
            }
            bool erase(QUuid) override { return false; }
        } store;
        QTemporaryDir privateDir;
        QVERIFY(privateDir.isValid());
        LocalSocksAuthBinding binding(QDir(privateDir.path()), QUuid::createUuid(), store);
        if (scenario != "ordinary") QVERIFY(binding.replace({}, "fixture-u", "fixture-p"));
        QVERIFY(prepareLocalSocksStart(binding, BIMERON_CORECLIENT_SOCKS_AUTH_START_V1 == 1, args));
        QCOMPARE(args.contains("socks_auth"), scenario != "ordinary");
        QVERIFY(client.request("start", args, 1000));
        QTRY_COMPARE(replies.size() + failures.size(), 1);
        QCOMPARE(replies.size(), int(scenario == "success" || scenario == "ordinary"));
        QVERIFY(connections <= 1);
        if (scenario == "wrong_peer") { QVERIFY(frames.isEmpty()); return; }
        QCOMPARE(connections, 1);
        QCOMPARE(frames.size(), scenario == "success" ? 2 : 1);
        if (scenario != "ordinary") {
            const auto hello = frames.first();
            QCOMPARE(hello.size(), 4);
            QCOMPARE(hello.value("command"), QJsonValue("hello"));
            QCOMPARE(hello.value("socks_auth_start_v1"), QJsonValue(true));
            QCOMPARE(hello.value("version"), QJsonValue(1));
            QVERIFY(!hello.value("id").toString().isEmpty());
        }
        if (!replies.isEmpty()) {
            QCOMPARE(replies.first().first().toString(), "start");
            QCOMPARE(frames.last().value("command"), QJsonValue("start"));
            for (auto it = args.begin(); it != args.end(); ++it)
                QCOMPARE(frames.last().value(it.key()), it.value());
        }
    }
};

QTEST_GUILESS_MAIN(AuthenticatedStartTest)
#include "AuthenticatedStartTest.moc"
