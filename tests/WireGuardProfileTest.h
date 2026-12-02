#pragma once

// WireGuard/AmneziaWG regressions for profile-vless-test. Included after the
// test's require() helper. A fake `bimeron wireguard` bridge stands in for
// Core: it implements only what these fixtures need and is not a reference
// parser. Set BIMERON_WIREGUARD_CORE to a Core with the bridge to repeat the
// round trips against the real implementation.

#include "WireGuardCore.h"
#include "WireGuardForm.h"

#include <QToolButton>
#include <QKeyEvent>
#include <QElapsedTimer>
#include <QSemaphore>
#include <QMutex>
#include <memory>

namespace wireguardfixture {

const QString privateKey = QStringLiteral("PRIVATE_SENTINEL_aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa=");

QStringList splitLines(const QString &text) {
    QStringList lines;
    qsizetype start = 0;
    for (qsizetype i = 0; i < text.size(); ++i)
        if (text[i] == '\n') { lines << text.mid(start, i - start + 1); start = i + 1; }
    if (start < text.size()) lines << text.mid(start);
    return lines;
}

QString header(const QString &line) {
    QString trimmed = line.trimmed();
    if (trimmed.startsWith(QChar::ByteOrderMark)) trimmed.remove(0, 1);
    return trimmed.startsWith('[') && trimmed.endsWith(']') ? trimmed.mid(1, trimmed.size() - 2) : QString();
}

bool listKey(const QString &key) { return key == "Address" || key == "DNS" || key == "AllowedIPs"; }

QJsonObject inspect(const QString &text) {
    QJsonObject fields, result{{"version", 1}, {"format", "wireguard"}};
    QString section;
    int peers = 0;
    bool amnezia = false, ambiguous = false;
    QJsonArray problems;
    int number = 0;
    for (const QString &line : splitLines(text)) {
        ++number;
        const QString h = header(line);
        if (!h.isEmpty()) { section = h; peers += h == "Peer"; continue; }
        const QString content = line.trimmed();
        if (content.isEmpty() || content.startsWith('#')) continue;
        if (content == "Broken") { ambiguous = true; continue; }
        const qsizetype equal = content.indexOf('=');
        if (equal < 0) continue;
        const QString key = content.left(equal).trimmed(), value = content.mid(equal + 1).trimmed();
        const QString id = section + '/' + key;
        amnezia = amnezia || QRegularExpression("^(J|S|H|I)[0-9a-z]*$").match(key).hasMatch();
        fields.insert(id, fields.contains(id) && listKey(key) ? fields.value(id).toString() + ", " + value : value);
        if (id == "Peer/Endpoint" && value == "bad")
            problems.append(QJsonObject{{"code", "wireguard_endpoint_invalid"}, {"document", "wireguard"},
                {"section", "Peer"}, {"field", "Endpoint"}, {"line", number}, {"message", "endpoint is invalid"}});
    }
    if (ambiguous || peers > 1) {
        result.insert("fields_error", "ambiguous");
        return result;
    }
    if (!fields.contains("Interface/PrivateKey"))
        problems.append(QJsonObject{{"code", "option_missing"}, {"document", "wireguard"}, {"section", "Interface"},
            {"field", "PrivateKey"}, {"value", "absent"}, {"message", "required option is missing"}});
    const QString allowed = fields.value("Peer/AllowedIPs").toString();
    const bool v4 = allowed.contains("0.0.0.0/0"), v6 = allowed.contains("::/0");
    result.insert("fields", fields);
    result.insert("protocol", amnezia ? "amneziawg" : "wireguard");
    result.insert("awg_version", !amnezia ? "" : fields.contains("Interface/S3") ? "2.0" : "1.0");
    result.insert("secret_fields", QJsonArray{"Interface/PrivateKey", "Peer/PresharedKey", "Interface/HeaderProtectionKey"});
    result.insert("allowed_ips", QJsonObject{{"coverage", v4 && v6 ? "full" : v4 ? "ipv4_only" : "partial"}});
    result.insert("problems", problems);
    return result;
}

// Replaces the first key line, removes the others for an empty value, appends a
// missing key at the end of its section, and creates [Interface] first.
QString setField(const QString &text, const QString &section, const QString &key, const QString &value) {
    const QString eol = text.contains("\r\n") ? "\r\n" : "\n";
    QStringList lines = splitLines(text);
    QString current;
    int found = -1, sectionEnd = -1, sectionStart = -1;
    for (int i = 0; i < lines.size(); ++i) {
        const QString h = header(lines[i]);
        if (!h.isEmpty()) {
            if (current == section && sectionEnd < 0) sectionEnd = i;
            current = h;
            if (h == section) sectionStart = i;
            continue;
        }
        const QString content = lines[i].trimmed();
        if (current == section && content.section('=', 0, 0).trimmed() == key && content.contains('=')) {
            if (found < 0) found = i;
            else if (value.isEmpty()) { lines.removeAt(i--); continue; }
        }
    }
    if (current == section && sectionEnd < 0) sectionEnd = lines.size();
    const QString line = key + " = " + value + eol;
    if (found >= 0) {
        if (value.isEmpty()) lines.removeAt(found);
        else lines[found] = line;
    } else if (!value.isEmpty() && sectionStart >= 0) {
        int insert = sectionEnd;
        while (insert > sectionStart + 1 && lines[insert - 1].trimmed().isEmpty()) --insert;
        if (insert > 0 && !lines[insert - 1].endsWith('\n')) lines[insert - 1] += eol;
        lines.insert(insert, line);
    } else if (!value.isEmpty()) {
        const QString block = "[" + section + "]" + eol + line;
        if (section == "Interface") lines.prepend(block + (lines.isEmpty() ? QString() : eol));
        else {
            if (!lines.isEmpty() && !lines.last().endsWith('\n')) lines.last() += eol;
            lines << (lines.isEmpty() ? QString() : eol) + block;
        }
    }
    return lines.join(QString());
}

struct Bridge {
    QMutex mutex;
    QStringList operations;
    QJsonObject capabilities{{"supported", true}, {"document_api", 1}, {"reserved", true}};
    QJsonObject handle(const QByteArray &input) {
        QMutexLocker lock(&mutex);
        const QJsonObject request = QJsonDocument::fromJson(input).object();
        const QString op = request.value("op").toString();
        operations << op;
        if (op == "capabilities") return {{"version", 1}, {"capabilities", capabilities}};
        const QString text = request.value("text").toString();
        if (op == "detect") {
            const bool bimeron = text.contains("[Profile]");
            const bool wireGuard = text.contains("[Peer]") || text.contains("PrivateKey");
            if (bimeron && wireGuard) return {{"version", 1}, {"problems", QJsonArray{QJsonObject{{"code", "document_format_ambiguous"}}}}};
            if (!bimeron && !wireGuard) return {{"version", 1}, {"problems", QJsonArray{QJsonObject{{"code", "document_format_unknown"}}}}};
            return {{"version", 1}, {"format", bimeron ? "bimeron" : "wireguard"}};
        }
        if (op == "generate_keypair") return {{"version", 1}, {"private_key", "GENERATED"}, {"public_key", "GENERATED_PUBLIC"}};
        if (op == "generate_preshared_key") return {{"version", 1}, {"preshared_key", "GENERATED_PSK"}};
        if (op == "public_key") {
            if (request.value("private_key").toString() == privateKey) return {{"version", 1}, {"public_key", "IMPORTED_PUBLIC"}};
            return {{"version", 1}, {"problems", QJsonArray{QJsonObject{{"code", "wireguard_key_invalid"}}}}};
        }
        if (op == "inspect") return inspect(text);
        if (op == "edit") {
            QString edited = text;
            for (const auto &value : request.value("operations").toArray()) {
                const auto operation = value.toObject();
                if (operation.value("value").toString().contains('#')) {
                    QJsonObject refused = inspect(text);
                    refused.insert("text", text);
                    refused.insert("error", "request failed");
                    refused.insert("problems", QJsonArray{QJsonObject{{"code", "value_has_invalid_characters"}, {"document", "wireguard"},
                        {"section", operation.value("section")}, {"field", operation.value("key")}}});
                    return refused;
                }
                edited = setField(edited, operation.value("section").toString(), operation.value("key").toString(), operation.value("value").toString());
            }
            QJsonObject result = inspect(edited);
            result.insert("text", edited);
            return result;
        }
        if (op == "import_uri") {
            const QString uri = request.value("uri").toString();
            if (uri != "wg://good" && uri != "wg://reserved" && uri != "wireguard://reserved")
                return {{"version", 1}, {"problems", QJsonArray{QJsonObject{{"code", "wireguard_reserved_unsupported"}}}}};
            QString converted = "[Interface]\nPrivateKey = " + privateKey + "\nAddress = 10.0.0.2/32\n\n[Peer]\nPublicKey = PUBLIC\nEndpoint = vpn.example:51820\nAllowedIPs = 0.0.0.0/0, ::/0\n";
            if (uri.endsWith("reserved")) converted += "Reserved = 0, 2, 255\n";
            QJsonObject result = inspect(converted);
            result.insert("text", converted);
            result.insert("name", "Linked");
            return result;
        }
        return {{"version", 1}, {"problems", QJsonArray{QJsonObject{{"code", "invalid_request"}}}}};
    }
};

QTabWidget *tabs(QWidget &editor) { return editor.findChild<QTabWidget *>(); }

int tabIndex(QWidget &editor, const QString &text) {
    auto *widget = tabs(editor);
    for (int i = 0; i < widget->count(); ++i) if (widget->tabText(i) == text) return i;
    return -1;
}

} // namespace wireguardfixture

