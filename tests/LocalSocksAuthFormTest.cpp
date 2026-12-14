#include "../src/LocalSocksAuthForm.h"
#include "../src/LocalSocksAuthStart.h"
#include <QApplication>
#include <QtTest>
#include <QTemporaryDir>

class LocalSocksAuthFormTest : public QObject {
    Q_OBJECT
private slots:
    void lifecycle() {
        QString saved;
        bool fail = false;
        int writes = 0;
        LocalSocksAuthForm form(false, false, {
            [&](const QString &, const QString &password) {
                ++writes;
                if (fail) return false;
                saved = password;
                return true;
            },
            [&] { if (fail) return false; saved.clear(); return true; }
        });
        auto *toggle = form.findChild<QCheckBox *>();
        const auto fields = form.findChildren<QLineEdit *>();
        QCOMPARE(fields.size(), 2);
        QCOMPARE(fields[1]->echoMode(), QLineEdit::Password);
        QCOMPARE(writes, 0);
        toggle->click();
        fields[0]->setText("fixture");
        fields[1]->setText(QString(128, QChar(0x00e9)));
        form.save();
        QCOMPARE(writes, 0);
        fields[1]->setText(QString(127, QChar(0x00e9)) + "a");
        form.save();
        QVERIFY(saved.toUtf8().size() == 255);
        QVERIFY(fields[1]->text().isEmpty());
        fields[0]->setText("fixture");
        fields[1]->setText("replacement-fixture");
        form.save();
        QVERIFY(saved == "replacement-fixture");
        fail = true;
        fields[0]->setText("fixture");
        fields[1]->setText("failed-fixture");
        form.save();
        QVERIFY(saved == "replacement-fixture");
        toggle->click();
        form.save();
        QVERIFY(toggle->isChecked());
        fail = false;
        toggle->click();
        form.save();
        QVERIFY(saved.isEmpty());
    }
    void profileTransactions() {
        struct Backend : LocalSocksAuthBackend {
            QHash<QUuid, QStringList> items;
            bool failCreate = false, failErase = false;
            bool create(QUuid id, const QString &u, const QString &p) override {
                if (failCreate || items.contains(id)) return false;
                items.insert(id, {u, p});
                return true;
            }
            bool load(QUuid id, QString &username, QString &password) override {
                const auto pair = items.value(id);
                username = pair.value(0);
                password = pair.value(1);
                return pair.size() == 2;
            }
            bool erase(QUuid id) override {
                if (failErase) return false;
                items.remove(id);
                return true;
            }
        } backend;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto profile = QUuid::createUuid();
        LocalSocksAuthBinding first(QDir(dir.path()), profile, backend);
        LocalSocksAuthBinding second(QDir(dir.path()), QUuid::createUuid(), backend);
        const QString user = "n13-synthetic-user", password = "n13-synthetic-password";
        for (bool save : {false, true}) {
            LocalSocksAuthForm editor(false, false, LocalSocksAuthForm::bind(first, {}));
            editor.findChild<QCheckBox *>()->click();
            const auto fields = editor.findChildren<QLineEdit *>();
            fields[0]->setText(user);
            fields[1]->setText(password);
            QVERIFY(backend.items.isEmpty());
            if (save) QVERIFY(editor.save());
        }
        QVERIFY(first.active().has_value());
        const auto old = *first.active();
        QVERIFY(!old.isNull());
        QVERIFY(second.active() == QUuid());
        using Result = LocalSocksAuthBinding::LoadResult;
        QString loadedUser = user, loadedPassword = password;
        QCOMPARE(second.load(loadedUser, loadedPassword), Result::Disabled);
        QVERIFY(loadedUser.isEmpty() && loadedPassword.isEmpty());
        QList<QJsonObject> received;
        auto send = [&](LocalSocksAuthBinding &binding, bool allowed) {
            QJsonObject request{{"config", "synthetic-profile"}};
            if (prepareLocalSocksStart(binding, allowed, request)) received.append(request);
        };
        send(first, false);
        QVERIFY(received.isEmpty());
        send(second, true);
        QVERIFY(received.size() == 1 && !received.last().contains("socks_auth"));
        send(first, true);
        const QJsonObject expected{{"username", user}, {"password", password}};
        QVERIFY(received.size() == 2 && received.last().value("socks_auth").toObject() == expected);
        QVERIFY(second.replace({}, "another-user", "another-password"));
        QCOMPARE(second.load(loadedUser, loadedPassword), Result::Loaded);
        QVERIFY(loadedUser == "another-user" && loadedPassword == "another-password");
        QCOMPARE(first.load(loadedUser, loadedPassword), Result::Loaded);
        QVERIFY(loadedUser == user && loadedPassword == password);
        backend.items[old] = {user};
        send(first, true);
        QCOMPARE(received.size(), 2);
        QCOMPARE(first.load(loadedUser, loadedPassword), Result::Error);
        QVERIFY(loadedUser.isEmpty() && loadedPassword.isEmpty());
        backend.items[old] = {user, password};
        backend.failCreate = true;
        QVERIFY(!first.replace(old, user, password));
        QVERIFY(first.active() == old);
        backend.failCreate = false;
        backend.failErase = true;
        QVERIFY(first.replace(old, user, password));
        const auto current = first.active();
        QVERIFY(current && *current != old);
        QVERIFY(!first.remove(old));
        QVERIFY(!first.remove(*current));
        backend.failErase = false;
        QVERIFY(first.remove(*current));
        QVERIFY(first.active() == QUuid());
        QVERIFY(backend.items.size() == 1 && backend.items.contains(*second.active()));
        for (const auto &name : QDir(dir.path()).entryList(QDir::Files)) {
            QFile file(dir.filePath(name));
            QVERIFY(file.open(QIODevice::ReadOnly));
            const auto bytes = file.readAll();
            QVERIFY(bytes.size() == 32 && !bytes.contains(user.toUtf8()) && !bytes.contains(password.toUtf8()));
        }
        QFile corrupt(dir.filePath(profile.toString() + ".binding"));
        QVERIFY(corrupt.open(QIODevice::WriteOnly));
        QCOMPARE(corrupt.write("broken"), 6);
        corrupt.close();
        QCOMPARE(first.load(loadedUser, loadedPassword), Result::Error);
        QVERIFY(loadedUser.isEmpty() && loadedPassword.isEmpty());
    }
    void unavailable() {
        for (bool manual : {false, true}) {
            LocalSocksAuthForm form(manual, false);
            QVERIFY(!form.findChild<QCheckBox *>()->isEnabled());
            QVERIFY(form.findChildren<QLineEdit *>().isEmpty());
        }
    }
};
QTEST_MAIN(LocalSocksAuthFormTest)
#include "LocalSocksAuthFormTest.moc"