static void wireGuardStorage(const QString &directory) {
    using namespace wireguardfixture;
    const QString root = QDir(directory).filePath("wireguard-store");
    ProfileStore store(root);
    const QByteArray profile = "[Profile]\nVersion = 1\nName = Pair\n\n[AccessKey]\nFile = wireguard.conf\n\n[Interface]\nMode = vpn\n\n[Routing]\nDefault = proxy\n";
    // Exact bytes: BOM, CRLF, comments and a missing final newline survive.
    const QByteArray key = "\xEF\xBB\xBF# provider comment\r\n[Interface]\r\nPrivateKey = " + privateKey.toUtf8() + "\r\n\r\n[Peer]\r\nPublicKey = PUBLIC";
    QString error;
    const QString path = store.createPair(profile, key, &error);
    require(!path.isEmpty() && error.isEmpty());
    QFile stored(path);
    require(stored.open(QIODevice::ReadOnly));
    const QString storedText = QString::fromUtf8(stored.readAll());
    stored.close();
    const QString reference = ProfileStore::keyFileReference(storedText);
    require(ProfileStore::managedKeyFile(path, reference) && !reference.contains('/'));
    require(storedText == QString::fromUtf8(profile).replace("File = wireguard.conf", "File = " + reference));
    QByteArray readBack;
    require(ProfileStore::readKeyFile(path, reference, &readBack) && readBack == key);
    require(ProfileStore::keyFileText(key).toUtf8() == key && ProfileStore::keyFileText(key).startsWith(QChar::ByteOrderMark));
    require(!ProfileStore::managedKeyFile(path, "../" + reference) && !ProfileStore::managedKeyFile(path, "other.12345678.wg.conf"));

    // Saving a new key revision writes it first, then the profile, then removes the old file.
    const QByteArray edited = key + "\r\nEndpoint = vpn.example:51820\r\n";
    require(ProfileStore::writeProfilePair(path, storedText.toUtf8(), &edited, &error));
    QFile updated(path);
    require(updated.open(QIODevice::ReadOnly));
    const QString updatedText = QString::fromUtf8(updated.readAll());
    updated.close();
    const QString next = ProfileStore::keyFileReference(updatedText);
    require(next != reference && ProfileStore::managedKeyFile(path, next));
    require(!QFileInfo::exists(ProfileStore::keyFilePath(path, reference)));
    require(ProfileStore::readKeyFile(path, next, &readBack) && readBack == edited);
    // A profile-only save keeps the reference.
    const QByteArray renamed = updatedText.toUtf8().replace("Name = Pair", "Name = Renamed");
    require(ProfileStore::writeProfilePair(path, renamed, nullptr, &error));
    QFile renamedFile(path);
    require(renamedFile.open(QIODevice::ReadOnly) && renamedFile.readAll() == renamed);
    renamedFile.close();

    // A failed profile replacement keeps the previous pair and leaves no new key file.
    const QStringList before = QDir(root).entryList(QDir::Files);
    require(QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::ReadUser));
    require(!ProfileStore::writeProfilePair(path, renamed, &key, &error) && !error.isEmpty());
    require(QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadUser | QFileDevice::WriteUser));
    require(QDir(root).entryList(QDir::Files) == before);
    require(ProfileStore::readKeyFile(path, next, &readBack) && readBack == edited);

    // Core decodes quoted values with Go escapes; the reference is read the same way,
    // so an escaped managed name is still recognized and its key file is found.
    const QString escaped = QString(next).replace(0, 1, "\\x" + QString::number(next.at(0).unicode(), 16));
    const QString quotedProfile = QString::fromUtf8(renamed).replace("File = " + next, "File = \"" + escaped + "\"");
    require(ProfileStore::keyFileReference(quotedProfile) == next && ProfileStore::managedKeyFile(path, ProfileStore::keyFileReference(quotedProfile)));
    require(ProfileStore::readKeyFile(path, ProfileStore::keyFileReference(quotedProfile), &readBack) && readBack == edited);
    require(ProfileStore::keyFileReference("[AccessKey]\nFile = \"\\164\\u0075n\\U0000006eel.conf\"\n") == "tunnel.conf");
    require(ProfileStore::keyFileReference("[AccessKey]\nFile = \"a\\tb\\\\c\"\n") == "a\tb\\c");
    require(ProfileStore::keyFileReference("[AccessKey]\nFile = \"bad\\q\"\n") == "\"bad\\q\"");
    // A valid name Desktop cannot represent (not UTF-8) is not looked up at all.
    require(ProfileStore::keyFileReference("[AccessKey]\nFile = \"\\xff\"\n").isEmpty());
    // A decoded leading U+FEFF stays part of the name, as in Core.
    require(ProfileStore::keyFileReference("[AccessKey]\nFile = \"\\xef\\xbb\\xbftunnel.conf\"\n") == QString(QChar(0xfeff)) + "tunnel.conf");

    // Removal deletes the pair; an external key file is never deleted.
    require(ProfileStore::removeProfileFiles(path, &error));
    require(!QFileInfo::exists(path) && !QFileInfo::exists(ProfileStore::keyFilePath(path, next)));
    const QString external = QDir(directory).filePath("external-wireguard.conf");
    QFile externalFile(external);
    require(externalFile.open(QIODevice::WriteOnly) && externalFile.write(key) == key.size());
    externalFile.close();
    const QString foreign = QDir(root).filePath("foreign.conf");
    require(ProfileStore::writeConfig(foreign, "[Profile]\nVersion = 1\n[AccessKey]\nFile = " + external.toUtf8() + "\n"));
    require(ProfileStore::removeProfileFiles(foreign, &error) && QFileInfo::exists(external));
}

static bool awaitWireGuardResult(const std::function<bool()> &ready) {
    QElapsedTimer elapsed;
    elapsed.start();
    while (!ready() && elapsed.elapsed() < 5000)
        QApplication::processEvents(QEventLoop::AllEvents, 30);
    return ready();
}

static void wireGuardDelayedDerivation() {
    struct DelayedReply {
        QSemaphore entered, resume, returned;
    };
    auto delayed = std::make_shared<DelayedReply>();
    WireGuardCore::setRunner([delayed](const QString &, const QByteArray &input, QString *) {
        const QString key = QJsonDocument::fromJson(input).object().value("private_key").toString();
        if (key == "delayed") {
            delayed->entered.release();
            if (!delayed->resume.tryAcquire(1, 5000)) return QJsonObject();
            delayed->returned.release();
        }
        return QJsonObject{{"version", 1}, {"public_key", key == "delayed" ? "OLD_PUBLIC" : "NEW_PUBLIC"}};
    });
    QWidget networkPage;
    auto *network = new QFormLayout(&networkPage);
    auto form = std::make_unique<WireGuardForm>(network, "fake-core", QJsonArray{"public_key"});
    auto *display = form->findChild<QLineEdit *>("wireGuardClientPublicKey");
    QStringList displayed;
    QObject::connect(display, &QLineEdit::textChanged, form.get(), [&displayed](const QString &value) { displayed << value; });
    form->setValues({{"Interface/PrivateKey", "delayed"}});
    require(awaitWireGuardResult([&] { return delayed->entered.available() == 1; }));
    form->setValues({{"Interface/PrivateKey", "replacement"}});
    delayed->resume.release();
    require(awaitWireGuardResult([&] { return display->text() == "NEW_PUBLIC"; }));
    require(!displayed.contains("OLD_PUBLIC"));
    form->setValues({{"Interface/PrivateKey", "delayed"}});
    require(awaitWireGuardResult([&] { return delayed->entered.available() == 2; }));
    form.reset();
    delayed->resume.release();
    require(awaitWireGuardResult([&] { return delayed->returned.available() == 2; }));
    WireGuardCore::setRunner({});
}

static void wireGuardDelayedGeneration() {
    auto gate = std::make_shared<QSemaphore>();
    WireGuardCore::setRunner([gate](const QString &, const QByteArray &input, QString *) {
        if (!gate->tryAcquire(1, 5000)) return QJsonObject();
        const auto op = QJsonDocument::fromJson(input).object().value("op").toString();
        if (op == "generate_keypair")
            return QJsonObject{{"version", 1}, {"private_key", "GENERATED"}, {"public_key", "GENERATED_PUBLIC"}};
        return QJsonObject{{"version", 1}, {"preshared_key", "GENERATED_PSK"}};
    });
    QWidget networkPage;
    auto *network = new QFormLayout(&networkPage);
    WireGuardForm form(network, "fake-core", QJsonArray{"generate_keypair", "generate_preshared_key"});
    auto *psk = form.findChild<QPushButton *>("wireGuardGeneratePsk");
    const auto finishRequest = [&] {
        bool delivered = false;
        // Previous watchers are removed before another request starts.
        auto *watcher = form.findChild<QFutureWatcherBase *>();
        require(watcher);
        QObject::connect(watcher, &QFutureWatcherBase::finished, &form, [&] { delivered = true; });
        gate->release();
        require(awaitWireGuardResult([&] { return delivered; }));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    };
    form.initializeNewKey();
    require(form.keyGenerationPending());
    form.edit("Interface/PrivateKey")->setText("typed");
    finishRequest();
    require(form.edit("Interface/PrivateKey")->text() == "typed");
    psk->click();
    form.edit("Peer/PresharedKey")->setText("typed PSK");
    finishRequest();
    require(form.edit("Peer/PresharedKey")->text() == "typed PSK");
    psk->click();
    form.invalidateKeyGeneration(); // Changed source or raw draft.
    finishRequest();
    require(form.edit("Peer/PresharedKey")->text() == "typed PSK");
    WireGuardCore::setRunner({});
}

static void wireGuardEditor(const QString &directory) {
    wireGuardDelayedDerivation();
    wireGuardDelayedGeneration();
    using namespace wireguardfixture;
    Bridge bridge;
    WireGuardCore::setRunner([&bridge](const QString &, const QByteArray &input, QString *) { return bridge.handle(input); });
    const QJsonObject caps{{"vpn", true}, {"proxy", true}, {"ip_split", true}, {"domain_split", true},
        {"wireguard", QJsonObject{{"supported", true}}}};
    const auto accepted = [](const QString &, CoreFailure *) { return true; };
    const QString profile = "[Profile]\nVersion = 1\nName = Tunnel\n\n[AccessKey]\nFile = tunnel.0badc0de.wg.conf\n\n[Interface]\nMode = vpn\n\n[Routing]\nDefault = proxy\n";
    const QString key = QString(QChar::ByteOrderMark) + "# provider comment\r\n[Interface]\r\nPrivateKey = " + privateKey
        + "\r\nAddress = 10.0.0.2/32\r\nJc = 4\r\n\r\n[Peer]\r\nPublicKey = PUBLIC\r\nPresharedKey = PSK_SENTINEL\r\nEndpoint = vpn.example:51820\r\nAllowedIPs = 0.0.0.0/0\r\n";
    const QString path = QDir(directory).filePath("tunnel.conf");
    {
        const QString plain = QString(key).remove("Jc = 4\r\n");
        const QString withReserved = plain + "Reserved = 0,  2,255\r\n";
        auto input = [](QWidget &editor, int index) {
            return editor.findChild<QLineEdit *>(QStringLiteral("wireGuardReservedByte%1").arg(index));
        };
        auto save = [](QWidget &editor) { editor.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click(); };
        for (const QString &uri : {QStringLiteral("wg://reserved"), QStringLiteral("wireguard://reserved")}) {
            const auto imported = WireGuardCore::importUri("fake-core", uri);
            require(imported.answered() && !imported.text().isEmpty());
            ProfileEditorDialog linked(profile, caps, nullptr, accepted, "fake-core", path, false, imported.text());
            require(input(linked, 1)->text() == "0" && input(linked, 2)->text() == "2" && input(linked, 3)->text() == "255");
        }
        require(WireGuardCore::detect("fake-core", withReserved).format() == "wireguard");
        ProfileEditorDialog editor(profile, caps, nullptr, accepted, "fake-core", path, false, withReserved);
        auto *tabWidget = tabs(editor);
        const int form = tabIndex(editor, "WireGuard"), raw = tabIndex(editor, "WG/AWG config");
        tabWidget->setCurrentIndex(form);
        editor.show();
        QApplication::processEvents();
        auto *keepalive = editor.findChild<QLineEdit *>("wireGuardPeer_PersistentKeepalive");
        keepalive->setFocus();
        for (int i = 1; i <= 3; ++i) {
            QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
            QApplication::sendEvent(editor.focusWidget(), &tab);
            require(editor.focusWidget() == input(editor, i));
        }
        require(input(editor, 1)->text() == "0" && input(editor, 2)->text() == "2" && input(editor, 3)->text() == "255");
        editor.findChild<QLineEdit *>("wireGuardPeer_Endpoint")->setText("other.example:51820");
        require(editor.wireGuardText().contains("Reserved = 0,  2,255\r\n"));
        auto *byte = input(editor, 2);
        byte->selectAll();
        byte->insert("256");
        require(byte->text() == "2");
        byte->clear();
        require(editor.wireGuardText() == withReserved);
        for (bool saving : {false, true}) {
            bool warned = false;
            QTimer::singleShot(0, [&warned] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                warned = dialog != nullptr;
                if (dialog) dialog->reject();
            });
            if (saving) save(editor);
            else tabWidget->setCurrentIndex(raw);
            require(warned && editor.result() != QDialog::Accepted && byte->text().isEmpty());
        }
        for (int i = 1; i <= 3; ++i) input(editor, i)->setText("0");
        require(editor.wireGuardText().contains("Reserved = 0, 0, 0\r\n"));
        const int editCalls = bridge.operations.count("edit");
        QElapsedTimer timer;
        timer.start();
        for (int i = 0; i < 1000; ++i) editor.wireGuardText();
        std::fprintf(stdout, "Reserved: 1000 cached draft reads in %.2f ms\n", timer.nsecsElapsed() / 1e6);
        require(bridge.operations.count("edit") == editCalls);
        tabWidget->setCurrentIndex(raw);
        auto *rawEdit = editor.findChild<QPlainTextEdit *>("wireGuardRawConfig");
        require(rawEdit->toPlainText().contains("Reserved = 0, 0, 0\n"));
        rawEdit->setPlainText(rawEdit->toPlainText().replace("0, 0, 0", "255, 0, 42"));
        tabWidget->setCurrentIndex(form);
        require(input(editor, 1)->text() == "255" && input(editor, 2)->text() == "0" && input(editor, 3)->text() == "42");
        save(editor);
        require(editor.result() == QDialog::Accepted);
        ProfileStore store(QDir(directory).filePath("reserved-store"));
        QString error;
        const QString savedPath = store.createPair(editor.configText().toUtf8(), editor.wireGuardText().toUtf8(), &error);
        require(!savedPath.isEmpty() && error.isEmpty());
        QFile savedProfile(savedPath);
        require(savedProfile.open(QIODevice::ReadOnly));
        const QString savedText = QString::fromUtf8(savedProfile.readAll());
        QByteArray savedConfig;
        require(ProfileStore::readKeyFile(savedPath, ProfileStore::keyFileReference(savedText), &savedConfig));
        ProfileEditorDialog reopened(savedText, caps, nullptr, accepted, "fake-core", savedPath, false, ProfileStore::keyFileText(savedConfig));
        require(input(reopened, 3)->text() == "42");
        for (int i = 1; i <= 3; ++i) input(reopened, i)->clear();
        require(!reopened.wireGuardText().contains("Reserved"));
        const QString awg = key + "Reserved = 0, 2, 255\r\n";
        ProfileEditorDialog hidden(profile, caps, nullptr, accepted, "fake-core", path, false, awg);
        auto *hiddenInput = input(hidden, 1);
        require(hiddenInput->parentWidget()->parentWidget()->isHidden() && hidden.wireGuardText() == awg);
        hidden.findChild<QLineEdit *>("wireGuardPeer_Endpoint")->setText("other.example:51820");
        require(hidden.wireGuardText().contains("Reserved = 0, 2, 255\r\n"));
        for (const auto &advertisement : {QJsonValue(QJsonValue::Undefined), QJsonValue(false)}) {
            if (advertisement.isUndefined()) bridge.capabilities.remove("reserved");
            else bridge.capabilities.insert("reserved", advertisement);
            ProfileEditorDialog legacy(profile, caps, nullptr, accepted, "fake-core", path, false, withReserved);
            require(!tabs(legacy)->isTabEnabled(tabIndex(legacy, "WireGuard")));
            require(legacy.findChild<QPlainTextEdit *>("wireGuardRawConfig")->isReadOnly());
            require(legacy.wireGuardText() == withReserved);
        }
        {
            ProfileEditorDialog legacy(profile, caps, nullptr, accepted, "fake-core", path, false, plain);
            auto *legacyTabs = tabs(legacy);
            const int rawIndex = tabIndex(legacy, "WG/AWG config"), formIndex = tabIndex(legacy, "WireGuard");
            legacyTabs->setCurrentIndex(rawIndex);
            auto *rawConfig = legacy.findChild<QPlainTextEdit *>("wireGuardRawConfig");
            rawConfig->setPlainText(withReserved);
            QTimer::singleShot(0, [] {
                if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) box->reject();
            });
            legacyTabs->setCurrentIndex(formIndex);
            require(legacyTabs->currentIndex() == rawIndex && !rawConfig->isReadOnly());
            rawConfig->setPlainText(plain);
            legacyTabs->setCurrentIndex(formIndex);
            require(legacyTabs->currentIndex() == formIndex && legacy.wireGuardText() == plain);
        }
        bridge.capabilities.insert("reserved", true);
    }
    {
        QStringList networks;
        for (int i = 0; i < 64; ++i)
            networks << QString("10.0.%1.0/24").arg(i) << QString("2001:db8:%1::/48").arg(i, 0, 16);
        QString longKey = key;
        longKey.replace("0.0.0.0/0", networks.join(", "));
        ProfileEditorDialog editor(profile, caps, nullptr, accepted, "fake-core", path, false, longKey);
        auto *tabWidget = tabs(editor);
        tabWidget->setCurrentIndex(tabIndex(editor, "Routing"));
        editor.resize(620, 460);
        editor.show();
        QApplication::processEvents();
        auto *summary = editor.findChild<QLabel *>("allowedIpsList");
        require(summary->text().contains("128"));
        auto *showAll = summary->parentWidget()->findChild<QPushButton *>();
        require(showAll && showAll->isVisible());
        QTimer::singleShot(0, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            require(dialog);
            auto *list = dialog->findChild<QPlainTextEdit *>();
            require(list && list->isReadOnly() && list->toPlainText() == networks.join('\n'));
            dialog->reject();
        });
        showAll->click();
        QApplication::processEvents();
        require(editor.focusWidget() == showAll);
        tabWidget->setCurrentIndex(tabIndex(editor, "AmneziaWG"));
        auto *toggle = editor.findChild<QToolButton *>("amneziaToggle");
        require(!toggle->icon().isNull());
        require(toggle->focusPolicy() & Qt::TabFocus);
        QKeyEvent press(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
        QKeyEvent release(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
        QApplication::sendEvent(toggle, &press);
        QApplication::sendEvent(toggle, &release);
        require(toggle->isChecked());

        // Choose a list that wraps onto exactly two lines at this editor width.
        tabWidget->setCurrentIndex(tabIndex(editor, "Routing"));
        QStringList shortList;
        const QFontMetrics metrics(summary->font());
        const int width = summary->parentWidget()->width();
        while (metrics.horizontalAdvance("AllowedIPs: " + shortList.join(", ")) <= width)
            shortList << networks.at(shortList.size());
        editor.findChild<QLineEdit *>("wireGuardPeer_AllowedIPs")->setText(shortList.join(", "));
        QElapsedTimer timer; timer.start();
        while (showAll->isVisible() && timer.elapsed() < 3000) QApplication::processEvents(QEventLoop::AllEvents, 50);
        require(summary->text() == "AllowedIPs: " + shortList.join(", ") && !showAll->isVisible());
    }
    {
        ProfileEditorDialog editor(profile, caps, nullptr, accepted, "fake-core", path, false, key);
        auto *tabWidget = tabs(editor);
        const int form = tabIndex(editor, "AmneziaWG"), raw = tabIndex(editor, "WG/AWG config");
        require(form >= 0 && raw >= 0 && tabWidget->isTabVisible(form) && tabWidget->isTabEnabled(form) && tabWidget->isTabVisible(raw));
        require(tabWidget->tabText(tabWidget->count() - 1) == "Bimeron config");
        require(editor.isWireGuard() && editor.findChild<QComboBox *>("keySource")->currentData() == "WireGuard");
        // No-op: both documents keep their bytes.
        require(editor.configText() == profile && editor.wireGuardText() == key);
        auto *secret = editor.findChild<QLineEdit *>("wireGuardInterface_PrivateKey");
        require(secret && secret->text() == privateKey && secret->echoMode() == QLineEdit::Password);
        editor.findChild<QPushButton *>("wireGuardInterface_PrivateKeyReveal")->click();
        require(secret->echoMode() == QLineEdit::Normal);
        // AmneziaWG parameters are collapsed and summarized.
        auto *toggle = editor.findChild<QToolButton *>("amneziaToggle");
        require(toggle && !toggle->isChecked() && toggle->text().contains('1'));
        require(editor.findChild<QWidget *>("amneziaParameters")->isHidden());
        require(editor.findChild<QLineEdit *>("wireGuardInterface_Jc")->text() == "4");
        // The routing tab shows the priority and the IPv4-only note.
        auto *mode = editor.findChild<QComboBox *>("allowedIpsMode");
        require(mode && mode->currentData() == "direct" && !editor.findChild<QWidget *>("allowedIpsGroup")->isHidden());
        require(editor.findChild<QLabel *>("allowedIpsList")->text().contains("0.0.0.0/0"));
        require(editor.findChild<QLabel *>("allowedIpsNote")->text().contains("IPv4"));

        // A field edit becomes a Core set_field; untouched bytes stay.
        auto *endpoint = editor.findChild<QLineEdit *>("wireGuardPeer_Endpoint");
        endpoint->setText("other.example:51820");
        QString edited = editor.wireGuardText();
        require(edited.contains("Endpoint = other.example:51820\r\n") && edited.startsWith(QChar::ByteOrderMark)
            && edited.contains("# provider comment\r\n") && edited.contains("PresharedKey = PSK_SENTINEL"));
        // Clearing an optional field removes its line.
        editor.findChild<QLineEdit *>("wireGuardPeer_PresharedKey")->setText({});
        edited = editor.wireGuardText();
        require(!edited.contains("PresharedKey") && bridge.operations.contains("edit"));
        require(editor.configText() == profile);

        // Raw WG/AWG edits reach the fields after leaving the tab.
        tabWidget->setCurrentIndex(raw);
        auto *rawEdit = editor.findChild<QPlainTextEdit *>("wireGuardRawConfig");
        require(rawEdit->toPlainText().contains("other.example"));
        rawEdit->setPlainText(rawEdit->toPlainText().replace("Jc = 4", "Jc = 4\nMTU = 1380"));
        tabWidget->setCurrentIndex(form);
        require(tabWidget->currentIndex() == form && editor.findChild<QLineEdit *>("wireGuardInterface_MTU")->text() == "1380");
        // A CRLF document keeps CRLF after Raw edits.
        require(editor.wireGuardText().contains("MTU = 1380\r\n"));

        // AllowedIPs only: Bimeron rules are inactive and explained.
        mode->setCurrentIndex(mode->findData("only"));
        require(!editor.findChild<QWidget *>("routingRules")->isEnabled());
        require(editor.findChild<QLabel *>("allowedIpsNote")->text().contains("inactive"));
        require(editor.configText().contains("AllowedIPsMode = only"));
        const QString retained = editor.configText() + "[Rule]\nDomain = example.invalid\nAction = direct\n"
            "[Rule]\nGeoIP = zz\nAction = direct\n";
        require(routingCompatibilityError(retained, {}).isEmpty() && GeoDataSelection::requiredKinds(retained).isEmpty());
        const QString active = QString(retained).replace("AllowedIPsMode = only", "AllowedIPsMode = block");
        require(!routingCompatibilityError(active, {}).isEmpty() && GeoDataSelection::requiredKinds(active).contains("geoip"));
        mode->setCurrentIndex(mode->findData("direct"));
        require(editor.findChild<QWidget *>("routingRules")->isEnabled() && !editor.configText().contains("AllowedIPsMode"));

        // A Core problem names the WireGuard field; the private key never appears.
        endpoint->setText("bad");
        QElapsedTimer wait;
        wait.start();
        auto *status = editor.findChild<QLabel *>("wireGuardStatus");
        while (wait.elapsed() < 3000 && !status->text().contains("Endpoint")) QApplication::processEvents(QEventLoop::AllEvents, 50);
        require(status->text().contains("Endpoint") && !status->text().contains(privateKey));
        // A refused edit keeps the draft and blocks Save with a message.
        endpoint->setText("vpn.example:51820");
        editor.findChild<QLineEdit *>("wireGuardInterface_Address")->setText("10.0.0.2/32 # comment");
        editor.wireGuardText();
        editor.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
        const auto *problem = editor.findChild<QLabel *>("wireGuardInterface_AddressProblem");
        require(problem && !problem->isHidden() && !problem->text().isEmpty());
        require(editor.findChild<QLineEdit *>("wireGuardInterface_Address")->text() == "10.0.0.2/32 # comment");
        require(editor.result() != QDialog::Accepted);
    }
    {
        const QString quotedMode = profile + "AllowedIPsMode = \"\\x6fnly\"\n";
        ProfileEditorDialog editor(quotedMode, caps, nullptr, accepted, "fake-core", path, false, key);
        require(editor.findChild<QComboBox *>("allowedIpsMode")->currentData() == "only");
        require(!editor.findChild<QWidget *>("routingRules")->isEnabled() && editor.configText() == quotedMode);
    }
    {
        // Ambiguous documents stay in the WG/AWG config tab.
        ProfileEditorDialog editor(profile, caps, nullptr, accepted, "fake-core", path, false, "[Interface]\nBroken\n[Peer]\n");
        require(!tabs(editor)->isTabEnabled(tabIndex(editor, "WireGuard")) && tabs(editor)->isTabEnabled(tabIndex(editor, "WG/AWG config")));
        require(editor.wireGuardText() == "[Interface]\nBroken\n[Peer]\n");
    }
    {
        // An older service: the profile opens with a notice.
        ProfileEditorDialog editor(profile, QJsonObject{{"vpn", true}}, nullptr, accepted, "fake-core", path, false, key);
        require(!editor.findChild<QLabel *>("wireGuardServiceUnavailable")->isHidden());
        ProfileEditorDialog current(profile, caps, nullptr, accepted, "fake-core", path, false, key);
        require(current.findChild<QLabel *>("wireGuardServiceUnavailable")->isHidden());
        // Other profiles show no WireGuard tabs and keep the Raw config title.
        ProfileEditorDialog plain("[Profile]\nVersion = 1\n[AccessKey]\nType = socks5\nServer = example.com\nPort = 1080\n", caps, nullptr, accepted, "fake-core");
        require(!plain.isWireGuard() && !tabs(plain)->isTabVisible(tabIndex(plain, "WireGuard"))
            && tabs(plain)->tabText(tabs(plain)->count() - 1) == "Raw config");
    }
    {
        bridge.capabilities.insert("key_operations", QJsonArray{"generate_keypair", "public_key", "generate_preshared_key"});
        bridge.operations.clear();
        ProfileEditorDialog imported(profile, caps, nullptr, accepted, "fake-core", path, false, key);
        auto *derived = imported.findChild<QLineEdit *>("wireGuardClientPublicKey");
        require(derived && derived->isReadOnly());
        require(awaitWireGuardResult([&] { return derived->text() == "IMPORTED_PUBLIC"; }));
        require(imported.wireGuardText() == key && !bridge.operations.contains("generate_keypair"));
        ProfileEditorDialog fresh({}, caps, nullptr, accepted, "fake-core", {}, true);
        auto *source = fresh.findChild<QComboBox *>("keySource");
        require(!bridge.operations.contains("generate_keypair"));
        source->setCurrentIndex(source->findData("WireGuard"));
        auto *secret = fresh.findChild<QLineEdit *>("wireGuardInterface_PrivateKey");
        auto *publicKey = fresh.findChild<QLineEdit *>("wireGuardClientPublicKey");
        require(secret && publicKey && awaitWireGuardResult([&] { return secret->text() == "GENERATED" && publicKey->text() == "GENERATED_PUBLIC"; }));
        source->setCurrentIndex(source->findData("Explicit"));
        source->setCurrentIndex(source->findData("WireGuard"));
        require(bridge.operations.count("generate_keypair") == 1);
        auto *generate = fresh.findChild<QPushButton *>("wireGuardGeneratePsk");
        require(generate && !fresh.wireGuardText().contains("PresharedKey"));
        generate->click();
        require(awaitWireGuardResult([&] { return fresh.findChild<QLineEdit *>("wireGuardPeer_PresharedKey")->text() == "GENERATED_PSK"; }));
        require(fresh.wireGuardText().contains("PresharedKey = GENERATED_PSK"));
        secret->setText("INVALID");
        require(publicKey->text().isEmpty());
        bridge.capabilities.remove("key_operations");
    }
    {
        // Creation offers WireGuard only with service and CLI support.
        ProfileEditorDialog draft({}, caps, nullptr, accepted, "fake-core", {}, true);
        auto *sources = draft.findChild<QComboBox *>("keySource");
        require(sources->findData("WireGuard") >= 0 && !draft.findChild<QLabel *>("wireGuardUnavailable"));
        sources->setCurrentIndex(sources->findData("WireGuard"));
        require(draft.isWireGuard() && tabs(draft)->isTabVisible(tabIndex(draft, "WireGuard")));
        require(!draft.findChild<QLineEdit *>("wireGuardClientPublicKey") && !draft.findChild<QPushButton *>("wireGuardGeneratePsk"));
        require(draft.findChild<QLineEdit *>("wireGuardInterface_PrivateKey")->text().isEmpty());
        auto *name = draft.findChild<ProfileNameEdit *>("profileName");
        require(name);
        name->setText("Created");
        draft.findChild<QLineEdit *>("wireGuardInterface_PrivateKey")->setText(privateKey);
        draft.findChild<QLineEdit *>("wireGuardPeer_Endpoint")->setText("vpn.example:51820");
        const QString created = draft.wireGuardText();
        require(created.startsWith("[Interface]\nPrivateKey = ") && created.contains("[Peer]\n") && created.contains("AllowedIPs = 0.0.0.0/0, ::/0"));
        const QString createdProfile = draft.configText();
        require(createdProfile.contains("File = ") && createdProfile.contains("Name = Created") && !createdProfile.contains("DNS ="));
        ProfileEditorDialog older({}, QJsonObject{{"vpn", true}}, nullptr, accepted, "fake-core", {}, true);
        require(older.findChild<QComboBox *>("keySource")->findData("WireGuard") < 0 && older.findChild<QLabel *>("wireGuardUnavailable"));
        bridge.capabilities = {{"supported", false}};
        ProfileEditorDialog oldCli({}, caps, nullptr, accepted, "fake-core", {}, true);
        require(oldCli.findChild<QComboBox *>("keySource")->findData("WireGuard") < 0);
        // A capability without the editing bridge (document_api 0) is not enough to create profiles.
        bridge.capabilities = {{"supported", true}, {"document_api", 0}};
        ProfileEditorDialog noBridge({}, caps, nullptr, accepted, "fake-core", {}, true);
        require(noBridge.findChild<QComboBox *>("keySource")->findData("WireGuard") < 0);
    }
    {
        // The managed File reference cannot be redirected through the Bimeron config tab.
        ProfileEditorDialog editor(profile, caps, nullptr, accepted, "fake-core", path, false, key);
        auto *tabWidget = tabs(editor);
        tabWidget->setCurrentIndex(tabWidget->count() - 1);
        auto *raw = editor.findChild<QPlainTextEdit *>("rawConfig");
        raw->setPlainText(QString(profile).replace("tunnel.0badc0de.wg.conf", "missing.wg.conf"));
        QString message;
        QTimer::singleShot(0, [&message] {
            if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) { message = box->text(); box->accept(); }
        });
        editor.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
        require(message.contains("managed by Bimeron") && editor.result() != QDialog::Accepted);
    }
    {
        // The reference keeps every character Core reads: an invisible U+FEFF inside the
        // managed name is a different file and is refused, while a document BOM is not part of it.
        require(ProfileStore::keyFileReference(QString(QChar(0xfeff)) + "[AccessKey]\nFile = a.wg.conf\n") == "a.wg.conf");
        require(ProfileStore::keyFileReference("[AccessKey]\nFile = a" + QString(QChar(0xfeff)) + ".wg.conf\n") != "a.wg.conf");
        ProfileEditorDialog editor(profile, caps, nullptr, accepted, "fake-core", path, false, key);
        auto *tabWidget = tabs(editor);
        tabWidget->setCurrentIndex(tabWidget->count() - 1);
        auto *raw = editor.findChild<QPlainTextEdit *>("rawConfig");
        raw->setPlainText(QString(profile).replace("tunnel.0badc0de.wg.conf", "tunnel.0badc0de" + QString(QChar(0xfeff)) + ".wg.conf"));
        QString message;
        QTimer::singleShot(0, [&message] {
            if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) { message = box->text(); box->accept(); }
        });
        editor.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
        require(message.contains("managed by Bimeron") && editor.result() != QDialog::Accepted);
    }
    {
        // AmneziaWG 3.1 booleans are Not set / On / Off choices: any accepted spelling loads,
        // untouched values keep their bytes, On/Off write 1/0 and Not set removes the key.
        const QString awg = "[Interface]\nPrivateKey = " + privateKey + "\nRandomTrailers = on\nDisableCookies = false\n\n[Peer]\nPublicKey = PUBLIC\n";
        ProfileEditorDialog editor(profile, caps, nullptr, accepted, "fake-core", path, false, awg);
        auto *trailers = editor.findChild<QComboBox *>("wireGuardInterface_RandomTrailers");
        auto *cookies = editor.findChild<QComboBox *>("wireGuardInterface_DisableCookies");
        require(trailers && cookies && trailers->count() == 3);
        require(trailers->currentIndex() == 1 && cookies->currentIndex() == 2 && editor.wireGuardText() == awg);
        trailers->setCurrentIndex(0);
        cookies->setCurrentIndex(1);
        const QString edited = editor.wireGuardText();
        require(!edited.contains("RandomTrailers") && edited.contains("DisableCookies = 1\n"));
        cookies->setCurrentIndex(2);
        require(editor.wireGuardText().contains("DisableCookies = 0\n"));
        // A value Core would reject shows Not set and is kept until the user chooses.
        const QString odd = "[Interface]\nPrivateKey = " + privateKey + "\nRandomTrailers = maybe\n\n[Peer]\nPublicKey = PUBLIC\n";
        ProfileEditorDialog oddEditor(profile, caps, nullptr, accepted, "fake-core", path, false, odd);
        require(oddEditor.findChild<QComboBox *>("wireGuardInterface_RandomTrailers")->currentIndex() == 0 && oddEditor.wireGuardText() == odd);
    }
    {
        // An unsupported wrapper section leaves the independently editable sibling on Network.
        ProfileEditorDialog editor(profile + "[Future]\nSetting = value\n", caps, nullptr, accepted, "fake-core", path, false, key);
        auto *network = tabs(editor);
        require(network->isTabEnabled(tabIndex(editor, "Network")));
        auto *mtu = editor.findChild<QLineEdit *>("wireGuardInterface_MTU");
        mtu->setText("1380");
        require(editor.wireGuardText().contains("MTU = 1380") && editor.configText().contains("Setting = value"));
    }
    {
        // Saving a legacy profile drops matching and differing wrapper settings.
        const QString legacy = QString(profile).replace("Mode = vpn", "Mode = vpn\n# preserved\nDNS = 192.0.2.1\nMTU = 1400");
        for (const QString &settings : {QString(), QString("DNS = 192.0.2.1\nMTU = 1400\n"), QString("DNS = 192.0.2.2\nMTU = 1380\n")}) {
            const QString sibling = "[Interface]\n" + settings + "# retained\nPrivateKey = " + privateKey + "\n[Peer]\nPublicKey = PUBLIC\n";
            ProfileEditorDialog editor(legacy, caps, nullptr, accepted, "fake-core", path, false, sibling);
            require(editor.configText() == QString(profile).replace("Mode = vpn", "Mode = vpn\n# preserved"));
            require(editor.wireGuardText() == sibling);
            auto *mtu = editor.findChild<QLineEdit *>("wireGuardInterface_MTU");
            require(mtu->text() == inspect(sibling).value("fields").toObject().value("Interface/MTU").toString());
            mtu->setText("1390");
            require(editor.wireGuardText().contains("# retained\n") && editor.wireGuardText().contains("MTU = 1390"));
        }
    }
    {
        // An untouched value longer than QLineEdit's default limit survives an unrelated edit.
        QStringList networks;
        for (int i = 0; i < 2500; ++i) networks << QString("10.%1.%2.0/24").arg(i / 256).arg(i % 256);
        const QString longAllowed = networks.join(", ");
        require(longAllowed.size() > 32767);
        const QString longKey = "[Interface]\nPrivateKey = " + privateKey + "\nAddress = 10.0.0.2/32\n\n[Peer]\nPublicKey = PUBLIC\nAllowedIPs = " + longAllowed + "\n";
        ProfileEditorDialog editor(profile, caps, nullptr, accepted, "fake-core", path, false, longKey);
        require(editor.findChild<QLineEdit *>("wireGuardPeer_AllowedIPs")->text() == longAllowed);
        editor.findChild<QLineEdit *>("wireGuardInterface_MTU")->setText("1380");
        const QString edited = editor.wireGuardText();
        require(edited.contains("AllowedIPs = " + longAllowed + "\n") && edited.contains("MTU = 1380"));
    }
    {
        // A refused field edit still asks before discarding.
        ProfileEditorDialog editor(profile, caps, nullptr, accepted, "fake-core", path, false, key);
        editor.findChild<QLineEdit *>("wireGuardInterface_Address")->setText("10.0.0.2/32 # comment");
        require(editor.wireGuardText() == key);
        bool asked = false;
        QTimer::singleShot(0, [&asked] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            asked = box != nullptr;
            if (box) for (auto *button : box->buttons()) if (box->buttonRole(button) == QMessageBox::DestructiveRole) button->click();
        });
        editor.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Cancel)->click();
        require(asked);
    }
    {
        // The IPv4-only note applies where Core applies it: direct and only, not block or ignore.
        ProfileEditorDialog editor(profile, caps, nullptr, accepted, "fake-core", path, false, key);
        auto *mode = editor.findChild<QComboBox *>("allowedIpsMode");
        auto *note = editor.findChild<QLabel *>("allowedIpsNote");
        require(note->text().contains("only because it is outside AllowedIPs"));
        mode->setCurrentIndex(mode->findData("block"));
        require(!note->text().contains("IPv4"));
        mode->setCurrentIndex(mode->findData("ignore"));
        require(!note->text().contains("IPv4"));
        mode->setCurrentIndex(mode->findData("only"));
        require(note->text().contains("IPv4") && note->text().contains("inactive"));
    }
    {
        // A WireGuard creation draft stays WireGuard after a Bimeron config edit.
        bridge.capabilities = {{"supported", true}, {"document_api", 1}, {"reserved", true}};
        ProfileEditorDialog draft({}, caps, nullptr, accepted, "fake-core", {}, true);
        auto *sources = draft.findChild<QComboBox *>("keySource");
        sources->setCurrentIndex(sources->findData("WireGuard"));
        draft.findChild<QLineEdit *>("wireGuardInterface_PrivateKey")->setText(privateKey);
        bool pairValidated = false;
        draft.setPairValidator([&pairValidated](const QString &, const QString &key, CoreFailure *) {
            pairValidated = key.contains("PrivateKey");
            return true;
        });
        auto *tabWidget = tabs(draft);
        tabWidget->setCurrentIndex(tabWidget->count() - 1);
        auto *raw = draft.findChild<QPlainTextEdit *>("rawConfig");
        raw->setPlainText(raw->toPlainText().replace("Name = ", "Name = Renamed"));
        tabWidget->setCurrentIndex(0);
        require(tabWidget->currentIndex() == 0 && pairValidated);
        require(draft.isWireGuard() && sources->currentData() == "WireGuard" && tabWidget->isTabVisible(tabIndex(draft, "WireGuard")));
        require(draft.wireGuardText().contains("PrivateKey = " + privateKey) && draft.configText().contains("Name = Renamed"));
    }
    {
        // A creation draft cannot redirect or drop the placeholder reference.
        ProfileEditorDialog draft({}, caps, nullptr, accepted, "fake-core", {}, true);
        auto *sources = draft.findChild<QComboBox *>("keySource");
        sources->setCurrentIndex(sources->findData("WireGuard"));
        draft.findChild<QLineEdit *>("wireGuardInterface_PrivateKey")->setText(privateKey);
        bool validated = false;
        draft.setPairValidator([&validated](const QString &, const QString &, CoreFailure *) { validated = true; return true; });
        auto *tabWidget = tabs(draft);
        tabWidget->setCurrentIndex(tabWidget->count() - 1);
        auto *raw = draft.findChild<QPlainTextEdit *>("rawConfig");
        raw->setPlainText(raw->toPlainText().replace("File = wireguard.conf", "File = other.conf"));
        QString message;
        QTimer::singleShot(0, [&message] {
            if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) { message = box->text(); box->accept(); }
        });
        draft.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
        require(message.contains("wireguard.conf") && !validated && draft.result() != QDialog::Accepted);
    }
    {
        // Referenced files are read only when local and regular; Core reports the rest.
        const QString folder = QDir(directory).filePath("wireguard-folder.conf");
        require(QDir().mkpath(folder) && !ProfileStore::localRegularFile(folder));
        QByteArray unused;
        require(!ProfileStore::readKeyFile(QDir(directory).filePath("p.conf"), "wireguard-folder.conf", &unused));
        require(ProfileStore::sshFilesReadable("[AccessKey]\nFile = wireguard-folder.conf\n", QDir(directory).filePath("p.conf")));
        require(!ProfileStore::importReferencesSafe(("[AccessKey]\nFile = " + folder + "\n").toUtf8()));
#ifdef Q_OS_WIN
        // A junction can redirect a local-looking path to a network share: any
        // reparse point along the path is refused without following it.
        const QString target = QDir(directory).filePath("junction-target");
        const QString junction = QDir(directory).filePath("junction-link");
        require(QDir().mkpath(target));
        QFile inside(QDir(target).filePath("tunnel.conf"));
        require(inside.open(QIODevice::WriteOnly) && inside.write("[Peer]\n") == 7);
        inside.close();
        QProcess link;
        link.start("cmd.exe", {"/c", "mklink", "/J", QDir::toNativeSeparators(junction), QDir::toNativeSeparators(target)});
        if (link.waitForFinished(10000) && link.exitCode() == 0) {
            require(ProfileStore::localRegularFile(QDir(target).filePath("tunnel.conf")));
            require(!ProfileStore::localRegularFile(QDir(junction).filePath("tunnel.conf")));
            // rmdir removes the junction itself, never the target contents.
            QDir().rmdir(junction);
        } else {
            std::fprintf(stdout, "Junction fixture skipped: mklink /J is unavailable.\n");
        }
#endif
    }
    {
        // A non-WireGuard text in the WG/AWG config tab is refused before the pair is validated or saved.
        ProfileEditorDialog editor(profile, caps, nullptr, accepted, "fake-core", path, false, key);
        bool pairValidated = false;
        editor.setPairValidator([&pairValidated](const QString &, const QString &, CoreFailure *) { pairValidated = true; return true; });
        auto *tabWidget = tabs(editor);
        tabWidget->setCurrentIndex(tabIndex(editor, "WG/AWG config"));
        editor.findChild<QPlainTextEdit *>("wireGuardRawConfig")->setPlainText("trojan://SENTINEL@example.com:443");
        QString message;
        QTimer::singleShot(0, [&message] {
            auto *dialog = QApplication::activeModalWidget();
            if (auto *box = qobject_cast<QMessageBox *>(dialog)) message = box->text();
            else if (dialog && dialog->objectName() == "coreProblemDialog") message = "shown: " + dialog->findChild<QLabel *>("coreProblemText")->text();
            if (dialog) static_cast<QDialog *>(dialog)->reject();
        });
        editor.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
        require(!message.isEmpty() && !pairValidated && editor.result() != QDialog::Accepted && !message.contains("SENTINEL"));
    }
    {
        // A refused field draft is not replaced by the original text in the WG/AWG config tab.
        ProfileEditorDialog editor(profile, caps, nullptr, accepted, "fake-core", path, false, key);
        editor.findChild<QLineEdit *>("wireGuardPeer_Endpoint")->setText("other.example:51820");
        editor.findChild<QLineEdit *>("wireGuardInterface_Address")->setText("10.0.0.2/32 # comment");
        bool warned = false;
        QTimer::singleShot(0, [&warned] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            warned = box && box->objectName() == "wireGuardFieldsPending";
            if (box) box->accept();
        });
        auto *tabWidget = tabs(editor);
        tabWidget->setCurrentIndex(tabIndex(editor, "WG/AWG config"));
        require(warned && tabWidget->currentIndex() == tabIndex(editor, "AmneziaWG"));
        require(editor.findChild<QLineEdit *>("wireGuardPeer_Endpoint")->text() == "other.example:51820");
    }
    {
        // A refused WG field never traps a Bimeron config edit: the user returns to the
        // WireGuard tab, corrects the field and saves both edits.
        ProfileEditorDialog editor(profile, caps, nullptr, accepted, "fake-core", path, false, key);
        QString savedProfile, savedKey;
        editor.setPairValidator([&](const QString &text, const QString &wg, CoreFailure *) { savedProfile = text; savedKey = wg; return true; });
        auto *address = editor.findChild<QLineEdit *>("wireGuardInterface_Address");
        address->setText("10.0.0.2/32 # comment");
        auto *tabWidget = tabs(editor);
        tabWidget->setCurrentIndex(tabWidget->count() - 1);
        auto *raw = editor.findChild<QPlainTextEdit *>("rawConfig");
        raw->setPlainText(raw->toPlainText().replace("Name = Tunnel", "Name = Renamed"));
        const int form = tabIndex(editor, "AmneziaWG");
        tabWidget->setCurrentIndex(form);
        require(tabWidget->currentIndex() == form);
        address->setText("10.0.0.3/32");
        editor.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
        require(editor.result() == QDialog::Accepted && savedProfile.contains("Name = Renamed") && savedKey.contains("Address = 10.0.0.3/32"));
    }
    {
        // A problems-only inspection (for example an oversized text) keeps the WG/AWG config tab.
        ProfileEditorDialog editor(profile, caps, nullptr, accepted, "fake-core", path, false, key);
        WireGuardCore::setRunner([&bridge](const QString &, const QByteArray &input, QString *) {
            if (QJsonDocument::fromJson(input).object().value("op") == "inspect")
                return QJsonObject{{"version", 1}, {"problems", QJsonArray{QJsonObject{{"code", "file_too_large"}, {"document", "wireguard"}, {"message", "too large"}}}}};
            return bridge.handle(input);
        });
        auto *tabWidget = tabs(editor);
        const int raw = tabIndex(editor, "WG/AWG config");
        tabWidget->setCurrentIndex(raw);
        editor.findChild<QPlainTextEdit *>("wireGuardRawConfig")->setPlainText("[Interface]\nPrivateKey = huge\n");
        bool rejected = false;
        QTimer::singleShot(0, [&rejected] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            rejected = box && box->objectName() == "wireGuardRawRejected";
            if (box) box->accept();
        });
        tabWidget->setCurrentIndex(tabIndex(editor, "AmneziaWG"));
        require(rejected && tabWidget->currentIndex() == raw);
        require(editor.findChild<QLineEdit *>("wireGuardPeer_Endpoint")->text() == "vpn.example:51820");
        WireGuardCore::setRunner([&bridge](const QString &, const QByteArray &input, QString *) { return bridge.handle(input); });
    }
    {
        // Removing the last field: Core omits the empty fields map, which is still a valid reply.
        WireGuardCore::setRunner([](const QString &, const QByteArray &input, QString *) {
            const QJsonObject request = QJsonDocument::fromJson(input).object();
            if (request.value("op") == "edit")
                return QJsonObject{{"version", 1}, {"format", "wireguard"}, {"protocol", "wireguard"}, {"text", "[Interface]\n"},
                    {"problems", QJsonArray{QJsonObject{{"code", "value_required"}, {"document", "wireguard"}, {"section", "Interface"}, {"field", "PrivateKey"}}}}};
            return QJsonObject{{"version", 1}, {"format", "wireguard"}, {"protocol", "wireguard"},
                {"fields", QJsonObject{{"Interface/PrivateKey", "KEY"}}}};
        });
        ProfileEditorDialog editor(profile, caps, nullptr, accepted, "fake-core", path, false, "[Interface]\nPrivateKey = KEY\n");
        editor.findChild<QLineEdit *>("wireGuardInterface_PrivateKey")->setText({});
        require(editor.wireGuardText() == "[Interface]\n");
        // Incomplete capability and detection replies are transient, never verdicts.
        WireGuardCore::setRunner([](const QString &, const QByteArray &input, QString *) {
            const QString op = QJsonDocument::fromJson(input).object().value("op").toString();
            return op == "capabilities" ? QJsonObject{{"version", 1}, {"capabilities", QJsonObject{}}}
                                        : QJsonObject{{"version", 1}, {"format", ""}};
        });
        bool definitive = true;
        require(!WireGuardCore::cliSupported("fake-core", &definitive) && !definitive);
        const auto detected = WireGuardCore::detect("fake-core", "[Peer]\n");
        require(!detected.answered() && !detected.definitive);
        WireGuardCore::setRunner([&bridge](const QString &, const QByteArray &input, QString *) { return bridge.handle(input); });
    }
    {
        // A transient failure during live validation is retried on Save for the same draft.
        int failures = 1;
        WireGuardCore::setRunner([&bridge, &failures](const QString &, const QByteArray &input, QString *error) {
            if (QJsonDocument::fromJson(input).object().value("op") == "edit" && failures > 0) {
                --failures;
                *error = "timed out";
                return QJsonObject();
            }
            return bridge.handle(input);
        });
        ProfileEditorDialog editor(profile, caps, nullptr, accepted, "fake-core", path, false, key);
        // A refresh after the failure renders the last inspection without asking Core again.
        int edits = 0;
        WireGuardCore::setRunner([&bridge, &failures, &edits](const QString &, const QByteArray &input, QString *error) {
            if (QJsonDocument::fromJson(input).object().value("op") == "edit") {
                ++edits;
                if (failures > 0) { --failures; *error = "timed out"; return QJsonObject(); }
            }
            return bridge.handle(input);
        });
        bool pairValidated = false;
        editor.setPairValidator([&pairValidated](const QString &, const QString &draftKey, CoreFailure *) {
            pairValidated = draftKey.contains("PersistentKeepalive = 25");
            return true;
        });
        editor.findChild<QLineEdit *>("wireGuardPeer_PersistentKeepalive")->setText("25");
        require(editor.wireGuardText() == key && failures == 0 && edits == 1);
        editor.findChild<QComboBox *>("allowedIpsMode")->setCurrentIndex(1);
        require(edits == 1);
        editor.findChild<QComboBox *>("allowedIpsMode")->setCurrentIndex(0);
        editor.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
        require(pairValidated && editor.result() == QDialog::Accepted);
        WireGuardCore::setRunner([&bridge](const QString &, const QByteArray &input, QString *) { return bridge.handle(input); });
    }
    {
        // A failing runner is a transient reply, never a cached verdict.
        WireGuardCore::setRunner([](const QString &, const QByteArray &, QString *error) { *error = "unavailable"; return QJsonObject(); });
        const auto reply = WireGuardCore::detect("fake-core", "[Peer]\n");
        require(!reply.answered() && !reply.definitive);
    }
    WireGuardCore::setRunner({});
    {
        // Process level: malformed output, then a syntactically valid but incomplete
        // reply, are not cached; the next probe retries and succeeds.
        const QString scriptDirectory = QDir(directory).filePath("flaky-core");
        require(QDir().mkpath(scriptDirectory));
#ifdef Q_OS_WIN
        const QString script = QDir(scriptDirectory).filePath("flaky-core.cmd");
        const QByteArray body = "@echo off\r\n"
            "if exist \"%~dp0second.flag\" (\r\n  echo {\"version\":1,\"capabilities\":{\"supported\":true,\"document_api\":1}}\r\n  exit /b 0\r\n)\r\n"
            "if exist \"%~dp0first.flag\" (\r\n  type nul > \"%~dp0second.flag\"\r\n  echo {}\r\n  exit /b 0\r\n)\r\n"
            "type nul > \"%~dp0first.flag\"\r\necho not json\r\n";
#else
        const QString script = QDir(scriptDirectory).filePath("flaky-core");
        const QByteArray body = "#!/bin/sh\ncat > /dev/null\nd=\"$(dirname \"$0\")\"\n"
            "if [ -e \"$d/second.flag\" ]; then echo '{\"version\":1,\"capabilities\":{\"supported\":true,\"document_api\":1}}'; exit 0; fi\n"
            "if [ -e \"$d/first.flag\" ]; then : > \"$d/second.flag\"; echo '{}'; exit 0; fi\n"
            ": > \"$d/first.flag\"\necho 'not json'\n";
#endif
        QFile file(script);
        require(file.open(QIODevice::WriteOnly) && file.write(body) == body.size());
        file.close();
        require(file.setPermissions(file.permissions() | QFileDevice::ExeOwner));
        bool definitive = true;
        require(!WireGuardCore::cliSupported(script, &definitive) && !definitive);
        require(!WireGuardCore::cliSupported(script, &definitive) && !definitive);
        require(WireGuardCore::cliSupported(script, &definitive) && definitive);
        // An incomplete edit reply is transient too.
        WireGuardCore::setRunner([](const QString &, const QByteArray &, QString *) { return QJsonObject{{"version", 1}}; });
        const auto incomplete = WireGuardCore::edit("fake-core", "[Peer]\n", QJsonArray{WireGuardCore::setField("Peer", "Endpoint", "vpn.example:51820")});
        require(!incomplete.answered() && !incomplete.definitive);
        WireGuardCore::setRunner({});
    }
    require(!ProfileStore::localRegularFile(directory) && !ProfileStore::localRegularFile("relative.conf"));
#ifdef Q_OS_WIN
    require(!ProfileStore::localRegularFile("\\\\server.invalid\\share\\tunnel.conf") && !ProfileStore::localRegularFile("\\\\?\\C:\\tunnel.conf"));
#endif

    // WireGuard connection codes survive diagnostic export; unknown text is still redacted.
    for (const char *code : {"wireguard_handshake_timeout", "wireguard_socket_failed", "wireguard_platform_limit", "invalid_wireguard_transport"})
        require(safeCoreCode(code) == code);
    require(safeCoreCode("wireguard_SENTINEL") == "redacted_error");

    // Bridge helpers.
    require(WireGuardCore::protocolLabel(QJsonObject{{"protocol", "wireguard"}}) == "WireGuard");
    require(WireGuardCore::protocolLabel(QJsonObject{{"protocol", "amneziawg"}, {"awg_version", "2.0"}}) == "AmneziaWG 2.0");
    require(WireGuardCore::protocolLabel(QJsonObject{{"protocol", "amneziawg"}, {"awg_version", "9"}}) == "AmneziaWG");
    require(WireGuardCore::linkScheme(" vpn://AAAA") && WireGuardCore::linkScheme("wireguard://k@h:1") && WireGuardCore::linkScheme("WG://k@h:1"));
    require(!WireGuardCore::linkScheme("vless://x@h:1") && !WireGuardCore::linkScheme("wg:/x"));
    require(!WireGuardCore::serviceSupported(QJsonObject{{"wireguard", true}}) && WireGuardCore::serviceSupported(QJsonObject{{"wireguard", QJsonObject{{"supported", true}}}}));
    const auto problems = parseCoreProblems(QJsonArray{QJsonObject{{"code", "wireguard_key_invalid"}, {"document", "wireguard"}, {"section", "Interface"}, {"field", "PrivateKey"}},
        QJsonObject{{"code", "dns_invalid"}, {"document", "other"}, {"section", "Interface"}, {"field", "DNS"}}});
    require(problems.size() == 2 && problems[0].document == "wireguard" && problems[0].fieldKey() == "WireGuard.Interface.PrivateKey");
    require(problems[1].document.isEmpty() && problems[1].fieldKey() == "Interface.DNS");

    // Document-only Reserved smoke test. This also supports intermediate branch builds
    // that can edit the document but refuse its use in a complete profile.
    const QString reservedCore = qEnvironmentVariable("BIMERON_WIREGUARD_RESERVED_CORE");
    if (!reservedCore.isEmpty()) {
        const QString authority = "yAnz5TF%2BlXXJte14tji3zlMNq%2Bhd2rYUIgJBgB3fBmk%3D@203.0.113.1:51820"
            "?publickey=xTIBA5rboUvnH4htodjb6e697QjLERt1NAB4mZqp8Dg%3D&address=10.0.0.2%2F32&allowedips=0.0.0.0%2F0";
        for (const QString &prefix : {QStringLiteral("wg://"), QStringLiteral("wireguard://")}) {
            const QString encoded = prefix == "wg://" ? "0%2C2%2C255" : "0-2-255";
            const auto imported = WireGuardCore::importUri(reservedCore, prefix + authority + "&reserved=" + encoded);
            require(imported.answered() && !imported.text().isEmpty());
            require(WireGuardCore::detect(reservedCore, imported.text()).format() == "wireguard");
            require(!WireGuardCore::inspect(reservedCore, imported.text()).fields().value("Peer/Reserved").toString().isEmpty());
            ProfileEditorDialog editor(profile, caps, nullptr, accepted, reservedCore, path, false, imported.text());
            require(editor.findChild<QLineEdit *>("wireGuardReservedByte1")->text() == "0");
            require(editor.findChild<QLineEdit *>("wireGuardReservedByte2")->text() == "2");
            auto *last = editor.findChild<QLineEdit *>("wireGuardReservedByte3");
            require(last->text() == "255");
            last->setText("42");
            const QString edited = editor.wireGuardText();
            require(edited != imported.text());
            ProfileEditorDialog reopened(profile, caps, nullptr, accepted, reservedCore, path, false, edited);
            require(reopened.findChild<QLineEdit *>("wireGuardReservedByte3")->text() == "42");
            for (int i = 1; i <= 3; ++i)
                reopened.findChild<QLineEdit *>(QStringLiteral("wireGuardReservedByte%1").arg(i))->clear();
            const auto cleared = WireGuardCore::inspect(reservedCore, reopened.wireGuardText());
            require(cleared.answered() && !cleared.fields().contains("Peer/Reserved"));
        }
        std::fprintf(stdout, "Reserved: real Core document smoke test passed (wg:// and wireguard://).\n");
    }

    // Optional real-Core round trip.
    const QString core = qEnvironmentVariable("BIMERON_WIREGUARD_CORE");
    if (core.isEmpty()) return;
    QJsonArray keyOperations;
    require(WireGuardCore::cliSupported(core, nullptr, &keyOperations));
    if (keyOperations.contains("generate_keypair") && keyOperations.contains("public_key")) {
        const auto pair = WireGuardCore::request(core, {{"version", 1}, {"op", "generate_keypair"}});
        require(pair.clean());
        const auto derived = WireGuardCore::request(core, {{"version", 1}, {"op", "public_key"},
            {"private_key", pair.object.value("private_key")}});
        require(derived.clean() && derived.object.value("public_key") == pair.object.value("public_key"));
        const auto invalid = WireGuardCore::request(core, {{"version", 1}, {"op", "public_key"}, {"private_key", "invalid"}});
        require(invalid.problems.size() == 1 && invalid.problems.first().code == "wireguard_key_invalid");
    }
    if (keyOperations.contains("generate_preshared_key")) {
        const auto psk = WireGuardCore::request(core, {{"version", 1}, {"op", "generate_preshared_key"}});
        require(psk.clean() && !psk.object.value("preshared_key").toString().isEmpty());
    }
    {
        // Record which Core build the round trips ran against (docs/wireguard-profiles.md).
        QProcess version;
        version.start(core, {"version"});
        require(version.waitForStarted(5000) && version.waitForFinished(10000));
        const QString identity = QString::fromUtf8(version.readAllStandardOutput()).simplified().left(200);
        // Development builds may omit the revision; build Core from the documented commit.
        std::fprintf(stdout, "WireGuard round trips use Core: %s\n", qPrintable(identity));
    }
    const auto detected = WireGuardCore::detect(core, key);
    require(detected.answered() && detected.format() == "wireguard");
    const auto inspected = WireGuardCore::inspect(core, key);
    require(inspected.answered() && inspected.fields().value("Peer/Endpoint").toString() == "vpn.example:51820");
    const auto changed = WireGuardCore::edit(core, key, QJsonArray{WireGuardCore::setField("Peer", "PersistentKeepalive", "25")});
    require(changed.answered() && changed.text().contains("PersistentKeepalive = 25") && changed.text().contains("# provider comment\r\n"));
    for (const auto &problem : changed.problems) require(!problem.message.contains(privateKey));
    // The editor against the real bridge: decoded fields, a field edit and a located problem.
    const QString realKey = QString(QChar::ByteOrderMark) + "[Interface]\r\nPrivateKey = yAnz5TF+lXXJte14tji3zlMNq+hd2rYUIgJBgB3fBmk=\r\n"
        "Address = 10.0.0.2/32\r\n\r\n[Peer]\r\nPublicKey = xTIBA5rboUvnH4htodjb6e697QjLERt1NAB4mZqp8Dg=\r\nEndpoint = 203.0.113.1:51820\r\nAllowedIPs = 0.0.0.0/0, ::/0\r\n";
    ProfileEditorDialog editor(profile, caps, nullptr, accepted, core, path, false, realKey);
    require(editor.isWireGuard() && editor.wireGuardText() == realKey && editor.configText() == profile);
    require(editor.findChild<QLineEdit *>("wireGuardPeer_Endpoint")->text() == "203.0.113.1:51820");
    require(editor.findChild<QLabel *>("allowedIpsNote")->text().contains("first three"));
    auto *networkMtu = editor.findChild<QLineEdit *>("wireGuardInterface_MTU");
    auto *networkDns = editor.findChild<QLineEdit *>("wireGuardInterface_DNS");
    require(networkMtu->text().isEmpty() && networkDns->text().isEmpty());
    networkMtu->setText("1380");
    networkDns->setText("192.0.2.53");
    const auto network = WireGuardCore::inspect(core, editor.wireGuardText());
    require(network.clean() && network.fields().value("Interface/MTU").toString() == "1380"
        && network.fields().value("Interface/DNS").toString() == "192.0.2.53");
    networkMtu->clear();
    networkDns->clear();
    require(editor.wireGuardText() == realKey && editor.configText() == profile);
    editor.findChild<QLineEdit *>("wireGuardPeer_PersistentKeepalive")->setText("25");
    const QString realEdited = editor.wireGuardText();
    require(realEdited.startsWith(QChar::ByteOrderMark) && realEdited.contains("PersistentKeepalive = 25\r\n"));
    editor.findChild<QLineEdit *>("wireGuardPeer_Endpoint")->setText("bad");
    auto *realStatus = editor.findChild<QLabel *>("wireGuardStatus");
    QElapsedTimer realWait;
    realWait.start();
    while (realWait.elapsed() < 5000 && !realStatus->text().contains("Endpoint")) QApplication::processEvents(QEventLoop::AllEvents, 50);
    require(realStatus->text().contains("Endpoint") && !realStatus->text().contains("yAnz5TF"));
    const auto linked = WireGuardCore::importUri(core, "wireguard://yAnz5TF%2BlXXJte14tji3zlMNq%2Bhd2rYUIgJBgB3fBmk%3D@203.0.113.1:51820"
        "?publickey=xTIBA5rboUvnH4htodjb6e697QjLERt1NAB4mZqp8Dg%3D&address=10.0.0.2%2F32&allowedips=0.0.0.0%2F0#Linked");
    require(linked.answered() && linked.text().contains("[Peer]") && linked.object.value("name").toString() == "Linked");
    const auto rejected = WireGuardCore::importUri(core, "vpn://not-a-payload");
    require(rejected.answered() && !rejected.object.contains("text") && !rejected.problems.isEmpty());
}
