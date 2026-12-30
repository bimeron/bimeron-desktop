#pragma once
#include <QStandardPaths>
#include "GuardedRestore.h"
#include "GeoSitePicker.h"
#include "TrustedCore.h"
#ifdef Q_OS_WIN
#include "RecoveryProof.h"
#include "RecoveryPair.h"
#endif
#include "ProfileFlag.h"
#include "XraySubscription.h"

#include <QListWidget>
#include <QCheckBox>
#include <QButtonGroup>
#include <QComboBox>
#include <QGroupBox>
#include <QRadioButton>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QPlainTextEdit>
#include <QClipboard>
#include <QMimeData>
#include <QPointer>
#include <QCloseEvent>
#include <QSystemTrayIcon>
#include <QTranslator>
#include <QMenu>
#include <QMessageBox>
#include <QRegularExpression>
#include <QTimeZone>
#include "NativeIKEv2SessionTest.h"

// Compile the application translator itself; never invoke its renamed entry point.
#define main bimeronApplicationEntryForTranslationTest
#include "../src/main.cpp"
#undef main
#include "ProfileEditorDialog.h"
#include "GeoDataSelection.h"
#include "WindowsTheme.h"
#include "WindowPlacement.h"
#include <cstdlib>
#include <QLayout>
#include <QLockFile>
#include <QTabWidget>
#include <QToolButton>
#include <QToolTip>
#include <QPainter>
#include <QHelpEvent>
#include <QTableWidget>
#include <QAction>
#include <QThreadPool>
#include <QScreen>
#include <QProgressBar>
#include <QStyleOptionProgressBar>
#include "GeoDataDialog.h"
#include "GeoDataDownload.h"
#include "GeoDataDownloadFixtures.h"
#include "GeoDataUpdater.h"
#include "WireGuardCore.h"

// Uses only temporary profiles/settings, a private pipe/socket and this test's
// validate subcommand. Never reaches a system endpoint or privileged helper.
struct ConnectionManagementTest {
    static int diagnosticExamples(const QString &path) {
        QFile file(path);
        require(file.open(QIODevice::ReadOnly), "open Core contract examples");
        const auto examples = QJsonDocument::fromJson(file.readAll()).array();
        require(!examples.isEmpty(), "Core contract examples must be a nonempty array");
        MainWindow window;
        window.core_.cancel();
        for (const auto &item : examples) {
            const auto example = item.toObject();
            const auto request = example.value("request").toObject();
            const auto response = example.value("response").toObject();
            const QString command = request.value("command").toString();
            require(!command.isEmpty() && response.value("version") == QJsonValue(1)
                    && !request.value("id").toString().isEmpty() && request.value("id") == response.value("id"),
                    "Core response must match its v1 request");
            window.instance_ = response.value("instance").toString();
            window.helloReady_ = true;
            window.handleReply(command, response);
            require(window.helloReady_ && window.state_ == response.value("status").toObject().value("State").toString(),
                    "Desktop must accept the response status");
            if (command == "events")
                require(window.statusNeeded_, "lost history must schedule resynchronization");
        }
        return 0;
    }

#ifdef Q_OS_WIN
    static void wintunReset() {
        QLocalServer server;
        require(server.listen("bimeron-wintun-reset-" + QUuid::createUuid().toString()), "Wintun reset fixture endpoint");
        MainWindow window;
        for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
        window.core_.setEndpoint(server.serverName());
        window.wintunResetClient_.setEndpoint(server.serverName());
        auto *button = window.findChild<QPushButton *>("settingsWintunReset");
        require(button && button->text() == "Reset TUN adapter" && !button->isEnabled(),
                "settings reset has a plain label and is disabled without Core");
        const QJsonObject hello{{"instance", "fixture"}, {"status", QJsonObject{{"State", "disconnected"}}}};
        window.handleReply("hello", hello);
        require(!button->isEnabled(), "older Core disables reset");
        window.wintunMode_ = "first_connect";
        const auto snapshot = [&](const QString &state, const QString &token = {}) {
            window.finishWintunReset("get_wintun_adapter_status", {{"instance", window.instance_},
                {"wintun_adapter_state", state}, {"wintun_adapter_token", token}});
        };
        const auto receive = [&](const QString &command, const QString &token = {}) {
            require(waitFor([&] { return server.hasPendingConnections(); }), "adapter request opens the control pipe");
            auto *peer = server.nextPendingConnection();
            require(waitFor([&] { return peer->canReadLine(); }), "adapter request reaches Core");
            const auto request = QJsonDocument::fromJson(peer->readLine()).object();
            require(request.value("command") == command && request.value("wintun_adapter_token").toString() == token,
                    "expected adapter command and captured token");
            return std::make_pair(peer, request.value("id"));
        };
        const auto respond = [&](QLocalSocket *peer, const QJsonValue &id, QJsonObject response) {
            response.insert("version", 1);
            response.insert("id", id);
            response.insert("instance", window.instance_);
            response.insert("status", hello.value("status"));
            peer->write(QJsonDocument(response).toJson(QJsonDocument::Compact) + '\n');
            peer->flush();
        };
        const auto cancelWithKeyboard = [&](const QString &title) {
            for (const Qt::Key key : {Qt::Key_Return, Qt::Key_Escape}) {
                QTimer::singleShot(0, &window, [&] {
                    auto *prompt = window.findChild<QMessageBox *>("confirmWintunReset");
                    require(prompt && prompt->windowTitle() == title
                        && prompt->defaultButton() == prompt->button(QMessageBox::Cancel)
                        && prompt->focusWidget() == prompt->defaultButton(), "Cancel is default and focused");
                    QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
                    QApplication::sendEvent(prompt->focusWidget(), &press);
                });
                button->click();
                require(!window.wintunResetPending_ && !server.hasPendingConnections(), "keyboard cancellation sends no reset");
            }
        };
        const auto clickReset = [&](const QString &title, const QString &label) {
            auto *prompt = window.findChild<QMessageBox *>("confirmWintunReset");
            require(prompt && prompt->windowTitle() == title, "reset has the expected confirmation");
            for (auto *action : prompt->buttons()) {
                if (prompt->buttonRole(action) != QMessageBox::DestructiveRole) continue;
                require(action->text() == label, "confirmation has the expected destructive action");
                action->click();
                return;
            }
            require(false, "confirmation has a destructive action");
        };

        const auto [initialPeer, initialId] = receive("status");
        respond(initialPeer, initialId, {});
        require(waitFor([&] { return !window.statusNeeded_; }), "initial Core status is synchronized");
        window.capabilities_.insert("wintun_adapter_reset", 1);

        for (const QString &state : {QString("absent"), QString("busy"), QString("idle")}) {
            snapshot(state);
            require(!button->isEnabled(), "reset needs an actionable state with a token");
        }
        snapshot("idle", "idle-token");
        require(button->isEnabled() && window.wintunResetStatus_->text() == "TUN adapter idle", "idle adapter can be reset");
        cancelWithKeyboard("Reset TUN adapter?");
        QTimer::singleShot(0, &window, [&] { clickReset("Reset TUN adapter?", "Reset"); });
        button->click();
        const auto [idlePeer, idleId] = receive("reset_wintun_adapter", "idle-token");
        require(!button->isEnabled() && window.wintunResetStatus_->text() == "Resetting TUN adapter…",
                "pending reset prevents a second request and replaces the idle status");
        window.statusNeeded_ = true;
        window.poll();
        const auto [statusPeer, statusId] = receive("status");
        respond(statusPeer, statusId, {});
        respond(idlePeer, idleId, {});
        require(waitFor([&] { return !window.wintunResetPending_; }), "idle reset completes");
        require(!button->isEnabled() && window.wintunResetStatus_->text() == "Checking TUN adapter state…",
                "successful reset waits for a fresh adapter state");
        window.pollWintunReset(window.pollClock_.elapsed());
        const auto [getPeer, getId] = receive("get_wintun_adapter_status");
        respond(getPeer, getId, {{"wintun_adapter_state", "absent"}});
        require(waitFor([&] { return window.wintunAdapterState_ == "absent"; })
            && window.wintunResetStatus_->text() == "TUN adapter absent", "success leaves only the current state");
        // The button uses a two-minute deadline. Exercise the same client and pending UI
        // with a short deadline so the fixture can actually withhold the reply.
        snapshot("idle", "timeout-token");
        window.wintunResetPending_ = true;
        window.renderWintunReset();
        bool timedOut = false;
        int resetReplies = 0;
        QObject observer;
        QObject::connect(&window.wintunResetClient_, &CoreClient::failed, &observer,
            [&](const QString &command, CoreClient::Failure reason, const QString &) {
                timedOut = command == "reset_wintun_adapter" && reason == CoreClient::Failure::Timeout;
            });
        QObject::connect(&window.wintunResetClient_, &CoreClient::replied, &observer,
            [&](const QString &command, const QJsonObject &) {
                if (command == "reset_wintun_adapter") ++resetReplies;
            });
        require(window.wintunResetClient_.request("reset_wintun_adapter",
            {{"wintun_adapter_token", "timeout-token"}}, 500), "start short reset request");
        const auto silent = receive("reset_wintun_adapter", "timeout-token");
        require(silent.first->state() == QLocalSocket::ConnectedState && !button->isEnabled(),
                "accepted reset blocks another operation while awaiting its reply");
        require(waitFor([&] { return timedOut; }) && !window.wintunResetPending_ && !button->isEnabled()
            && window.wintunResetStatus_->text() == "Could not confirm the TUN adapter reset.",
            "unanswered reset reports uncertainty and blocks reuse of the old token");
        window.pollWintunReset(window.pollClock_.elapsed());
        const auto [pollPeer, pollId] = receive("get_wintun_adapter_status");
        respond(pollPeer, pollId, {{"wintun_adapter_state", "idle"}, {"wintun_adapter_token", "fresh-token"}});
        require(waitFor([&] { return button->isEnabled(); }) && resetReplies == 0
            && window.wintunAdapterState_ == "idle", "fresh idle status enables reset without acknowledging the old request");
        auto *statusLine = window.wintunResetStatus_;
        qInfo() << "After timeout and fresh idle poll:" << statusLine->text()
                << statusLine->toolTip() << statusLine->accessibleName();
        QTimer::singleShot(0, &window, [&] { clickReset("Reset TUN adapter?", "Reset"); });
        button->click();
        const auto [freshPeer, freshId] = receive("reset_wintun_adapter", "fresh-token");
        require(freshId != silent.second && !button->isEnabled(), "fresh token starts a distinct pending operation");
        respond(freshPeer, freshId, {});
        require(waitFor([&] { return resetReplies == 1; }) && !window.wintunResetPending_,
                "only the new operation receives a reset reply");

        snapshot("active", "original");
        require(button->isEnabled() && window.wintunResetStatus_->text() == "TUN adapter active",
                "refresh enables reset for an active adapter");
        cancelWithKeyboard("Disconnect VPN and reset the adapter?");

        QTimer::singleShot(0, &window, [&] {
            snapshot("active", "new-session");
            clickReset("Disconnect VPN and reset the adapter?", "Disconnect and reset");
        });
        button->click();
        require(!server.hasPendingConnections() && !window.wintunResetPending_ && !button->isEnabled()
            && window.wintunResetFeedback_.contains("adapter changed") && window.wintunMode_ == "first_connect",
            "a changed token during confirmation sends no reset and preserves the selected mode");
        snapshot("busy");
        require(window.wintunResetStatus_->text() == "The TUN adapter changed. Check its state before trying again.",
                "the reset error replaces the state and stays visible after a refresh");

        JsonTranslator translator;
        require(translator.load(":/translations/ru.json") && QApplication::installTranslator(&translator),
                "load Russian reset dialog labels");
        require(MainWindow::tr("Reset TUN adapter") == QStringLiteral("Сбросить TUN-адаптер"),
                "Russian reset button label has no ellipsis");
        const QString narrowError = QStringLiteral("Тестовая ошибка: проверьте состояние TUN-адаптера перед повторной попыткой.");
        window.wintunResetFeedback_ = narrowError;
        window.renderWintunReset();
        auto *line = window.wintunResetStatus_;
        line->resize(80, line->sizeHint().height());
        require(!line->wordWrap() && line->minimumSizeHint().width() == 0
            && line->sizeHint().height() == line->fontMetrics().height()
            && line->fontMetrics().horizontalAdvance(line->text()) > line->width()
            && line->toolTip() == narrowError && line->accessibleName() == narrowError,
            "narrow Russian status stays one line with full tooltip and accessible text");
        const auto checkRussianLayout = [&](const QString &title, const QString &actionText) {
            QTimer::singleShot(0, &window, [&] {
                auto *prompt = window.findChild<QMessageBox *>("confirmWintunReset");
                require(prompt && prompt->isVisible() && prompt->windowTitle() == title, "Russian reset title is visible");
                const auto metrics = prompt->fontMetrics();
                require(metrics.horizontalAdvance(title) + 4 * metrics.height() <= prompt->frameGeometry().width(),
                        "Russian reset title leaves room for the window controls");
                const QString body = QStringLiteral("При следующем подключении Bimeron создаст новый адаптер.");
                auto *label = prompt->findChild<QLabel *>("qt_msgbox_label");
                require(label && label->isVisible() && label->text() == body
                    && label->height() >= (label->wordWrap() ? label->heightForWidth(label->width()) : label->sizeHint().height())
                    && (label->wordWrap() || label->width() >= label->sizeHint().width()), "Russian confirmation body fits");
                auto *cancel = prompt->button(QMessageBox::Cancel);
                require(cancel->text() == QStringLiteral("Отмена") && prompt->defaultButton() == cancel
                    && prompt->focusWidget() == cancel, "Russian Cancel is default and focused");
                bool actionFound = false;
                for (auto *action : prompt->buttons()) {
                    require(action->isVisible() && action->width() >= action->sizeHint().width()
                        && action->height() >= action->sizeHint().height(), "Russian confirmation buttons fit");
                    actionFound |= prompt->buttonRole(action) == QMessageBox::DestructiveRole && action->text() == actionText;
                }
                require(prompt->buttons().size() == 2 && actionFound, "both Russian confirmation actions are visible");
                cancel->click();
            });
            button->click();
        };
        snapshot("idle", "idle-token");
        checkRussianLayout(QStringLiteral("Сбросить TUN-адаптер?"), QStringLiteral("Сбросить"));
        snapshot("active", "new-session");
        checkRussianLayout(QStringLiteral("Отключить VPN и сбросить адаптер?"), QStringLiteral("Отключить и сбросить"));
        QApplication::removeTranslator(&translator);
        window.invalidateConnection();
        window.handleReply("hello", hello);
        require(!button->isEnabled(), "reconnect to an older Core clears the reset token");
    }

    static void wintunModeSelector() {
        QLocalServer server;
        require(server.listen("bimeron-wintun-" + QUuid::createUuid().toString()), "Wintun fixture endpoint");
        MainWindow window;
        for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
        window.core_.setEndpoint(server.serverName());
        window.autoConnectAttempted_ = true;
        auto *group = window.findChild<QGroupBox *>("settingsWintunMode");
        require(group && group->title() == "TUN adapter creation", "Wintun modes have a named group");
        auto *buttons = window.wintunModeButtons_;
        auto *startup = group->findChild<QRadioButton *>("precreate");
        auto *first = group->findChild<QRadioButton *>("first_connect");
        auto *every = group->findChild<QRadioButton *>("per_connect");
        require(buttons->exclusive() && buttons->buttons().size() == 3 && startup && first && every,
                "Wintun radio modes are mutually exclusive");
        const auto disabled = [&] { return !startup->isEnabled() && !first->isEnabled() && !every->isEnabled(); };
        require(disabled() && !buttons->checkedButton(),
                "unavailable Core leaves modes disabled and unselected");

        QJsonObject hello{{"instance", "fixture"}, {"status", QJsonObject{
            {"State", "connected"}, {"Session", QJsonObject{
                {"id", "session"}, {"profile_id", "profile"}, {"mode", "vpn"}, {"active", true}}}}}};
        window.handleReply("hello", hello);
        require(disabled() && every->isChecked(),
                "legacy Core displays its effective lifetime");

        const auto receive = [&](const QString &command, const QString &mode = {}) {
            require(waitFor([&] { return server.hasPendingConnections(); }), "Wintun request opens the control pipe");
            auto *peer = server.nextPendingConnection();
            require(waitFor([&] { return peer->canReadLine(); }), "Wintun request reaches Core");
            const auto request = QJsonDocument::fromJson(peer->readLine()).object();
            require(request.value("command") == command && request.value("wintun_adapter_mode").toString() == mode,
                    "Wintun request sends the agreed command and mode");
            return std::make_pair(peer, request.value("id"));
        };
        const auto respond = [&](QLocalSocket *peer, const QJsonValue &id, QJsonObject response) {
            response.insert("version", 1);
            response.insert("id", id);
            response.insert("instance", hello.value("instance"));
            response.insert("status", hello.value("status"));
            peer->write(QJsonDocument(response).toJson(QJsonDocument::Compact) + '\n');
            peer->flush();
        };
        const auto key = [](QWidget *widget, Qt::Key code, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
            QKeyEvent press(QEvent::KeyPress, code, modifiers);
            QKeyEvent release(QEvent::KeyRelease, code, modifiers);
            QApplication::sendEvent(widget, &press);
            QApplication::sendEvent(widget, &release);
        };
        hello.insert("capabilities", QJsonObject{{"wintun_adapter_modes", 1}});
        window.handleReply("hello", hello);
        require(disabled() && !buttons->checkedButton(), "compatible Core must supply its saved mode");
        window.poll();
        const auto [getPeer, getId] = receive("get_wintun_adapter_mode");
        window.statusNeeded_ = false;
        window.nextStatus_ = window.nextEvents_ = window.nextStats_ = window.pollClock_.elapsed() + 10000;
        respond(getPeer, getId, {{"wintun_adapter_mode", "precreate"}});
        require(waitFor([&] { return startup->isEnabled(); }) && startup->isChecked()
            && startup->text() == "At service startup", "compatible Core supplies the default mode and label");
        JsonTranslator translator;
        require(translator.load(":/translations/ru.json")
            && translator.translate("MainWindow", "At service startup", nullptr, -1) == QStringLiteral("При запуске службы")
            && translator.translate("MainWindow", "TUN adapter creation", nullptr, -1) == QStringLiteral("Создание TUN-адаптера")
            && !translator.translate("MainWindow", first->accessibleDescription().toUtf8().constData(), nullptr, -1).isEmpty(),
            "Wintun group, mode and hints have Russian labels");

        window.pages_->setCurrentIndex(1);
        window.show();
        QApplication::setActiveWindow(&window);
        startup->setFocus(Qt::TabFocusReason);
        require(startup->hasFocus(), "selected Wintun radio can take focus");
        key(startup, Qt::Key_Tab);
        auto *next = window.focusWidget();
        require(next && !group->isAncestorOf(next), "Tab leaves the Wintun radio group");
        key(next, Qt::Key_Backtab, Qt::ShiftModifier);
        require(window.focusWidget() == startup, "Shift+Tab returns to the selected Wintun radio");
        key(startup, Qt::Key_Down);
        require(window.focusWidget() == first && first->isChecked(), "arrow key focuses and selects the next mode");
        const auto [setPeer, setId] = receive("set_wintun_adapter_mode", "first_connect");
        every->click();
        require(first->isChecked(), "pending save keeps the first choice");
        respond(setPeer, setId, {{"wintun_adapter_mode", "first_connect"}});
        require(waitFor([&] { return window.pendingWintunMode_.isEmpty(); }) && first->isChecked()
            && window.state_ == "connected" && window.sessionId_ == "session", "save preserves active session");

        every->setFocus();
        key(every, Qt::Key_Space);
        require(every->isChecked(), "Space selects the focused mode");
        const auto [rejectPeer, rejectId] = receive("set_wintun_adapter_mode", "per_connect");
        respond(rejectPeer, rejectId, {{"error", "owner_denied"}});
        const auto [refreshPeer, refreshId] = receive("get_wintun_adapter_mode");
        respond(refreshPeer, refreshId, {{"wintun_adapter_mode", "first_connect"}});
        require(waitFor([&] { return first->isEnabled(); }) && first->isChecked()
            && window.wintunModeSaveFailed_, "rejected save reports failure and restores the confirmed mode");

        every->click();
        const auto [lostPeer, lostId] = receive("set_wintun_adapter_mode", "per_connect");
        lostPeer->abort();
        require(waitFor([&] { return !window.helloReady_; }, 6500) && disabled() && !buttons->checkedButton()
            && window.wintunModeSaveFailed_, "lost reply makes save and current mode unconfirmed");
        window.retryAt_ = 0;
        window.poll();
        const auto [helloPeer, helloId] = receive("hello");
        respond(helloPeer, helloId, hello);
        require(waitFor([&] { return window.helloReady_; }), "Wintun fixture reconnects");
        window.poll();
        const auto [resolvePeer, resolveId] = receive("get_wintun_adapter_mode");
        respond(resolvePeer, resolveId, {{"wintun_adapter_mode", "per_connect"}});
        require(waitFor([&] { return every->isEnabled(); }) && every->isChecked(),
                "fresh read finds the mode saved before a lost reply");
    }
#endif

    static void endpointPingLayout() {
        const QString pingPreview = qEnvironmentVariable("BIMERON_ENDPOINT_PING_PREVIEW");
        if (!pingPreview.isEmpty()) {
            const QString theme = qEnvironmentVariable("BIMERON_ENDPOINT_PING_PREVIEW_THEME", "light");
            QSettings().setValue("app/theme", theme);
            applyThemePalette(*static_cast<QApplication *>(QCoreApplication::instance()), theme);
        }
        JsonTranslator translator;
        require(translator.load(":/translations/ru.json"), "load Russian ping labels");
        QCoreApplication::installTranslator(&translator);
        QLocalServer server;
        require(server.listen("bimeron-endpoint-ping-" + QUuid::createUuid().toString()), "ping fixture endpoint");
        MainWindow window;
        for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
        window.core_.setEndpoint(server.serverName());
        QJsonObject hello{{"instance", "fixture"}, {"status", QJsonObject{
            {"State", "connected"}, {"Attempt", 1}, {"Session", QJsonObject{
                {"id", "session"}, {"profile_id", "profile"}, {"mode", "vpn"}, {"active", true}}}}}};
        window.show();
        QApplication::processEvents();
        require(window.endpointPingRefresh_->isHidden() && !window.endpointPingTimer_->isActive(),
                "disconnected profile does not reserve a ping row");
        window.handleReply("hello", hello);
        require(window.endpointPingRefresh_->isHidden() && !window.endpointPingTimer_->isActive(),
                "hello alone does not confirm a connected profile");
        window.handleReply("status", hello);
        window.nextStatus_ = window.nextEvents_ = window.nextStats_ = window.pollClock_.elapsed() + 10000;
        window.show();
        QApplication::processEvents();
        auto *refresh = window.endpointPingRefresh_;
        auto *timer = window.endpointPingTimer_;
        require(refresh->isHidden() && !timer->isActive(),
                "older Core does not offer endpoint ping");
#ifdef Q_OS_WIN
        auto *diagnostics = window.findChild<QPushButton *>("openDiagnostics");
        hello.insert("diagnostics", QJsonObject{{"version", 1}, {"actions", QJsonArray{"ping"}}});
        window.handleReply("hello", hello);
        window.statusNeeded_ = false;
        diagnostics->click();
        window.diagnosticTabs_->setCurrentIndex(0);
        require(window.diagnosticPing_->isVisible() && window.diagnosticPing_->isEnabled(),
                "legacy TCP ping remains available in Diagnostics on older Core");
        window.diagnosticPing_->click();
        require(waitFor([&] { return server.hasPendingConnections(); }), "diagnostic ping opens the control pipe");
        auto *socket = server.nextPendingConnection();
        require(waitFor([&] { return socket->canReadLine(); }), "diagnostic ping sends a request");
        const auto request = QJsonDocument::fromJson(socket->readLine()).object();
        require(request.value("command") == "diagnostic_ping" && request.value("instance") == "fixture"
            && request.value("session") == "session" && request.value("attempt") == 1,
                "legacy TCP ping retains its command and arguments");
        window.core_.cancel();
        window.diagnosticDialog_->close();
#endif
        QLocalServer pingServer;
        require(pingServer.listen("bimeron-icmp-" + QUuid::createUuid().toString()), "ICMP fixture endpoint");
        window.endpointPingClient_.setEndpoint(pingServer.serverName());
        hello.insert("endpoint_ping_version", 1);
        window.handleReply("hello", hello);
        window.handleReply("status", hello);
        QApplication::processEvents();
        const int refreshWidth = refresh->width();
        const auto *connectionControl = window.connectButton_->parentWidget();
        require(refresh->isVisible() && refresh->parentWidget() == connectionControl->parentWidget()
                && refresh->geometry().right() < connectionControl->geometry().left()
                && refresh->parentWidget()->layout()->indexOf(refresh) + 1
                    == refresh->parentWidget()->layout()->indexOf(connectionControl),
                "ping is immediately before the connection control in the Profiles footer");
        require(refresh->icon().isNull() && refresh->toolTip() == QStringLiteral("Измерить пинг")
                && refresh->accessibleName() == refresh->toolTip(), "ping paints its own icon and retains its accessible action label");
        require(refresh->text() == QStringLiteral("Пинг —") && timer->interval() == 30000 && timer->isActive(),
                "connected VPN immediately starts ping and the 30-second timer");
        const auto takePing = [&](const QString &session, int attempt) {
            require(!refresh->isEnabled() && refresh->width() == refreshWidth,
                    "pending ping disables refresh and keeps its width");
            require(waitFor([&] { return pingServer.hasPendingConnections(); }), "endpoint ping connects to Core");
            auto *peer = pingServer.nextPendingConnection();
            require(waitFor([&] { return peer->canReadLine(); }), "endpoint ping sends a request");
            const auto request = QJsonDocument::fromJson(peer->readLine()).object();
            require(request.value("command") == "endpoint_ping" && request.value("instance") == "fixture"
                && request.value("session") == session && request.value("attempt") == attempt
                && request.size() == 6, "endpoint ping sends only the v1 generation arguments");
            return std::make_pair(peer, request.value("id"));
        };
        const auto replyPing = [&](QLocalSocket *peer, const QJsonValue &id, QJsonObject result, bool stale = false) {
            QJsonObject reply{{"version", 1}, {"id", id}, {"instance", "fixture"}, {"status", hello.value("status")}};
            if (stale) reply.insert("error", "stale_binding");
            else reply.insert("endpoint_ping", result);
            peer->write(QJsonDocument(reply).toJson(QJsonDocument::Compact) + '\n');
            peer->flush();
        };
        QJsonObject result{{"instance", "fixture"}, {"session", "session"}, {"attempt", 1}};
        const auto checkResult = [&](const QString &outcome, QJsonValue elapsed, const QString &expected) {
            const auto [peer, id] = takePing("session", 1);
            window.syncEndpointPing();
            refresh->click();
            QMetaObject::invokeMethod(timer, "timeout");
            require(!pingServer.hasPendingConnections(), "pending ping suppresses duplicate probes");
            result.insert("outcome", outcome);
            if (elapsed.isNull()) result.remove("elapsed_us");
            else result.insert("elapsed_us", elapsed);
            replyPing(peer, id, result);
            require(waitFor([&] { return refresh->isEnabled(); }), "endpoint ping completes and restores refresh");
            require(refresh->text() == expected && refresh->width() == refreshWidth,
                    "endpoint ping renders the localized result at a stable width");
        };
        checkResult("measured", 42400, QStringLiteral("42 мс"));

        require(waitFor([&] { return timer->remainingTime() < 29500; }), "manual refresh starts after the timer has counted down");
        refresh->click();
        require(timer->remainingTime() >= 29750 && refresh->text() == QStringLiteral("42 мс"),
                "manual refresh restarts the interval and retains the last result while pending");
        checkResult("measured", 0, QStringLiteral("0,01 мс"));
        if (!pingPreview.isEmpty()) {
            require(refresh->grab().save(pingPreview + ".png"), "capture the sub-millisecond ping button");
            refresh->setEnabled(false);
            require(refresh->grab().save(pingPreview + "-disabled.png"), "capture disabled ping appearance");
            refresh->setEnabled(true);
        }
        const std::pair<int, QString> roundingCases[] = {
            {4, QStringLiteral("0,01 мс")},
            {5, QStringLiteral("0,01 мс")},
            {502, QStringLiteral("0,5 мс")},
            {503, QStringLiteral("0,5 мс")},
            {513, QStringLiteral("0,51 мс")},
            {994, QStringLiteral("0,99 мс")},
            {995, QStringLiteral("1 мс")},
            {999, QStringLiteral("1 мс")},
            {1000, QStringLiteral("1 мс")},
            {1490, QStringLiteral("1 мс")},
            {1500, QStringLiteral("2 мс")},
        };
        for (const auto &[elapsed, expected] : roundingCases) {
            refresh->click();
            checkResult("measured", elapsed, expected);
        }
        QMetaObject::invokeMethod(timer, "timeout");
        checkResult("timeout", QJsonValue(), QStringLiteral("Пинг —"));
        QMetaObject::invokeMethod(timer, "timeout");
        checkResult("unavailable", QJsonValue(), QStringLiteral("Пинг —"));
        refresh->click();
        checkResult("measured", 0.5, QStringLiteral("Пинг —"));
        result.insert("attempt", 0);
        refresh->click();
        checkResult("measured", 12000, QStringLiteral("Пинг —"));
        refresh->click();
        const auto [peer, id] = takePing("session", 1);
        replyPing(peer, id, {}, true);
        require(waitFor([&] { return refresh->isEnabled(); }) && refresh->text() == QStringLiteral("Пинг —"),
                "stale_binding completes the probe without displaying a measurement");

        refresh->click();
        const auto [retiredPeer, retiredId] = takePing("session", 1);
        const QJsonObject retiredReply{
            {"version", 1}, {"id", retiredId}, {"instance", "fixture"}, {"status", hello.value("status")},
            {"endpoint_ping", QJsonObject{{"instance", "fixture"}, {"session", "session"}, {"attempt", 1},
                                          {"outcome", "measured"}, {"elapsed_us", 42000}}}};
        auto status = hello.value("status").toObject();
        auto session = status.value("Session").toObject();
        session.insert("id", "next-session");
        session.insert("profile_id", "next-profile");
        status.insert("Session", session);
        status.insert("Attempt", 2);
        hello.insert("status", status);
        window.handleReply("status", hello);
        require(refresh->text() == QStringLiteral("Пинг —"),
                "switching sessions clears the old result and starts a new probe");
        const auto [newPeer, newId] = takePing("next-session", 2);
        result = {{"instance", "fixture"}, {"session", "next-session"}, {"attempt", 2},
                  {"outcome", "measured"}, {"elapsed_us", 17000}};
        replyPing(newPeer, newId, result);
        require(waitFor([&] { return refresh->isEnabled(); }) && refresh->text() == QStringLiteral("17 мс"),
                "the new generation accepts its own result");
        replyPing(retiredPeer, retiredId, {}, true);
        QApplication::processEvents();
        require(refresh->isEnabled() && refresh->text() == QStringLiteral("17 мс"),
                "late stale_binding from the retired connection preserves the new result");
        window.finishEndpointPing(retiredReply);
        require(refresh->isEnabled() && refresh->text() == QStringLiteral("17 мс"),
                "direct retired measurement preserves the current result and refresh action");
        refresh->click();
        const auto [pendingPeer, pendingId] = takePing("next-session", 2);
        window.finishEndpointPing(retiredReply);
        require(window.endpointPingClient_.busy() && !refresh->isEnabled()
                && refresh->text() == QStringLiteral("17 мс"),
                "direct retired measurement leaves the current probe pending");
        replyPing(pendingPeer, pendingId, {}, true);
        require(waitFor([&] { return refresh->isEnabled(); }) && refresh->text() == QStringLiteral("Пинг —"),
                "the current failure completes the pending probe and clears the result");
        session.insert("mode", "proxy");
        status.insert("Session", session);
        hello.insert("status", status);
        window.handleReply("status", hello);
        require(refresh->isHidden() && !timer->isActive(), "proxy sessions do not probe the VPN endpoint");
        session.insert("mode", "vpn");
        status.insert("Session", session);
        hello.insert("status", status);
        window.handleReply("status", hello);
        takePing("next-session", 2);
        hello["status"] = QJsonObject{{"State", "disconnected"}};
        window.handleReply("status", hello);
        require(refresh->isHidden() && !timer->isActive() && !window.endpointPingClient_.busy()
                && window.endpointPingResult_.isEmpty(), "disconnect hides ping and cancels pending and scheduled probes");
        QCoreApplication::removeTranslator(&translator);
    }

    static void diagnosticContract() {
        const auto load = [](const QString &name, const QByteArray &digest) {
            QFile file(QFileInfo(QString::fromUtf8(__FILE__)).dir().filePath("fixtures/" + name));
            require(file.open(QIODevice::ReadOnly), "open shared diagnostic fixture");
            const auto data = file.readAll();
            require(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex() == digest,
                    "shared diagnostic fixture hash");
            return QJsonDocument::fromJson(data).array();
        };
        const auto base = load("windows-vpn-diagnostics-v1.json", "bba75ed32bd083bce312cee20795d8266a7608d1fa5aefbd597af0d0c1cea7c6");
        const auto detail = load("windows-vpn-diagnostics-details-v1.json", "d6c4cf95b02a13ebeff0c1beafa5171892f19055e6d1c20d486b06fb2ad99c89");
        require(base.size() == 21 && detail.size() == 9, "complete shared diagnostic examples");
        VpnDiagnostics pages;
        for (const auto &set : {base, detail}) {
            for (const auto &item : set) {
                const auto example = item.toObject();
                const auto request = example.value("request").toObject();
                const auto response = example.value("response").toObject();
                const auto name = example.value("name").toString();
                require(request.value("id") == response.value("id") && !request.value("command").toString().isEmpty(),
                        "match each fixture to its request");
                VpnDiagnostics model;
                model.binding = VpnDiagnostics::generation(response.value("instance").toString(), response.value("status").toObject());
                const auto job = response.value("diagnostic").toObject();
                if (!job.isEmpty() && model.matches(job)) {
                    require(model.acceptJob(job) && !model.acceptJob(job), "accept only the first copy of a job revision");
                    auto stale = job;
                    stale.insert("attempt", -1);
                    require(!model.acceptJob(stale), "ignore stale generation");
                }
                if (response.contains("ping")) require(model.acceptPing(response.value("ping").toObject()), "accept typed ping");
                if (response.contains("report")) require(pages.acceptPage(response.value("report").toObject()), "accept bound report page");
                if (name == "report_page_1") require(pages.report.isEmpty() && !pages.reportCursor.isEmpty(), "first page is incomplete");
                if (name == "report_page_2") require(pages.report.contains("series_started") && pages.report.contains("series_partial"),
                                                      "publish one complete report");
                if (name == "late_sample") require(response.value("error").toString() == "slot_expired", "late sample remains late");
                if (name == "expired_report_cursor") require(response.value("error").toString() == "stale_cursor", "stale cursor is explicit");
            }
        }
        QFile catalogue(":/diagnostics/windows-vpn-dns-catalogue-v1.json");
        VpnDiagnostics warning;
        warning.binding = {{"instance", "core"}, {"session", "vpn"}, {"attempt", 2}};
        warning.report = "previous report";
        auto fact = warning.binding;
        fact.insert("code", "bind_10055_confirmed");
        fact.insert("observed_at", "2026-12-01T00:00:00Z");
        warning.acceptWarning(fact);
        require(warning.bindWarning && !warning.active() && warning.report == "previous report", "warning is separate from the job and report");
        fact.insert("attempt", 1);
        warning.acceptWarning(fact);
        require(!warning.bindWarning, "previous generation cannot raise a warning");
        require(catalogue.open(QIODevice::ReadOnly), "open embedded DNS catalogue");
        const auto data = catalogue.readAll();
        require(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex()
                    == "83dca40e2837bf5494ec438feb66ceb1502dd8c96212d535832fa0e5a363f116", "DNS catalogue revision");
    }

    static void internetReachability() {
        JsonTranslator translator;
        require(translator.load(":/translations/ru.json"), "Russian application catalogue");
        for (bool russian : {false, true}) {
            if (russian) QApplication::installTranslator(&translator);
            MainWindow window;
            for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
            window.resize(720, 600);
            window.show();
            window.autoConnectAttempted_ = true;
            auto *warning = window.internetWarningLabel_;
            auto *portal = window.networkHintLabel_;
            require(warning->isHidden(), "no warning before first status");
            QJsonObject status{{"State", "connected"}, {"NetworkHint", "captive_portal"},
                {"Session", QJsonObject{{"mode", "vpn"}, {"active", true}}}};
            window.handleStatus(status);
            const auto title = window.connectionLabel_->text();
            const auto button = window.connectButton_->text();
            for (const auto &value : QStringList{"confirmed", "disabled", "unknown", "unconfirmed"}) {
                status.insert("InternetReachability", value);
                window.handleStatus(status);
                require(warning->isHidden() == (value != "unconfirmed"), "warning follows Core status");
            }
            window.centralWidget()->layout()->activate();
            QApplication::processEvents();
            require(warning->isVisible() && portal->isVisible() && window.width() == 720
                    && !warning->geometry().intersects(portal->geometry())
                    && warning->height() >= warning->heightForWidth(warning->width())
                    && portal->height() >= portal->heightForWidth(portal->width()), "both messages fit narrow window");
            require(warning->text() == (russian ? QString::fromUtf8(u8"Доступ в интернет не подтверждён")
                                                : QStringLiteral("Internet access is unconfirmed")),
                    "localized reachability message");
            require(window.connectionLabel_->text() == title && window.connectButton_->text() == button,
                    "warning preserves connection controls");
            status.remove("InternetReachability");
            window.handleStatus(status);
            require(warning->isHidden() && portal->isVisible(), "old Core clears only reachability warning");
            status.insert("InternetReachability", "unconfirmed");
            for (const auto &state : QStringList{"disconnected", "connecting", "reconnecting", "failed", "stopping"}) {
                status.insert("State", state);
                window.handleStatus(status);
                require(warning->isHidden(), "only connected VPN can warn");
            }
            status.insert("State", "connected");
            status.insert("Session", QJsonObject{{"mode", "proxy"}, {"active", true}});
            window.handleStatus(status);
            require(warning->isHidden(), "proxy does not show VPN warning");
            status.insert("Session", QJsonObject{{"mode", "vpn"}, {"active", true}});
            window.handleStatus(status);
            status.insert("InternetReachability", "confirmed");
            window.handleStatus(status);
            require(warning->isHidden() && portal->isVisible(), "confirmation preserves portal guidance");
            status.insert("InternetReachability", "unconfirmed");
            window.handleStatus(status);
            QLocalServer server;
            require(server.listen("bimeron-reachability-" + QUuid::createUuid().toString()), "local fixture");
            window.core_.setEndpoint(server.serverName());
            require(window.core_.request("status"), "old status requested");
            require(waitFor([&] { return server.hasPendingConnections(); }), "fixture accepts request");
            auto *peer = server.nextPendingConnection();
            require(waitFor([&] { return peer->canReadLine(); }), "fixture reads request");
            const auto id = QJsonDocument::fromJson(peer->readLine()).object().value("id");
            const QJsonObject stale{{"version", 1}, {"instance", "old"}, {"id", id}, {"status", status}};
            peer->write(QJsonDocument(stale).toJson(QJsonDocument::Compact) + '\n');
            peer->flush();
            int replies = 0;
            QObject::connect(&window.core_, &CoreClient::replied, &window, [&] { ++replies; });
            window.invalidateConnection();
            require(warning->isHidden(), "connection reset clears warning immediately");
            QApplication::processEvents();
            require(!replies && warning->isHidden(), "pending reply from old request discarded");
            if (russian) QApplication::removeTranslator(&translator);
        }
    }

    static void captivePortalHint() {
        const QVariant previousNotifications = QSettings().value("app/notifications");
        QSettings().setValue("app/notifications", false);
        MainWindow window;
        window.core_.cancel();
        window.helloReady_ = true;
        window.startupPreparationPending_ = false;
        window.autoConnectAttempted_ = true;
        const auto reply = [&](const QString &command, const QJsonObject &status, const QJsonArray &events = {}) {
            const QJsonDocument response(QJsonObject{
                {"version", 1}, {"id", "fixture"}, {"instance", "fixture"}, {"status", status}, {"events", events}});
            window.handleReply(command, QJsonDocument::fromJson(response.toJson(QJsonDocument::Compact)).object());
        };

        require(window.networkHintLabel_->isHidden(), "portal guidance starts hidden");
        const QVariant previousLanguage = QSettings().value("app/language");
        QSettings().setValue("app/language", "en");
        reply("status", {{"State", "failed"}, {"LastError", "dns_restore_unconfirmed"}, {"NetworkHint", "captive_portal"}});
        require(!window.networkHintLabel_->isHidden()
                && window.networkHintLabel_->text().contains("Wi-Fi")
                && window.networkHintLabel_->text().contains("DNS settings before reconnecting"),
                "DNS recovery guidance and captive portal guidance are both visible");
#ifdef Q_OS_WIN
        {
            MainWindow pending;
            pending.core_.cancel();
            for (auto *timer : pending.findChildren<QTimer *>()) timer->stop();
            pending.handleStatus({{"State", "failed"}, {"LastError", "dns_journal_pending_run_recover"},
                                  {"LastErrorPermanent", true}});
            require(pending.networkHintLabel_->text().contains("Run network recovery")
                && !pending.networkHintLabel_->text().contains("DNS settings before reconnecting")
                && pending.reconnect_.recoveryRequired && pending.cleanupBlocked_,
                "a confirmed journal offers ordinary recovery without reporting unconfirmed DNS");
            pending.helloReady_ = false;
            pending.serviceObservation_ = MainWindow::ServiceObservation::Stopped;
            require(pending.stoppedRepairAllowed(), "standalone stopped-service DNS recovery remains available");
            pending.residualIdentityRequired_ = true;
            require(!pending.stoppedRepairAllowed(), "a known live protection identity cannot fall back to v1");
        }
#endif
        if (previousLanguage.isValid()) QSettings().setValue("app/language", previousLanguage);
        else QSettings().remove("app/language");
        reply("status", {{"State", "disconnected"}});
        require(window.networkHintLabel_->isHidden(), "a fresh status clears DNS recovery guidance");
        for (const auto &state : QStringList{"disconnected", "connecting", "reconnecting", "failed", "stopping", "connected"}) {
            reply("status", {{"State", state}});
            const QString title = window.connectionLabel_->text();
            const QString button = window.connectButton_->text();
            const bool enabled = window.connectButton_->isEnabled();
            reply("status", {{"State", state}, {"NetworkHint", "captive_portal"}});
            require(window.state_ == state && window.connectionLabel_->text() == title
                    && window.connectButton_->text() == button && window.connectButton_->isEnabled() == enabled,
                    "portal guidance preserves existing connection state and controls");
            require(!window.networkHintLabel_->isHidden(), "recognized portal value shows guidance");
            require(window.networkHintLabel_->text() ==
                    "Disconnect the VPN, sign in to Wi-Fi in your browser, then connect the VPN again.",
                    "portal guidance describes manual recovery");
            reply("events", {{"State", state}});
            require(window.networkHintLabel_->isHidden(), "a subsequent status without the field clears guidance");
        }

        for (const auto &hint : {QJsonValue(QString("future_hint")), QJsonValue(true), QJsonValue(QJsonValue::Null)}) {
            reply("events", {{"State", "reconnecting"}, {"NetworkHint", "captive_portal"}});
            require(!window.networkHintLabel_->isHidden(), "embedded status can show portal guidance");
            reply("status", {{"State", "reconnecting"}, {"NetworkHint", hint}});
            require(window.networkHintLabel_->isHidden() && window.helloReady_,
                    "unknown or malformed hints are ignored without invalidating the response");
        }
        reply("status", {{"State", "reconnecting"}, {"NetworkHint", "captive_portal"}});
        reply("status", {{"State", "connected"}});
        require(window.networkHintLabel_->isHidden(), "connection with no portal signal clears guidance");
        reply("status", {{"State", "reconnecting"}, {"NetworkHint", "captive_portal"}});
        reply("events", {{"State", "reconnecting"}},
              {QJsonObject{{"event", QJsonObject{{"Code", "captive_portal_suspected"}, {"Message", "Portal suspected"}}}}});
        require(window.networkHintLabel_->isHidden() && window.log_->toPlainText().contains("Portal suspected"),
                "a diagnostic event cannot restore guidance when the snapshot has cleared the signal");
        reply("status", {{"State", "reconnecting"}, {"NetworkHint", "captive_portal"}});
        require(window.operation_.isEmpty() && !window.stopRequested_ && !window.core_.busy()
                && window.pendingStartPath_.isEmpty() && window.startReadyPath_.isEmpty(),
                "portal guidance needs user action");
        window.invalidateConnection();
        require(window.networkHintLabel_->isHidden(), "invalidated Core connection clears portal guidance");
        if (previousNotifications.isValid()) QSettings().setValue("app/notifications", previousNotifications);
        else QSettings().remove("app/notifications");
    }

    static QJsonObject fixtureVlessOutbound() {
        return QJsonDocument::fromJson(R"({"protocol":"vless","settings":{"vnext":[{"address":"192.0.2.1","port":443,"users":[{"id":"00000000-0000-4000-8000-000000000001"}]}]}})").object();
    }

    static void requireNewGroupSelected(MainWindow &window) {
        const auto *item = window.profileList_->currentItem();
        require(window.openSubscription_ < 0 && window.profileLists_->currentIndex() == 0
            && window.profileActions_->currentIndex() == 0 && !window.subscriptions_.last().single
            && window.selectedSubscription() == window.subscriptions_.size() - 1
            && item == window.profileList_->item(window.profileList_->count() - 1),
            "import selects the new group in the main profile list");
        require(window.focusWidget() == window.profileList_
            && window.profileList_->viewport()->rect().contains(window.profileList_->visualItemRect(item).center()),
            "import focuses and scrolls to the new group");
    }

    static void xraySubscriptionFromAddProfile() {
        MainWindow window;
        window.core_.cancel();
        QTemporaryDir fixture;
        require(fixture.isValid(), "temporary import fixtures");
        window.store_ = ProfileStore(fixture.filePath("profiles"));
        window.subscriptions_.clear();
        window.profileList_->setFixedHeight(90);
        window.show();
        QJsonArray entries;
        for (int row = 0; row < 40; ++row)
            entries.append(QJsonObject{{"remarks", QString("DE - Fixture %1").arg(row)},
                {"outbounds", QJsonArray{fixtureVlessOutbound()}},
                {"fixturePadding", QString(2048, 'x')}});
        const auto writeFixture = [&](const QString &name, const QByteArray &bytes) {
            QFile file(fixture.filePath(name));
            require(bytes.size() > 64 * 1024 && file.open(QIODevice::WriteOnly)
                && file.write(bytes) == bytes.size(), "write fixture above the profile limit");
            return file.fileName();
        };
        const QString jsonPath = writeFixture("source.JSON", QJsonDocument(entries).toJson());
        const QString confPath = writeFixture("profile.conf", "[Profile]\n#" + QByteArray(70 * 1024, 'x'));
        const auto submitPath = [&](const QString &path) {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            require(dialog && dialog->findChild<QLineEdit *>("profileUri"), "ordinary Add profile dialog");
            dialog->findChild<QLineEdit *>("profileUri")->setText(path);
            auto *save = dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save);
            require(save->isEnabled(), "ordinary Add profile accepts the path");
            save->click();
        };
        QTimer::singleShot(0, &window, [&] {
            QTimer::singleShot(0, &window, [&] {
                auto *preview = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                require(preview && preview->text().contains("40") && preview->button(QMessageBox::Yes),
                    "large JSON reaches subscription confirmation");
                require(preview->defaultButton() == preview->button(QMessageBox::Yes)
                    && preview->escapeButton() == preview->button(QMessageBox::No), "Enter confirms and Escape cancels");
                QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
                QApplication::sendEvent(preview, &enter);
            });
            submitPath(jsonPath);
        });
        window.addProfile();
        require(window.subscriptions_.size() == 1 && window.subscriptions_.first().entries.size() == 40,
            "ordinary Add profile imports all 40 subscription entries");
        requireNewGroupSelected(window);
        require(!window.subscriptionHeader_->isVisible(), "group heading stays hidden after import");
        window.openListButton_->click();
        require(window.openSubscription_ == 0 && window.subscriptionList_->count() == 40,
            "explicit Open list opens the imported group");
        const auto *heading = window.subscriptionHeader_;
        const auto headerRect = heading->geometry();
        require(heading->isVisible() && heading->text() == window.subscriptions_.first().name
            && heading->focusPolicy() == Qt::NoFocus && headerRect.bottom() < window.subscriptionList_->geometry().top(),
            "group heading sits above the rows and cannot take focus");
        window.subscriptionList_->scrollToBottom();
        require(window.subscriptionList_->verticalScrollBar()->value() > 0 && heading->geometry() == headerRect,
            "group heading remains fixed while the profiles scroll");
        window.closeSubscription();
        require(!heading->isVisible(), "Back hides the group heading");

        QTimer::singleShot(0, &window, [&] {
            QTimer::singleShot(0, &window, [&] {
                auto *preview = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                require(preview && preview->button(QMessageBox::No), "subscription confirmation can be cancelled");
                QTimer::singleShot(0, &window, [] {
                    auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                    require(dialog && dialog->findChild<QLineEdit *>("profileUri"), "Escape restores Add profile");
                    dialog->reject();
                });
                QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
                QApplication::sendEvent(preview, &escape);
            });
            submitPath(jsonPath);
        });
        window.addProfile();
        require(window.subscriptions_.size() == 1, "Escape leaves the subscription list unchanged");

        QTimer::singleShot(0, &window, [&] {
            QTimer::singleShot(0, &window, [&] {
                auto *warning = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                require(warning && warning->text().contains("64 KiB"), "single profile limit remains 64 KiB");
                QTimer::singleShot(0, &window, [] {
                    auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                    require(dialog && dialog->findChild<QLineEdit *>("profileUri"), "failed import restores Add profile");
                    dialog->reject();
                });
                warning->accept();
            });
            submitPath(confPath);
        });
        window.addProfile();
        require(window.subscriptions_.size() == 1, "oversized profile creates no subscription");

        const auto ss = QJsonDocument::fromJson(R"({"protocol":"shadowsocks","settings":{
            "address":"192.0.2.2","port":443,"method":"aes-128-gcm","password":"fixture"}})").object();
        const QString object = QString::fromUtf8(QJsonDocument(QJsonObject{{"remarks", "Suggested"},
            {"outbounds", QJsonArray{fixtureVlessOutbound(), ss}}}).toJson());
        const auto edit = [&](bool array) {
            QTimer::singleShot(0, &window, [&] {
                auto *add = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                require(add, "Add profile opens");
                auto *button = add->findChild<QPushButton *>("createXrayProfile");
                require(button && button->isVisible(), "XRAY JSON action");
                QTimer::singleShot(0, &window, [&] {
                    auto *editor = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                    auto *json = editor ? editor->findChild<QPlainTextEdit *>("xrayProfileJson") : nullptr;
                    auto *name = editor ? editor->findChild<QLineEdit *>("xrayProfileName") : nullptr;
                    require(json && name, "separate multiline JSON editor with name");
                    require(editor->focusWidget() == json, "JSON editor receives initial focus");
                    auto *save = editor->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save);
                    auto *error = editor->findChild<QLabel *>("xrayProfileError");
                    const QString invalid = "{\n \"remarks\": \"Missing outbounds\"\n}";
                    json->setPlainText(invalid);
                    name->setText("Custom name");
                    save->click();
                    require(error && error->isVisible() && json->toPlainText() == invalid
                        && name->text() == "Custom name", "inline error preserves JSON and name");
                    const auto text = array ? "[{}, " + object + "]" : object;
                    auto *clipboard = QApplication::clipboard();
                    auto *previous = new QMimeData;
                    if (const auto *current = clipboard->mimeData()) {
                        if (current->hasImage()) previous->setImageData(current->imageData());
                        for (const auto &format : current->formats())
                            if (format != "application/x-qt-image") previous->setData(format, current->data(format));
                    }
                    QElapsedTimer retry;
                    retry.start();
                    qint64 lastWrite = -250;
                    auto *pasteButton = editor->findChild<QPushButton *>("pasteXrayJson");
                    const auto setClipboard = [&](const QString &value) {
                        return waitFor([&] {
                            if (clipboard->text() == value) return true;
                            if (retry.elapsed() - lastWrite >= 250) {
                                clipboard->setText(value);
                                lastWrite = retry.elapsed();
                            }
                            return false;
                        }, 5000);
                    };
                    const bool hidden = setClipboard(invalid) && pasteButton
                        && waitFor([&] { return pasteButton->isHidden(); });
                    const bool shown = setClipboard(text) && pasteButton
                        && waitFor([&] { return pasteButton->isVisible(); });
                    json->selectAll();
                    QKeyEvent paste(QEvent::KeyPress, Qt::Key_V, Qt::ControlModifier);
                    if (shown) QApplication::sendEvent(json, &paste);
                    const bool keyboardPasted = json->toPlainText() == text;
                    json->clear();
                    if (shown) pasteButton->click();
                    clipboard->setMimeData(previous);
                    require(hidden && shown && keyboardPasted && json->toPlainText() == text
                        && editor->focusWidget() == json, "clipboard changes control Paste and both paste paths fill the editor");
                    if (!array) require(waitFor([&] { return name->placeholderText() == "Suggested"; })
                        && name->text() == "Custom name", "remarks is a hint and does not replace the name");
                    if (array) QTimer::singleShot(0, &window, [] {
                        auto *preview = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                        require(preview && preview->button(QMessageBox::Yes) && preview->text().contains("1")
                            && preview->detailedText().contains("Skipped profile 1 (entry_invalid)"),
                            "mixed group preview counts usable entries and gives a safe rejection code");
                        preview->button(QMessageBox::Yes)->click();
                    });
                    save->click();
                });
                button->click();
            });
            window.addProfile();
        };
        edit(false);
        require(window.openSubscription_ < 0 && window.subscriptions_.last().single
            && window.subscriptions_.last().payload == object.toUtf8(), "multiline object is one standalone profile");
        auto *item = window.profileList_->currentItem();
        require(item && item->text().contains("Custom name") && item->text().contains("VLESS + Shadowsocks"),
            "separate name and both outbounds appear in the standalone row");
        const auto singlePath = fixture.filePath("standalone.json");
        require(ProfileStore::writeConfig(singlePath, object.toUtf8()), "write standalone JSON fixture");
        const bool nativeDialogsDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto viaPicker = [&](const QString &path, bool valid) {
            QTimer::singleShot(0, &window, [&] {
                auto *add = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                require(add && add->findChild<QPushButton *>("browseProfileFile"), "ordinary Choose file");
                QTimer::singleShot(0, &window, [&] {
                    auto *picker = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
                    require(picker, "ordinary file picker opens");
                    picker->selectFile(path);
                    require(QMetaObject::invokeMethod(picker, "accept", Qt::DirectConnection), "select JSON in the picker");
                });
                add->findChild<QPushButton *>("browseProfileFile")->click();
                require(add->findChild<QLineEdit *>("profileUri")->text() == path, "file picker returns the JSON path");
                if (!valid) QTimer::singleShot(0, &window, [&] {
                    auto *error = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                    require(error && error->text().contains("No usable Xray JSON profiles"), "file import rejects empty configuration");
                    QTimer::singleShot(0, &window, [&] {
                        auto *add = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                        require(add && add->findChild<QLineEdit *>("profileUri")->text() == path, "file error preserves input path");
                        add->reject();
                    });
                    error->accept();
                });
                add->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
            });
            window.addProfile();
        };
        const auto invalidPath = fixture.filePath("empty-profile.json");
        require(ProfileStore::writeConfig(invalidPath, "{}"), "write empty JSON fixture");
        viaPicker(invalidPath, false);
        require(window.subscriptions_.size() == 2, "rejected file does not change storage");
        viaPicker(singlePath, true);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDialogsDisabled);
        require(window.openSubscription_ < 0 && window.subscriptions_.last().single
            && window.subscriptions_.last().name == "Suggested", "file object uses remarks and stays standalone");
        edit(true);
        requireNewGroupSelected(window);
        require(window.profileList_->verticalScrollBar()->value() > 0, "new group scrolls into view");
        const QString longName = QStringLiteral("Second group ") + QString(230, 'x');
        window.subscriptions_.last().name = longName;
        window.openListButton_->click();
        require(heading->text() == longName && heading->toolTip() == longName
            && heading->fontMetrics().horizontalAdvance(longName) > heading->width(),
            "opening another group replaces the full title and keeps its display bounded");
        require(window.openSubscription_ >= 0 && !window.subscriptions_.last().single
            && window.subscriptionList_->count() == 2
            && !window.subscriptionList_->item(0)->flags().testFlag(Qt::ItemIsEnabled)
            && window.subscriptionList_->item(1)->flags().testFlag(Qt::ItemIsEnabled),
            "editor mixed array preserves usable and diagnostic rows");
        window.closeSubscription();
        ProfileStore reopened(fixture.filePath("profiles"));
        const auto restored = reopened.loadSubscriptions();
        require(restored.size() == 4 && restored[1].name == "Custom name" && restored[1].payload == object.toUtf8()
            && restored.last().diagnostics == QStringList{"entry_invalid", QString{}},
            "standalone profile name and original JSON survive reopening");
    }

    static void xrayCandidate(bool importHttps = false, bool resumeHttps = false) {
        QTemporaryDir root;
        require(root.isValid(), "isolated candidate fixture directory");
        MainWindow window;
        window.startupPreparationPending_ = false;
        require(waitFor([&] { return window.helloReady_ && !window.statusNeeded_ && window.xrayConnectionSupported(); }, 12000),
            "real candidate advertises CLI and service v1");
        if (importHttps || resumeHttps) {
            const auto url = qEnvironmentVariable("BIMERON_XRAY_HTTPS_FIXTURE_URL");
            require(!url.isEmpty(), "managed candidate HTTPS URL");
            if (importHttps) {
                require(window.subscriptions_.isEmpty(), "start with an empty isolated store");
                QTimer confirmation;
                QObject::connect(&confirmation, &QTimer::timeout, &window, [&] {
                    auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                    if (!box) return;
                    confirmation.stop();
                    if (auto *yes = box->button(QMessageBox::Yes)) yes->click();
                    else {
                        qWarning().noquote() << box->text();
                        box->reject();
                    }
                });
                confirmation.start(10);
                require(window.importSubscription(url, true, "Candidate HTTPS"), "import candidate HTTPS source");
                window.openListButton_->click();
                window.subscriptionList_->setCurrentRow(1);
                window.closeSubscription();
                require(window.subscriptions_[0].selected == 1, "save the second candidate entry");
                return;
            }
            require(window.subscriptions_.size() == 1 && window.subscriptions_[0].remote
                && window.subscriptions_[0].location == url && window.subscriptions_[0].selected == 1,
                "a new process restores the HTTPS source and selected entry");
        } else {
            window.store_ = ProfileStore(root.filePath("profiles"));
            window.subscriptions_.clear();
            const auto fixturePath = qEnvironmentVariable("BIMERON_XRAY_CANDIDATE_SOURCE");
            QFile fixture(fixturePath);
            require(fixture.open(QIODevice::ReadOnly), "provide a managed candidate source with a runnable proxy outbound");
            const auto payload = fixture.read(XraySubscription::MaxBytes + 1);
            const auto entries = XraySubscription::parse(payload, true);
            require(entries.size() == 2 && window.coreSubscriptionEntries(payload, 2).first().toObject().contains("record")
                && !window.coreSubscriptionEntries("[null]", 1).first().toObject().contains("record"), "real importer accepts mixed and rejects all-unusable sources");
            const auto sourcePath = root.filePath("fixture.json");
            require(ProfileStore::writeConfig(sourcePath, payload), "write candidate source");
            QTimer::singleShot(0, &window, [] {
                auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                require(box && box->button(QMessageBox::Yes), "real candidate import confirmation");
                box->button(QMessageBox::Yes)->click();
            });
            require(window.importSubscription(sourcePath, false, "Candidate"), "import candidate file via Desktop");
            window.openListButton_->click();
            window.subscriptionList_->setCurrentRow(0);
            window.closeSubscription();
            ProfileStore reopened(root.filePath("profiles"));
            QString error;
            window.subscriptions_ = reopened.loadSubscriptions(&error);
            require(error.isEmpty() && window.subscriptions_.size() == 1
                && window.subscriptions_[0].selected == 0, "candidate selection survives reopening the store");
        }
        window.rebuildSubscriptionRows();
        window.profileList_->setCurrentRow(window.profiles_.size(), QItemSelectionModel::ClearAndSelect);
        require(window.connectButton_->isEnabled(), "candidate source can connect");
        window.connectButton_->click();
        require(waitFor([&] { return window.sessionActive_ && !window.statusNeeded_ && window.operation_.isEmpty(); }, 20000),
            "Desktop staged a record and real Core started the session");
        const auto trafficDone = qEnvironmentVariable("BIMERON_XRAY_CANDIDATE_TRAFFIC_DONE");
        if (!trafficDone.isEmpty()) {
            require(waitFor([&] { return QFileInfo::exists(trafficDone); }, 90000),
                "managed peer completed active-session checks");
            require(window.sessionActive_, "Desktop still observes the recovered session");
        }
        window.connectButton_->click();
        require(waitFor([&] { return window.cleanDisconnected() && window.operation_.isEmpty(); }, 20000),
            "Desktop stopped and real Core reported clean disconnection");
    }

    static void xrayCandidateScheduledRefresh(const QString &replacement) {
        require(QCoreApplication::arguments().contains("--visual-check"), "scheduled candidate requires an isolated visual-check store");
        const auto url = qEnvironmentVariable("BIMERON_XRAY_HTTPS_FIXTURE_URL");
        const auto response = qEnvironmentVariable("BIMERON_XRAY_HTTPS_FIXTURE_BODY");
        const QUrl endpoint(url, QUrl::StrictMode);
        require(XraySubscription::validUrl(endpoint) && endpoint.host() == "localhost"
            && QFileInfo(qEnvironmentVariable("BIMERON_VISUAL_CHECK_LOCAL_CA")).isReadable(),
            "provide a trusted localhost HTTPS fixture");
        const auto read = [](const QString &path, qsizetype limit) {
            QFile file(path);
            return file.open(QIODevice::ReadOnly) ? file.read(limit + 1) : QByteArray{};
        };
        const auto a = read(response, XraySubscription::MaxBytes);
        const auto b = read(replacement, XraySubscription::MaxBytes);
        require(a != b && a.size() <= XraySubscription::MaxBytes && b.size() <= XraySubscription::MaxBytes
            && QJsonDocument::fromJson(a).isObject() && QJsonDocument::fromJson(b).isObject(),
            "provide two distinct strict Xray JSON objects with runnable VPN outbounds");

        QTemporaryDir root;
        require(root.isValid(), "isolated scheduled candidate store");
        const auto profileRoot = root.filePath("profiles");
        const auto previousRoot = qgetenv("BIMERON_VISUAL_CHECK_PROFILE_ROOT");
        qputenv("BIMERON_VISUAL_CHECK_PROFILE_ROOT", profileRoot.toUtf8());
        MainWindow window;
        if (previousRoot.isNull()) qunsetenv("BIMERON_VISUAL_CHECK_PROFILE_ROOT");
        else qputenv("BIMERON_VISUAL_CHECK_PROFILE_ROOT", previousRoot);

        // Visual-check skips the startup probes, so discover the CLI and poll the real service explicitly.
        window.probeXrayCapabilities();
        QTimer poll(&window);
        QObject::connect(&poll, &QTimer::timeout, &window, &MainWindow::poll);
        poll.start(250);
        const bool ready = waitFor([&] {
            return window.helloReady_ && !window.statusNeeded_ && window.xrayConnectionSupported();
        }, 12000) && window.cleanDisconnected();
        if (!ready) {
            qWarning("Candidate preflight helloReady=%d statusNeeded=%d validationSupported=%d serviceXrayV1=%d cleanDisconnected=%d",
                window.helloReady_, window.statusNeeded_, window.xrayValidationSupported(),
                window.capabilities_.value("xrayJsonSubscription").toInt() == 1, window.cleanDisconnected());
        }
        require(ready, "real Core CLI and service advertise v1 and the VPN is idle");
        QString error;
        require(window.importSubscription(url, true, "Scheduled VPN candidate", {}, &error)
            && window.subscriptions_.size() == 1 && window.subscriptions_.first().single
            && window.subscriptions_.first().payload == a, "import snapshot A through verified HTTPS");

        const auto connected = [&] {
            return window.state_ == "connected" && window.sessionActive_ && window.sessionMode_ == "vpn"
                && !window.statusNeeded_ && window.operation_.isEmpty() && !window.sessionId_.isEmpty();
        };
        const auto stopped = [&] { return window.cleanDisconnected() && window.operation_.isEmpty(); };
        const auto check = [&](bool passed, const char *message) {
            if (!passed && window.sessionActive_) {
                qWarning("%s", message);
                if (waitFor([&] { return window.connectButton_->isEnabled(); }, 12000)) {
                    window.connectButton_->click();
                    require(waitFor(stopped, 20000), "real Core did not disconnect after the failed check");
                }
            }
            require(passed, message);
        };
        const auto stagedRecord = [&](const QString &id) {
            const QDir directory(profileRoot);
            for (const auto &file : directory.entryList({"xray-*.json"}, QDir::Files)) {
                const auto path = directory.filePath(file);
                if (ProfileStore::identity(path) == id) return read(path, 2 * XraySubscription::MaxBytes);
            }
            return QByteArray{};
        };

        const auto safeCode = [](const QString &value) {
            static const QRegularExpression code("^[a-z][a-z0-9_]{0,63}$");
            if (value.isEmpty()) return QStringLiteral("none");
            return code.match(value).hasMatch() ? value : QStringLiteral("redacted");
        };
        QString startError;
        const auto startObservation = QObject::connect(&window.core_, &CoreClient::replied, &window,
            [&](const QString &command, const QJsonObject &reply) {
                if (command == "start") startError = reply.value("error").toString();
            });
        // Let the real error handler complete so the observer can receive the reply after its dialog closes.
        QTimer dismissError;
        QObject::connect(&dismissError, &QTimer::timeout, &window, [&] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (box && box->parentWidget() == &window && box->icon() == QMessageBox::Warning)
                box->accept();
        });
        const bool connectEnabled = window.connectButton_->isEnabled();
        dismissError.start(100);
        window.connectButton_->click();
        const bool connectedA = waitFor([&] { return connected() || !startError.isEmpty(); }, 20000)
            && connected();
        dismissError.stop();
        QObject::disconnect(startObservation);
        if (!connectedA) {
            qWarning("Candidate A connect buttonEnabled=%d state=%s mode=%s operation=%s cleanupBlocked=%d "
                     "sessionActive=%d statusNeeded=%d staged=%d startError=%s lastError=%s",
                connectEnabled, qPrintable(safeCode(window.state_)), qPrintable(safeCode(window.sessionMode_)),
                qPrintable(safeCode(window.operation_)), window.cleanupBlocked_, window.sessionActive_,
                window.statusNeeded_, !window.xrayStartIdentity_.profileId.isEmpty(),
                qPrintable(safeCode(startError)), qPrintable(safeCode(window.lastCoreError_)));
        }
        check(connectedA, "connect a real VPN using snapshot A");
        const auto sessionA = window.sessionId_;
        const auto instance = window.instance_;
        const auto profileA = window.activeProfileId_;
        const auto recordA = stagedRecord(profileA);
        check(!instance.isEmpty() && window.xrayStartIdentity_.payload == a
            && window.xrayStartIdentity_.profileId == profileA && !recordA.isEmpty(), "Core uses the staged A record");
        qInfo("Candidate VPN connected using snapshot A");

        bool interrupted = false;
        bool freshStatus = false;
        const auto stillA = [&] {
            return window.state_ == "connected" && window.sessionActive_ && window.instance_ == instance
                && window.sessionId_ == sessionA && window.activeProfileId_ == profileA;
        };
        const auto observation = QObject::connect(&window.core_, &CoreClient::replied, &window,
            [&](const QString &command, const QJsonObject &reply) {
                if (!reply.value("status").isObject()) return;
                interrupted |= !stillA();
                if (command == "status") freshStatus = true;
            });
        check(ProfileStore::writeConfig(response, b), "publish snapshot B through the loopback fixture");
        auto sources = window.subscriptions_;
        const auto now = QDateTime::currentDateTimeUtc();
        sources[0].refresh.setInterval(1, now);
        sources[0].refresh.nextDue = now.addSecs(-1);
        check(window.saveSubscriptions(std::move(sources), &error), "make the test subscription due for the real scheduler");
        check(waitFor([&] {
            const auto &source = window.subscriptions_.first();
            return !window.subscriptionUpdate_ && source.payload == b && source.refresh.lastSuccess.isValid();
        }, 26000), "the scheduler commits snapshot B while A is active");
        freshStatus = false;
        window.statusNeeded_ = true;
        window.poll();
        check(waitFor([&] { return freshStatus && !window.statusNeeded_; }, 12000)
            && !interrupted && stillA() && window.xrayStartIdentity_.payload == a && stagedRecord(profileA) == recordA,
            "the same live session and staged A record survive the update to B");
        const auto saved = ProfileStore(profileRoot).loadSubscriptions();
        check(saved.size() == 1 && saved.first().payload == b && saved.first().selected == 0
            && saved.first().refresh.lastSuccess.isValid(), "snapshot B and its next schedule survive reopening the store");
        qInfo("Scheduled refresh saved B while the VPN stayed on A");

        const auto trafficDone = qEnvironmentVariable("BIMERON_XRAY_CANDIDATE_TRAFFIC_DONE");
        if (!trafficDone.isEmpty())
            check(waitFor([&] { return QFileInfo::exists(trafficDone); }, 90000) && !interrupted && stillA(),
                "operator confirms traffic after refresh while A is still active");
        QObject::disconnect(observation);
        window.connectButton_->click();
        require(waitFor(stopped, 20000), "disconnect snapshot A cleanly");

        window.connectButton_->click();
        check(waitFor(connected, 20000), "reconnect a real VPN using snapshot B");
        const auto recordB = stagedRecord(window.activeProfileId_);
        check(window.sessionId_ != sessionA && window.instance_ == instance && window.activeProfileId_ != profileA
            && window.xrayStartIdentity_.payload == b && window.xrayStartIdentity_.profileId == window.activeProfileId_
            && !recordB.isEmpty() && recordB != recordA && stagedRecord(profileA) == recordA,
            "new session uses the staged B record and the A record remains intact");
        qInfo("Candidate VPN reconnected with a new session using snapshot B");
        window.connectButton_->click();
        require(waitFor(stopped, 20000), "disconnect snapshot B cleanly");
    }

    static void xrayJsoncCandidate() {
        const auto core = qEnvironmentVariable("BIMERON_XRAY_JSONC_CORE");
        if (core.isEmpty()) return;
        MainWindow window;
        window.core_.cancel();
        QTemporaryDir root;
        require(root.isValid(), "temporary JSONC source store");
        window.store_ = ProfileStore(root.filePath("profiles"));
        window.subscriptions_.clear();
        window.validationExecutable_ = core;
        window.probeXrayCapabilities();
        require(waitFor([&] { return window.xraySourceSyntaxSupported(); }), "discover the actual source-syntax capability");
        window.show();
        const QByteArray plain = R"({"remarks":"QA literal // /* */","dns":{"servers":["https://192.0.2.53/dns-query"]},"outbounds":[{"protocol":"vless","streamSettings":{"network":"tcp","security":"tls","tlsSettings":{"serverName":"fixture.example"}},"settings":{"vnext":[{"address":"192.0.2.1","port":443,"users":[{"id":"00000000-0000-4000-8000-000000000001","encryption":"none"}]}]}}]})";
        const auto jsonc = "/* leading */" + plain.first(plain.size() - 1) + ",}// EOF";
        const auto duplicate = "{\"remarks\":\"duplicate\",/* key */" + plain.sliced(1);
        const auto array = "[" + duplicate + "," + plain + ",]// EOF";
        const auto corePreview = [&](const QByteArray &raw) {
            return XraySubscription::sourcePreview(window.coreSubscriptionCommand("preview", raw, XraySubscription::MaxPreviewBytes));
        };
        const auto projection = corePreview(jsonc);
        require(projection.single && projection.entries.size() == 1
            && projection.entries.first().toObject().value("remarks") == "QA literal // /* */", "Core owns JSONC syntax and preserves in-string markers");
        const auto mixed = corePreview(array);
        require(!mixed.single && mixed.entries.size() == 2
            && mixed.results.first().toObject().value("diagnostic").toObject().value("code") == "duplicate_key"
            && mixed.normalized.contains("\"remarks\":\"duplicate\""), "Core projection retains duplicate members and diagnostic");
        require(window.coreSubscriptionEntries(jsonc, 1).first().toObject().contains("record"),
            "standalone original bytes are accepted by import without wrapping");
        const auto atLimit = jsonc + QByteArray(XraySubscription::MaxBytes - jsonc.size(), 'x');
        Subscription boundary;
        QString boundaryError;
        boundary.payload = atLimit;
        require(window.validateSubscription(boundary, boundaryError) && boundary.single,
            "preview accepts a raw standalone object at 4 MiB without legacy wrapper overhead");
        Subscription oversized;
        oversized.payload = atLimit + 'x';
        require(!window.validateSubscription(oversized, boundaryError), "preview rejects 4 MiB plus one byte");

        QTimer::singleShot(0, &window, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            require(dialog, "open actual JSON editor for JSONC");
            dialog->findChild<QPlainTextEdit *>("xrayProfileJson")->setPlainText(QString::fromUtf8(jsonc));
            auto *name = dialog->findChild<QLineEdit *>("xrayProfileName");
            require(waitFor([&] { return name->placeholderText() == "QA literal // /* */"; }),
                "JSONC remarks hint comes from Core preview");
            dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
        });
        require(window.createXrayProfile(&window) && window.subscriptions_.size() == 1
            && window.subscriptions_.last().single && window.subscriptions_.last().payload == jsonc,
            "editor saves a standalone JSONC profile with the original bytes");

        const auto loadFile = [&](const QString &name, const QByteArray &raw, bool group) {
            const auto path = root.filePath(name);
            require(ProfileStore::writeConfig(path, raw), "write a private synthetic JSONC fixture");
            QTimer::singleShot(0, &window, [&] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                require(dialog, "open ordinary Add profile for JSONC");
                if (group) {
                    QTimer::singleShot(0, &window, [&] {
                        auto *picker = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
                        require(picker && picker->nameFilters().first().contains("*.jsonc"), "file picker advertises JSONC");
                        picker->selectFile(path);
                        QMetaObject::invokeMethod(picker, "accept", Qt::DirectConnection);
                    });
                    dialog->findChild<QPushButton *>("browseProfileFile")->click();
                    require(dialog->findChild<QLineEdit *>("profileUri")->text() == path,
                        "JSONC file picker returns the original path");
                } else {
                    dialog->findChild<QLineEdit *>("profileUri")->setText(path);
                }
                if (group) QTimer::singleShot(0, &window, [] {
                    auto *confirm = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                    require(confirm && confirm->detailedText().contains("duplicate_key"), "confirmation reports duplicate rejection");
                    confirm->button(QMessageBox::Yes)->click();
                });
                dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
            });
            window.addProfile();
            require(window.subscriptions_.last().payload == raw, "ordinary file import preserves original JSONC bytes");
        };
        const bool nativeDialogsDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        loadFile("source.jsonc", array, true);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDialogsDisabled);
        requireNewGroupSelected(window);
        loadFile("source.json", jsonc, false);
        ProfileStore reopened(root.filePath("profiles"));
        const auto sources = reopened.loadSubscriptions();
        require(sources.size() == 3 && sources[0].payload == jsonc && sources[0].single
            && sources[1].payload == array && !sources[1].single
            && sources[1].diagnostics == QStringList{"duplicate_key", QString{}}
            && sources[1].normalized == mixed.normalized && sources[2].payload == jsonc,
            "private original bytes, shape, projection and diagnostics survive reopening");
        for (const auto &invalid : {QByteArray("[{},,]"), QByteArray("{} /* unterminated"), duplicate}) {
            QString feedback;
            require(!window.importSubscription({}, false, {}, invalid, &feedback) && !feedback.isEmpty()
                && window.subscriptions_.size() == 3, "malformed or duplicate source leaves the store untouched");
        }

        const auto oldCore = qEnvironmentVariable("BIMERON_XRAY_STRICT_CORE");
        if (!oldCore.isEmpty()) {
            window.validationExecutable_ = oldCore;
            window.probeXrayCapabilities();
            require(waitFor([&] { return window.xrayValidationSupported() && !window.xraySourceSyntaxSupported(); }),
                "discover legacy v1 without source syntax");
        } else {
            window.xrayCliSourceSyntax_ = false;
        }
        require(window.importSubscription({}, false, {}, plain) && window.subscriptions_.last().single
            && window.subscriptions_.last().normalized.isEmpty()
            && window.coreSubscriptionEntries(plain, 1).first().toObject().contains("record"),
            "legacy v1 validates a strict standalone object through the array wrapper");
        QString feedback;
        require(!window.importSubscription({}, false, {}, jsonc, &feedback) && !feedback.isEmpty(),
            "legacy path rejects comments instead of reparsing or changing the source");
    }

    static void xrayPackagedImport(bool includeHttps) {
        const QString core = qEnvironmentVariable("BIMERON_XRAY_JSONC_CORE");
        const QDir fixtures(qEnvironmentVariable("BIMERON_XRAY_BENCHMARK_DIR"));
        const QString https = qEnvironmentVariable("BIMERON_XRAY_HTTPS_FIXTURE_URL");
        require(QFileInfo(core).isFile() && (!includeHttps || !https.isEmpty()), "provide packaged Core and, for HTTPS, a trusted loopback base URL");
        QTemporaryDir root;
        require(root.isValid(), "temporary packaged-import store");
        qputenv("BIMERON_VISUAL_CHECK_PROFILE_ROOT", root.filePath("profiles").toUtf8());
        MainWindow window;
        window.core_.cancel();
        window.store_ = ProfileStore(root.filePath("profiles"));
        window.subscriptions_.clear();
        window.validationExecutable_ = core;
        window.probeXrayCapabilities();
        require(waitFor([&] { return window.xraySourceSyntaxSupported(); }), "discover installed Core preview");
        window.show();
        for (bool remote : {false, true}) {
            if (remote && !includeHttps) break;
            for (int count : {5, 40}) {
                QFile fixture(fixtures.filePath(QString("profiles-%1.json").arg(count)));
                require(fixture.open(QIODevice::ReadOnly), "open approved source fixture");
                const auto original = fixture.readAll();
                const int accepted = count == 5 ? 5 : 38;
                QTimer confirm;
                QObject::connect(&confirm, &QTimer::timeout, &window, [&] {
                    auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                    if (!box) return;
                    confirm.stop();
                    require(box->text() == window.tr("Import %1 profiles?").arg(accepted),
                        "installed Core yields the expected import count");
                    require(box->button(QMessageBox::Yes), "preview offers to accept the source");
                    box->button(QMessageBox::Yes)->click();
                });
                confirm.start(10);
                QString feedback;
                const QString source = remote ? https + (count == 5 ? "/five" : "/forty") : fixture.fileName();
                require(window.importSubscription(source, remote, {}, {}, &feedback), "packaged file or HTTPS import succeeds");
                const auto &saved = window.subscriptions_.last();
                require(saved.payload == original && saved.remote == remote && saved.entries.size() == count,
                    "Desktop retains the exact original array");
                for (int i = 0; i < count; ++i) {
                    const QString expected = i == 31 || i == 32 ? QStringLiteral("unsupported_xray_feature") : QString{};
                    require(saved.diagnostics.value(i) == expected, "only the known unsupported entries are rejected");
                }
                std::printf("Packaged Desktop %s import: %d/%d\n", remote ? "HTTPS" : "file", accepted, count);
            }
        }
        const int selectedSource = window.subscriptions_.size() - 1;
        window.openSubscription(selectedSource);
        window.subscriptionList_->setCurrentRow(1);
        window.closeSubscription();
        window.openSubscription(selectedSource);
        require(window.subscriptionList_->currentRow() == 1
            && window.subscriptionList_->currentItem()->text().contains("Profile 122"), "Profile 122 is restored after reopening");
        window.closeSubscription();
        const auto storedBytes = [&] {
            QFile index(root.filePath("subscriptions.json"));
            require(index.open(QIODevice::ReadOnly), "open saved source index");
            return index.readAll();
        };
        const auto before = storedBytes();
        QString feedback;
        const bool imported = includeHttps
            ? window.importSubscription(https + "/malformed", true, {}, {}, &feedback)
            : window.importSubscription({}, false, {}, "{ invalid", &feedback);
        require(!imported
            && feedback == window.tr("Enter a valid Xray JSON object or nonempty array (limit: 4 MiB).")
            && window.subscriptions_.size() == selectedSource + 1
            && window.subscriptions_[selectedSource].selected == 1
            && storedBytes() == before, "malformed input preserves live and persisted sources and selection");
        ProfileStore reopened(root.filePath("profiles"));
        require(reopened.loadSubscriptions().value(selectedSource).selected == 1, "Profile 122 selection survives a fresh store load");
        std::puts("Profile 122 reopen and malformed model/store preservation passed");
    }

    static void editLocalXrayClone(MainWindow &window, const Subscription &saved, const QByteArray &updated) {
        QApplication::processEvents();
        QApplication::setActiveWindow(&window);
        window.profileList_->setFocus();
        window.profileList_->scrollToItem(window.profileList_->currentItem());
        window.updateProfileActions();
        require(window.profileGear_->isVisible(), "local clone exposes the pencil");
        require(!window.sourceRefresh_->isVisible(), "local clone has no refresh action");
        const auto open = [&](bool change) {
            QTimer::singleShot(0, &window, [&] {
                auto *editor = QApplication::activeModalWidget();
                auto *json = editor->findChild<QPlainTextEdit *>("xrayProfileJson");
                auto *name = editor->findChild<QLineEdit *>("xrayProfileName");
                auto *buttons = editor->findChild<QDialogButtonBox *>();
                require(editor->windowTitle() == window.tr("Edit Xray JSON") && json && name && buttons,
                    "local pencil opens the Xray edit mode");
                require(name->text() == (change ? saved.name : QStringLiteral("Edited clone"))
                    && json->toPlainText().toUtf8() == (change ? saved.payload : updated),
                    "local editor opens the saved name and JSON");
                if (change) {
                    name->setText("Edited clone");
                    json->setPlainText(QString::fromUtf8(updated));
                }
                buttons->button(change ? QDialogButtonBox::Save : QDialogButtonBox::Cancel)->click();
            });
            window.profileGear_->click();
        };
        open(true);
        open(false);
    }

    static void checkConnectedProfileSelection() {
        QTemporaryDir root;
        require(root.isValid(), "temporary connected selection store");
        MainWindow window;
        window.store_ = ProfileStore(root.filePath("profiles"));
        window.profiles_ = {{"one", "Same name", root.filePath("one.conf")},
                            {"two", "Same name", root.filePath("two.conf")}};
        window.profileList_->clear();
        window.profileList_->addItems({"Same name", "Same name"});
        QJsonObject first{{"remarks", "Same name"}, {"outbounds", QJsonArray{fixtureVlessOutbound()}}};
        QJsonObject second = first;
        second.insert("label", "second");
        const QJsonArray entries{first, second};
        Subscription group{"Same name", {}, false, entries, 0, QJsonDocument(entries).toJson()};
        Subscription clone = group;
        clone.runtimeId = QUuid::createUuid();
        window.subscriptions_ = {group, clone};
        window.rebuildSubscriptionRows();
        window.show();
        QApplication::processEvents();
        QApplication::setActiveWindow(&window);
        window.helloReady_ = true;
        window.statusNeeded_ = false;
        window.instance_ = "test-instance";
        const auto status = [&](const QString &state, const QString &id, bool active) {
            window.handleStatus({{"State", state}, {"Session", QJsonObject{
                {"id", "test-session"}, {"profile_id", id}, {"active", active}}}});
        };
        const auto check = [](QListWidget *list, bool expected) {
            QApplication::processEvents();
            require(list->property("connectedSelection").toBool() == expected, "connected selection state matches the active identity");
            const QRect rect = list->visualItemRect(list->currentItem());
            const auto image = list->viewport()->grab().toImage();
            const auto ratio = image.devicePixelRatio();
            const auto point = rect.center() + QPoint(0, 8);
            const auto color = image.pixelColor(qRound(point.x() * ratio), qRound(point.y() * ratio));
            const auto green = QColor(appDarkMode() ? "#28463a" : "#e4f5eb");
            // The offscreen style can shade the selected panel. Native Windows must match the exact fill.
            const int tolerance = QGuiApplication::platformName() == "offscreen" ? 10 : 0;
            const bool greenFill = color.isValid() && color.green() > color.blue()
                && qAbs(color.red() - green.red()) <= tolerance
                && qAbs(color.green() - green.green()) <= tolerance
                && qAbs(color.blue() - green.blue()) <= tolerance;
            if (greenFill != expected)
                qWarning() << "Profile selection fill:" << color << "connected fill:" << green
                    << "expected connected:" << expected << "visible:" << list->isVisible();
            require(greenFill == expected,
                "profile view paints the connected selection color only for the matching row");
        };
        auto *list = window.profileList_;
        list->setCurrentRow(0);
        status("connecting", "one", true);
        check(list, false);
        status("connected", "one", true);
        check(list, true);
        list->setCurrentRow(1);
        check(list, false);
        list->setCurrentRow(0);
        check(list, true);
        status("disconnected", "one", false);
        check(list, false);

        window.xrayStartIdentity_ = {"staged", window.instance_, group.runtimeId, group.payload, first, 0};
        status("connected", "different-record", true);
        list->setCurrentRow(2);
        check(list, false);
        status("connected", "staged", true);
        check(list, true);
        list->setCurrentRow(3);
        check(list, false);
        window.openSubscription(0);
        check(window.subscriptionList_, true);
        window.subscriptionList_->setCurrentRow(1);
        check(window.subscriptionList_, false);
        window.closeSubscription();
        check(list, false);
        window.openSubscription(0);
        window.subscriptionList_->setCurrentRow(0);
        check(window.subscriptionList_, true);
        status("disconnected", "staged", false);
        check(window.subscriptionList_, false);
        status("connected", "staged", true);
        check(window.subscriptionList_, false);
    }

    static void connectedProfileSelection() {
        QSettings settings;
        const auto previous = settings.value("app/theme");
        for (const auto &theme : {"light", "dark"}) {
            settings.setValue("app/theme", theme);
            checkConnectedProfileSelection();
        }
        if (previous.isValid()) settings.setValue("app/theme", previous);
        else settings.remove("app/theme");
    }

    static void xraySubscriptionEdit() {
        QTemporaryDir root;
        require(root.isValid(), "temporary HTTPS edit store");
        MainWindow window;
        window.store_ = ProfileStore(root.filePath("profiles"));
        window.subscriptions_.clear();
        const QString savedUrl = "https://subscription.invalid/saved";
        const QJsonObject entry{{"remarks", "Saved object"}, {"outbounds", QJsonArray{fixtureVlessOutbound()}}};
        const auto payload = QJsonDocument(entry).toJson();
        require(window.importSubscription({}, false, "Saved", payload), "seed saved HTTPS snapshot");
        auto sources = window.subscriptions_;
        sources[0].remote = true;
        sources[0].location = savedUrl;
        require(window.saveSubscriptions(sources), "seed HTTPS source metadata");
        window.show();
        window.profileList_->setFocus();
        QApplication::processEvents();
        window.updateProfileActions();
        require(window.profileGear_->isVisible(), "standalone HTTPS source exposes the pencil");
        auto *list = window.profileList_;
        auto *item = list->currentItem();
        const QColor textColor("#e900b2");
        item->setForeground(textColor);
        const auto textPixels = [&](bool selected) {
            QStyleOptionViewItem option;
            option.initFrom(list);
            option.widget = list;
            option.rect = list->visualItemRect(item);
            option.state.setFlag(QStyle::State_Selected, selected);
            option.state.setFlag(QStyle::State_HasFocus, selected);
            QImage image(list->viewport()->size(), QImage::Format_RGB32);
            image.fill(Qt::white);
            QPainter painter(&image);
            list->itemDelegate()->paint(&painter, option, list->indexFromItem(item));
            painter.end();
            QList<QPoint> pixels;
            for (int y = option.rect.top(); y <= option.rect.bottom(); ++y) {
                for (int x = option.rect.left(); x < window.profileGear_->x() - 7; ++x) {
                    if (image.pixelColor(x, y) == textColor) pixels.append(QPoint(x, y));
                }
            }
            return pixels;
        };
        const auto withPencil = textPixels(true);
        window.profileGear_->hide();
        const auto withoutPencil = textPixels(false);
        require(!withPencil.isEmpty() && withPencil == withoutPencil,
            "both profile labels keep their text coordinates when the pencil appears");
        item->setData(Qt::ForegroundRole, {});
        window.updateProfileActions();

        QTimer::singleShot(0, &window, [&] {
            auto *edit = QApplication::activeModalWidget();
            auto *url = edit->findChild<QLineEdit *>("subscriptionEditUrl");
            auto *buttons = edit->findChild<QDialogButtonBox *>();
            require(url && url->text() == savedUrl && buttons, "pencil prefills saved URL");
            buttons->button(QDialogButtonBox::Save)->click();
        });
        window.profileGear_->click();
        require(window.subscriptions_[0].location == savedUrl, "unchanged Save keeps saved source");

        ProfileStore stale(root.filePath("profiles"));
        const auto beforeSchedule = stale.loadSubscriptions();
        const auto editInterval = [&](int hours, QDialogButtonBox::StandardButton action, bool expectError = false) {
            QTimer::singleShot(0, &window, [&] {
                auto *editor = QApplication::activeModalWidget();
                auto *interval = editor->findChild<QComboBox *>("subscriptionRefreshInterval");
                auto *buttons = editor->findChild<QDialogButtonBox *>();
                require(interval && interval->isEnabled() && interval->count() == 4
                    && interval->currentData().toInt() == window.subscriptions_[0].refresh.intervalHours,
                    "editor opens at the saved interval");
                interval->setCurrentIndex(interval->findData(hours));
                buttons->button(action)->click();
                if (expectError) {
                    require(editor->findChild<QLabel *>("subscriptionEditError")->isVisible(),
                        "failed schedule save displays feedback");
                    buttons->button(QDialogButtonBox::Cancel)->click();
                }
            });
            window.editSubscription(0);
        };
        editInterval(6, QDialogButtonBox::Cancel);
        require(window.subscriptions_[0].refresh.intervalHours == 0, "cancel keeps Manual");
        editInterval(6, QDialogButtonBox::Save);
        ProfileStore scheduleReader(root.filePath("profiles"));
        const auto scheduled = scheduleReader.loadSubscriptions().at(0);
        require(scheduled.location == savedUrl && scheduled.payload == payload && scheduled.selected == 0
            && scheduled.refresh.intervalHours == 6 && scheduled.refresh.nextDue.isValid()
            && scheduled.refresh.nextDue.timeSpec() == Qt::UTC && !scheduled.refresh.lastSuccess.isValid(),
            "interval-only Save commits the schedule without fetching");
        require(!stale.saveSubscriptions(beforeSchedule), "stale writer cannot restore the previous interval");
        QLockFile scheduleLock(root.filePath("subscriptions.json.lock"));
        require(scheduleLock.tryLock(0), "lock schedule store");
        editInterval(24, QDialogButtonBox::Save, true);
        scheduleLock.unlock();
        require(window.subscriptions_[0].refresh == scheduled.refresh
            && scheduleReader.loadSubscriptions().at(0).refresh == scheduled.refresh,
            "write failure preserves live and saved schedule");

        QTimer::singleShot(0, &window, [&] {
            auto *edit = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            auto *url = edit->findChild<QLineEdit *>("subscriptionEditUrl");
            auto *buttons = edit->findChild<QDialogButtonBox *>();
            auto *clone = edit->findChild<QToolButton *>("cloneSubscription");
            require(clone && !clone->icon().isNull() && clone->text().isEmpty()
                && clone->toolTip() == window.tr("Clone") && clone->accessibleName() == clone->toolTip()
                && clone->geometry().right() < buttons->geometry().left(), "accessible clone button on the left");
            const auto icon = clone->icon().pixmap(clone->iconSize()).toImage();
            const auto interior = icon.pixelColor(3 * icon.width() / 5, 3 * icon.height() / 5);
            require(icon.hasAlphaChannel() && icon.pixelColor(0, icon.height() - 1).alpha() == 0
                && interior.alpha() == 0, "clone icon has transparent background and interior at the current DPI");
            const auto rendered = clone->grab().toImage();
            int bluePixels = 0;
            for (int y = rendered.height() / 4; y < 3 * rendered.height() / 4; ++y) {
                for (int x = rendered.width() / 4; x < 3 * rendered.width() / 4; ++x) {
                    const auto color = rendered.pixelColor(x, y);
                    if (color.blue() > 140 && color.red() < 100 && color.green() > 85) ++bluePixels;
                }
            }
            require(bluePixels >= 18, "actual clone button paints the blue outlines at its normal size");
            url->setText("https://secret@subscription.invalid/draft");
            buttons->button(QDialogButtonBox::Save)->click();
            auto *error = edit->findChild<QLabel *>("subscriptionEditError");
            require(error->isVisible() && !error->text().contains("secret")
                && url->text().contains("secret") && window.subscriptions_[0].location == savedUrl,
                "invalid URL preserves the draft and saved source with redacted feedback");
            QTimer::singleShot(0, edit, [&] {
                auto *editor = QApplication::activeModalWidget();
                auto *json = editor->findChild<QPlainTextEdit *>("xrayProfileJson");
                require(json && json->toPlainText() == QString::fromUtf8(payload), "clone opens saved JSON despite URL draft");
                require(editor->windowTitle() == "Clone Xray JSON"
                    && editor->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->text() == "Clone",
                    "English clone title and primary action are distinct");
                editor->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Cancel)->click();
            });
            clone->click();
            require(edit->isVisible() && url->text().contains("secret"), "cancel clone restores URL draft");
            buttons->button(QDialogButtonBox::Cancel)->click();
        });
        window.editProfile(window.profileList_->currentRow());
        require(window.subscriptions_.size() == 1 && window.subscriptions_[0].location == savedUrl,
            "cancel discards only the URL draft");

        JsonTranslator translator;
        require(translator.load(":/translations/ru.json"), "load Russian Xray editor labels");
        QCoreApplication::installTranslator(&translator);
        QTimer::singleShot(0, &window, [&] {
            auto *edit = QApplication::activeModalWidget();
            edit->findChild<QLineEdit *>("subscriptionEditUrl")->setText("https://subscription.invalid/draft");
            QTimer::singleShot(0, edit, [&] {
                auto *editor = QApplication::activeModalWidget();
                auto *json = editor->findChild<QPlainTextEdit *>("xrayProfileJson");
                auto draft = json->toPlainText();
                draft.replace("Saved object", "Cloned object");
                json->setPlainText(draft);
                auto *submit = editor->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save);
                require(editor->windowTitle() == QStringLiteral("Клонирование Xray JSON")
                    && submit->text() == QStringLiteral("Клонировать"), "Russian clone title and primary action");
                submit->click();
            });
            edit->findChild<QToolButton *>("cloneSubscription")->click();
        });
        window.editProfile(window.profileList_->currentRow());
        ProfileStore reopened(root.filePath("profiles"));
        const auto stored = reopened.loadSubscriptions();
        require(stored.size() == 2 && stored[0].location == savedUrl && stored[0].payload == payload
            && stored[0].remote && stored[0].refresh == scheduled.refresh
            && !stored[1].remote && stored[1].location.isEmpty() && stored[1].refresh == SubscriptionRefresh{}
            && stored[1].entries[0].toObject().value("remarks") == "Cloned object",
            "edited clone is an independent local source across reload");
        QByteArray updated = stored[1].payload;
        updated.replace("Cloned object", "Edited object");
        editLocalXrayClone(window, stored[1], updated);
        const auto edited = reopened.loadSubscriptions();
        require(edited.size() == 2 && edited[0].payload == payload && edited[0].location == savedUrl
            && edited[1].payload == updated && edited[1].name == "Edited clone"
            && !edited[1].remote && edited[1].location.isEmpty() && edited[1].single && edited[1].selected == 0,
            "standalone clone edits persist exact bytes in the same source");
        const QString indexPath = root.filePath("subscriptions.json");
        QFile index(indexPath);
        require(index.open(QIODevice::ReadOnly), "read saved schedule index");
        auto savedIndex = QJsonDocument::fromJson(index.readAll()).object();
        index.close();
        auto savedSources = savedIndex.value("sources").toArray();
        auto savedSource = savedSources.first().toObject();
        require(!savedSources.at(1).toObject().contains("refresh"), "local clone has no schedule on disk");
        for (const auto &refresh : {QJsonObject{}, QJsonObject{{"intervalHours", 99}}}) {
            if (refresh.isEmpty()) savedSource.remove("refresh");
            else savedSource.insert("refresh", refresh);
            savedSources[0] = savedSource;
            savedIndex["sources"] = savedSources;
            require(ProfileStore::writeConfig(indexPath, QJsonDocument(savedIndex).toJson()),
                "write legacy or unsupported schedule fixture");
            const auto compatible = reopened.loadSubscriptions().at(0);
            require(compatible.refresh == SubscriptionRefresh{} && compatible.payload == payload
                && compatible.selected == 0 && compatible.location == savedUrl,
                "legacy and unsupported schedules open in Manual with the profile intact");
        }
        QCoreApplication::removeTranslator(&translator);
    }

    static void xrayHttpsRedirects() {
        require(XraySubscription::sameHttpsOrigin(QUrl("https://EXAMPLE.invalid/a"),
            QUrl("https://example.invalid:443/b")), "default port and host case normalize");
        const QDir fixture(qEnvironmentVariable("BIMERON_REDIRECT_FIXTURE"));
        const auto origins = qEnvironmentVariable("BIMERON_REDIRECT_ORIGINS").split(' ');
        require(origins.size() == 3, "start through xray_redirect_fixture.py");
        const auto read = [](const QString &path) {
            QFile file(path);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
        };
        const auto hits = [&] { return read(fixture.filePath("hits")); };
        const auto count = [&](int origin) {
            return hits().count(QByteArray::number(QUrl(origins[origin]).port()) + " /");
        };
        const QJsonObject first{{"remarks", "First"}, {"outbounds", QJsonArray{fixtureVlessOutbound()}}};
        auto second = first;
        auto changedOutbound = QJsonDocument(fixtureVlessOutbound()).toJson();
        changedOutbound.replace("192.0.2.1", "192.0.2.27");
        second["outbounds"] = QJsonArray{QJsonDocument::fromJson(changedOutbound).object()};
        auto body = [&](const QJsonObject &object) {
            require(ProfileStore::writeConfig(fixture.filePath("body"), QJsonDocument(object).toJson()), "write test body");
        };
        QTemporaryDir root;
        MainWindow window;
        window.store_ = ProfileStore(root.filePath("profiles"));
        window.subscriptions_.clear();
        window.show();
        const auto source = origins[0] + "/relative?secret=MARKER";
        body(first);
        QString error;
        require(window.importSubscription(source, true, "Redirects", {}, &error), "import via relative redirect");
        body(second);
        bool done = false, cancelled = false;
        auto start = [&](QString url, QWidget *owner) {
            done = cancelled = false;
            error.clear();
            require(window.startSubscriptionUpdate(0, url, owner,
                [&](const QString &failure, bool, bool, bool stopped) { done = true; error = failure; cancelled = stopped; })
                == MainWindow::SubscriptionUpdateStart::Started, "start redirect update");
        };
        auto finish = [&] { require(waitFor([&] { return done; }, 24000), "download completed"); };
        const auto original = window.subscriptions_[0];
        window.xrayStartIdentity_ = {"active-record", "test-instance", original.runtimeId, original.payload, first, 0};
        start(source, nullptr);
        finish();
        require(error.isEmpty() && !cancelled && window.store_.loadSubscriptions()[0].entries.first() == second
            && window.subscriptions_[0].location == source, "automatic upstream replacement preserves source");
        require(window.xrayStartIdentity_.payload == original.payload && window.xrayStartIdentity_.entry == first,
            "background replacement preserves active record");
        body(first);
        start(source, &window);
        finish();
        require(!cancelled && error.isEmpty() && window.store_.loadSubscriptions()[0].entries.first() == first
            && window.xrayStartIdentity_.payload == original.payload, "manual same-origin update needs no trust prompt");
        auto sources = window.subscriptions_;
        const auto cross = origins[0] + "/cross?secret=MARKER";
        sources[0].location = cross;
        sources[0].refresh.setInterval(1, QDateTime::currentDateTimeUtc());
        sources[0].refresh.nextDue = QDateTime::currentDateTimeUtc().addSecs(-5);
        require(window.saveSubscriptions(sources), "schedule cross-origin source");
        const auto index = root.filePath("subscriptions.json");
        const auto before = read(index);
        require(!before.isEmpty(), "read protected index");
        require(waitFor([&] { return window.pendingSubscriptionConsent_.contains(sources[0].runtimeId); }),
            "background waits for manual consent");
        const auto originalCount = count(0);
        window.runScheduledSubscriptionRefresh();
        require(!window.subscriptionUpdate_ && count(0) == originalCount && count(1) == 0
            && read(index) == before, "background leaves recipient, snapshot and schedule untouched");
        auto answer = [&](int from, int to, QMessageBox::StandardButton choice) {
            QMessageBox *box = nullptr;
            require(waitFor([&] {
                box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                return box && box->isVisible() && (box->text().contains(origins[to]) || box->text().contains(
                        QString(origins[to]).replace("localhost", "127.0.0.1")));
            }), "expected origin prompt");
            require(box->text().contains(origins[from]) && !box->text().contains("MARKER")
                && !box->text().contains("/body") && !box->text().contains("/next"), "origin-only prompt");
            box->button(choice)->click();
        };
        start(cross, &window);
        answer(0, 1, QMessageBox::No);
        finish();
        require(cancelled && count(1) == 0 && read(index) == before, "decline before request or write");
        for (bool closeWindow : {false, true}) {
            start(cross, &window);
            QMessageBox *box = nullptr;
            require(waitFor([&] {
                box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                return box && box->isVisible();
            }), "wait for cancellable prompt");
            if (closeWindow) box->close();
            else {
                QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
                QApplication::sendEvent(box, &escape);
            }
            finish();
            require(cancelled && count(1) == 0 && before == read(index), "window close and Escape retain state");
        }
        start(cross, &window);
        answer(0, 1, QMessageBox::Yes);
        answer(1, 2, QMessageBox::No);
        finish();
        require(cancelled && count(1) == 1 && count(2) == 0 && read(index) == before, "each hop needs consent");
        body(first);
        start(cross, &window);
        answer(0, 1, QMessageBox::Yes);
        answer(1, 2, QMessageBox::Yes);
        finish();
        const auto saved = window.store_.loadSubscriptions().first();
        require(!cancelled && error.isEmpty() && saved.entries.first() == first && saved.location == cross
            && saved.refresh.nextDue > QDateTime::currentDateTimeUtc() && count(2) == 1, "commit validated snapshot");
        const auto after = read(index);
        for (const auto path : {"/loop", "/downgrade", "/userinfo", "/fragment"}) {
            const int initial = count(0);
            start(origins[0] + path, &window);
            finish();
            require(!error.isEmpty() && !error.contains("MARKER") && read(index) == after &&
                count(0) - initial == (QString(path) == "/loop" ? 6 : 1), "reject unsafe or excessive redirects");
        }
        start(origins[0] + "/badcert", &window);
        answer(0, 1, QMessageBox::Yes);
        finish();
        require(!error.isEmpty() && count(1) == 2 && read(index) == after,
            "TLS hostname failure prevents an HTTP request");
        body(QJsonObject{});
        start(cross, &window);
        answer(0, 1, QMessageBox::Yes);
        answer(1, 2, QMessageBox::Yes);
        finish();
        require(!error.isEmpty() && read(index) == after, "invalid body after approval leaves index intact");
        QLockFile lock(root.filePath("subscriptions.json.lock"));
        require(lock.tryLock(0), "lock index for write failure");
        body(second);
        start(cross, &window);
        answer(0, 1, QMessageBox::Yes);
        answer(1, 2, QMessageBox::Yes);
        finish();
        lock.unlock();
        require(!error.isEmpty() && read(index) == after && window.subscriptions_[0].entries.first() == first,
            "failed atomic write retains snapshot");
        body(second);
        start(cross, &window);
        require(waitFor([&] { return qobject_cast<QMessageBox *>(QApplication::activeModalWidget()); }),
            "wait for consent before changing the source");
        const int beforeStale = count(1);
        sources = window.subscriptions_;
        sources[0].location = source;
        require(window.saveSubscriptions(sources), "save competing source edit");
        const auto winning = read(index);
        answer(0, 1, QMessageBox::Yes);
        finish();
        require(cancelled && count(1) == beforeStale && winning == read(index), "stale approval makes no request");
        start(origins[0] + "/slow1", &window);
        finish();
        require(error.contains("timed out") && winning == read(index), "deadline covers both slow hops");
        require(ProfileStore::writeConfig(fixture.filePath("body"), QByteArray(XraySubscription::MaxBytes + 1, 'x')),
            "prepare oversized fixture");
        start(source, &window);
        finish();
        require(error.contains("4 MiB") && winning == read(index), "redirect preserves size limit");
        body(second);
        sources = window.subscriptions_;
        sources[0].location = cross;
        sources[0].refresh.nextDue = QDateTime::currentDateTimeUtc().addSecs(-10);
        auto other = sources[0];
        other.runtimeId = QUuid::createUuid();
        other.name = "Other";
        other.location = source;
        other.refresh.nextDue = QDateTime::currentDateTimeUtc().addSecs(-5);
        sources.append(other);
        require(window.saveSubscriptions(sources), "schedule two independent sources");
        window.rebuildSubscriptionRows();
        require(waitFor([&] { return window.subscriptions_[1].entries.first() == second; }, 26000),
            "second subscription refreshes while first waits");
        require(window.subscriptions_[0].refresh == sources[0].refresh &&
            window.subscriptions_[0].entries == sources[0].entries, "waiting subscription remains unchanged");
        auto group = window.subscriptions_[0];
        group.location = source;
        group.refresh = {};
        group.single = false;
        group.entries = QJsonArray{first, second};
        group.selected = 0;
        group.payload = QJsonDocument(group.entries).toJson();
        group.diagnostics = {QString{}, QString{}};
        for (const auto &entries : {QJsonArray{second, first}, QJsonArray{second}, QJsonArray{first, first}}) {
            require(window.saveSubscriptions({group}), "seed selected array");
            window.rebuildSubscriptionRows();
            require(ProfileStore::writeConfig(fixture.filePath("body"), QJsonDocument(entries).toJson()), "serve array");
            start(source, nullptr);
            finish();
            const auto updated = window.store_.loadSubscriptions().first();
            require(error.isEmpty() && updated.entries == entries && updated.selected ==
                (entries.size() == 2 && entries.first() == second ? 1 : -1), "array requires a unique usable match");
        }
        require(!hits().contains("True"), "all requests omit Referer");
    }

    static void xrayManagedHttps() {
        const QString url = qEnvironmentVariable("BIMERON_XRAY_HTTPS_FIXTURE_URL");
        if (url.isEmpty()) return;
        const QString response = qEnvironmentVariable("BIMERON_XRAY_HTTPS_FIXTURE_BODY");
        require(!response.isEmpty(), "managed HTTPS fixture response path");
        QTemporaryDir root;
        require(root.isValid(), "temporary managed HTTPS store");
        MainWindow window;
        window.store_ = ProfileStore(root.filePath("profiles"));
        window.subscriptions_.clear();
        const QJsonObject first{{"remarks", "First"}, {"outbounds", QJsonArray{fixtureVlessOutbound()}}};
        QJsonObject second = first;
        second["remarks"] = "Second";
        const auto writeResponse = [&](const QJsonArray &entries) {
            require(ProfileStore::writeConfig(response, QJsonDocument(entries).toJson()), "write managed HTTPS response");
        };
        const auto respond = [&](QMessageBox::StandardButton choice) {
            auto *timer = new QTimer(&window);
            QObject::connect(timer, &QTimer::timeout, &window, [timer, choice] {
                auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                if (!box) return;
                timer->stop();
                timer->deleteLater();
                require(box->button(choice), "managed HTTPS result dialog");
                box->button(choice)->click();
            });
            timer->start(10);
        };
        window.show();
        writeResponse(QJsonArray{first, second});
        respond(QMessageBox::Yes);
        require(window.importSubscription(url, true, "Managed HTTPS"), "import over verified loopback HTTPS");
        requireNewGroupSelected(window);
        window.openListButton_->click();
        window.subscriptionList_->setCurrentRow(1);
        window.closeSubscription();

        writeResponse(QJsonArray{second, first});
        window.refreshSubscription(0);
        require(window.subscriptionUpdate_ && window.subscriptions_[0].selected == 1,
            "manual refresh returns before the HTTPS snapshot is applied");
        require(waitFor([&] { return !window.subscriptionUpdate_; }, 26000)
            && window.subscriptions_[0].selected == 0, "HTTPS refresh keeps the unique exact match after reordering");
        ProfileStore reopened(root.filePath("profiles"));
        QString error;
        const auto saved = reopened.loadSubscriptions(&error);
        require(error.isEmpty() && saved.size() == 1 && saved[0].remote && saved[0].location == url
            && saved[0].selected == 0 && saved[0].entries[0] == second, "HTTPS source and selection survive reopen");

        require(ProfileStore::writeConfig(response, "{}"), "write malformed managed response");
        respond(QMessageBox::Ok);
        window.refreshSubscription(0);
        require(waitFor([&] { return !window.subscriptionUpdate_; }, 26000), "invalid HTTPS refresh finishes");
        require(window.subscriptions_[0].entries == saved[0].entries && window.subscriptions_[0].selected == 0,
            "invalid HTTPS refresh keeps the saved list and selection");
        writeResponse(QJsonArray{second, second});
        respond(QMessageBox::Ok);
        window.refreshSubscription(0);
        require(waitFor([&] { return !window.subscriptionUpdate_; }, 26000), "ambiguous HTTPS refresh finishes");
        require(window.subscriptions_[0].selected == -1, "ambiguous HTTPS refresh requires another choice");

        window.openSubscription(0);
        window.subscriptionList_->setCurrentRow(0);
        window.closeSubscription();
        const QString replacedUrl = url + "?replacement=1";
        const auto editUrl = [&](const QString &location, int hours, bool expectError) {
            QTimer::singleShot(0, &window, [&] {
                auto *edit = QApplication::activeModalWidget();
                auto *field = edit->findChild<QLineEdit *>("subscriptionEditUrl");
                auto *buttons = edit->findChild<QDialogButtonBox *>();
                field->setText(location);
                auto *interval = edit->findChild<QComboBox *>("subscriptionRefreshInterval");
                interval->setCurrentIndex(interval->findData(hours));
                buttons->button(QDialogButtonBox::Save)->click();
                if (expectError) {
                    require(waitFor([&] { return !window.subscriptionUpdate_; }, 26000), "HTTPS URL edit finishes");
                    auto *error = edit->findChild<QLabel *>("subscriptionEditError");
                    require(error->isVisible() && field->text() == location, "failed HTTPS edit keeps draft and displays feedback");
                    buttons->button(QDialogButtonBox::Cancel)->click();
                }
            });
            window.editProfile(window.profileList_->currentRow());
        };
        writeResponse(QJsonArray{first, second});
        editUrl(replacedUrl, 6, false);
        const auto replaced = reopened.loadSubscriptions();
        require(replaced.size() == 1 && replaced[0].location == replacedUrl
            && replaced[0].entries == QJsonArray{first, second} && replaced[0].selected == 1
            && replaced[0].refresh.intervalHours == 6 && replaced[0].refresh.lastSuccess.isValid()
            && replaced[0].refresh.nextDue == replaced[0].refresh.lastSuccess.addSecs(6 * 3600),
            "new HTTPS location, validated snapshot, unique selection and schedule commit together");
        require(ProfileStore::writeConfig(response, QJsonDocument(first).toJson()), "write valid object response");
        editUrl(url, 24, true);
        const auto retained = reopened.loadSubscriptions();
        require(retained.size() == 1 && retained[0].location == replacedUrl
            && retained[0].payload == replaced[0].payload && retained[0].selected == 1
            && retained[0].refresh == replaced[0].refresh,
            "shape mismatch retains saved location, snapshot and selection");
        writeResponse(QJsonArray{second, first});
        QLockFile lock(root.filePath("subscriptions.json.lock"));
        require(lock.tryLock(0), "lock source index during HTTPS edit");
        editUrl(url, 24, true);
        lock.unlock();
        const auto afterWriteFailure = reopened.loadSubscriptions();
        require(afterWriteFailure.size() == 1 && afterWriteFailure[0].location == replacedUrl
            && afterWriteFailure[0].payload == replaced[0].payload && afterWriteFailure[0].refresh == replaced[0].refresh
            && window.subscriptions_[0].location == replacedUrl && window.subscriptions_[0].payload == replaced[0].payload,
            "store failure retains saved and live location and payload");

        QTimer::singleShot(0, &window, [&] {
            auto *edit = QApplication::activeModalWidget();
            QTimer::singleShot(0, edit, [&] {
                auto *editor = QApplication::activeModalWidget();
                auto *json = editor->findChild<QPlainTextEdit *>("xrayProfileJson");
                require(json && json->toPlainText() == QString::fromUtf8(replaced[0].payload),
                    "group clone editor receives all saved entries in order");
                respond(QMessageBox::Yes);
                editor->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
            });
            edit->findChild<QToolButton *>("cloneSubscription")->click();
        });
        window.editProfile(window.profileList_->currentRow());
        const auto cloned = reopened.loadSubscriptions();
        require(cloned.size() == 2 && cloned[0].location == replacedUrl && cloned[0].payload == replaced[0].payload
            && !cloned[1].remote && cloned[1].location.isEmpty() && !cloned[1].single
            && cloned[1].payload == replaced[0].payload && cloned[1].refresh == SubscriptionRefresh{}, "unchanged group clone keeps full saved payload locally");
        window.openSubscription(1);
        window.subscriptionList_->setCurrentRow(1);
        window.closeSubscription();
        const auto selectedClone = reopened.loadSubscriptions().at(1);
        const auto updated = QJsonDocument(QJsonArray{second, first}).toJson();
        editLocalXrayClone(window, selectedClone, updated);
        const auto edited = reopened.loadSubscriptions();
        require(edited.size() == 2 && edited[0].payload == replaced[0].payload && edited[0].location == replacedUrl
            && edited[1].payload == updated && edited[1].name == "Edited clone"
            && !edited[1].remote && edited[1].location.isEmpty() && !edited[1].single && edited[1].selected == 0,
            "group clone edits persist exact bytes and restore the unique selected entry");

        require(ProfileStore::writeConfig(response, QJsonDocument(first).toJson()), "write standalone HTTPS response");
        require(window.importSubscription(url, true, "Standalone HTTPS"), "import standalone HTTPS object");
        const auto updatedObject = QJsonDocument(second).toJson();
        require(ProfileStore::writeConfig(response, updatedObject), "write updated standalone HTTPS response");
        QTimer::singleShot(0, &window, [&] {
            auto *edit = QApplication::activeModalWidget();
            auto *interval = edit->findChild<QComboBox *>("subscriptionRefreshInterval");
            require(interval && interval->isEnabled() && interval->count() == 4 && interval->currentIndex() == 0,
                "HTTPS editor displays Manual by default");
            auto *field = edit->findChild<QLineEdit *>("subscriptionEditUrl");
            auto *refresh = edit->findChild<QPushButton *>("refreshSubscriptionNow");
            require(refresh && refresh->isEnabled(), "saved object can refresh from its editor");
            field->setText(replacedUrl);
            require(!refresh->isEnabled(), "a URL draft cannot refresh the saved source");
            field->setText(url);
            refresh->click();
            require(waitFor([&] { return !window.subscriptionUpdate_; }, 26000), "editor refresh finishes");
            edit->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Cancel)->click();
        });
        window.editSubscription(2);
        const auto afterObjectRefresh = reopened.loadSubscriptions().at(2);
        require(afterObjectRefresh.payload == updatedObject && afterObjectRefresh.refresh.lastSuccess.isValid(),
            "standalone refresh commits updated bytes and the success timestamp");
        auto withDelay = window.subscriptions_;
        auto &schedule = withDelay[2].refresh;
        schedule.setInterval(1, schedule.lastSuccess);
        schedule.lastSuccess = schedule.lastSuccess.addDays(-1);
        schedule.retryDelaySeconds = 60;
        require(window.saveSubscriptions(withDelay) && reopened.loadSubscriptions().at(2).refresh == schedule,
            "scheduled source retains its delay and timestamps across reload");
        respond(QMessageBox::Ok);
        window.refreshSubscription(2);
        require(waitFor([&] { return !window.subscriptionUpdate_; }, 26000), "identical HTTPS refresh finishes");
        const auto unchangedObject = reopened.loadSubscriptions().at(2);
        require(unchangedObject.payload == updatedObject && unchangedObject.refresh.intervalHours == 1
            && unchangedObject.refresh.lastSuccess > schedule.lastSuccess && unchangedObject.refresh.retryDelaySeconds == 0
            && unchangedObject.refresh.nextDue == unchangedObject.refresh.lastSuccess.addSecs(3600),
            "identical HTTPS response records success and clears delay");
        writeResponse(QJsonArray{first});
        respond(QMessageBox::Ok);
        window.refreshSubscription(2);
        require(waitFor([&] { return !window.subscriptionUpdate_; }, 26000), "standalone HTTPS refresh finishes");
        const auto retainedObject = reopened.loadSubscriptions().at(2);
        require(retainedObject.single && retainedObject.selected == 0 && retainedObject.payload == updatedObject
            && retainedObject.refresh == unchangedObject.refresh && window.subscriptions_[2].payload == updatedObject,
            "array response preserves the saved object and schedule");

        require(ProfileStore::writeConfig(response, QJsonDocument(first).toJson()), "write background object response");
        window.profileList_->setCurrentRow(0);
        window.profileList_->setFocus();
        const auto heldRow = window.profileList_->currentItem();
        const auto heldFocus = QApplication::focusWidget();
        window.validationExecutable_ = window.xrayCliExecutable_ = QCoreApplication::applicationFilePath();
        window.xrayCliSourceSyntax_ = true;
        bool backgroundFinished = false;
        window.startSubscriptionUpdate(2, url, nullptr, [&](const QString &failure, bool changed, bool selectionLost, bool cancelled) {
            require(failure.isEmpty() && changed && !selectionLost && !cancelled && !window.subscriptionUpdate_,
                "background refresh succeeds and releases its slot before notifying the caller");
            backgroundFinished = true;
        });
        require(window.subscriptionUpdate_ && !QApplication::activeModalWidget(), "background refresh is silent");
        require(waitFor([&] {
            const auto *job = window.subscriptionUpdate_;
            const auto *process = job ? job->findChild<QProcess *>() : nullptr;
            return process && process->state() == QProcess::Running;
        }, 26000) && !backgroundFinished && window.subscriptions_[2].payload == updatedObject,
            "event processing continues while Core validates the candidate");
        require(waitFor([&] { return backgroundFinished; }, 26000)
            && window.profileList_->currentItem() == heldRow && QApplication::focusWidget() == heldFocus
            && reopened.loadSubscriptions().at(2).entries.first() == first,
            "background refresh persists without moving focus or selection");

        require(ProfileStore::writeConfig(response, updatedObject), "write canceled object response");
        window.refreshSubscription(2);
        auto *progress = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        require(progress && progress->findChild<QProgressBar *>("subscriptionDownloadProgress"), "manual refresh exposes Cancel");
        progress->reject();
        require(!window.subscriptionUpdate_ && reopened.loadSubscriptions().at(2).entries.first() == first,
            "canceling refresh preserves the previous snapshot");

        using Start = MainWindow::SubscriptionUpdateStart;
        int available = 0;
        QObject::connect(&window, &MainWindow::subscriptionUpdateAvailable, &window, [&] { ++available; });
        bool cancelled = false;
        const auto expectCancellation = [&](const QString &failure, bool changed, bool selectionLost, bool stopped) {
            require(failure.isEmpty() && !changed && !selectionLost && stopped && !window.subscriptionUpdate_,
                "cancelled updates release the slot and do not report errors");
            cancelled = true;
        };
        require(window.startSubscriptionUpdate(2, url, nullptr, expectCancellation) == Start::Started,
            "background refresh reserves the slot");
        const auto *job = window.subscriptionUpdate_;
        require(window.startSubscriptionUpdate(2, url, nullptr, {}) == Start::Deferred
            && window.startSubscriptionUpdate(0, window.subscriptions_[0].location, &window, {}) == Start::Deferred,
            "duplicate background requests and unrelated manual requests are deferred");
        bool manualCancelled = false;
        require(window.startSubscriptionUpdate(2, url, &window,
            [&](const QString &failure, bool changed, bool selectionLost, bool stopped) {
                expectCancellation(failure, changed, selectionLost, stopped);
                manualCancelled = true;
            }) == Start::Joined && window.subscriptionUpdate_ == job,
            "manual refresh joins the existing request");
        progress = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        require(progress, "joined refresh exposes progress");
        progress->reject();
        require(cancelled && manualCancelled && available == 1, "cancelling a joined refresh notifies both callers once");

        cancelled = false;
        require(window.startSubscriptionUpdate(2, url, nullptr, expectCancellation) == Start::Started,
            "start a refresh before editing");
        QTimer::singleShot(0, &window, [&] {
            require(cancelled && window.startSubscriptionUpdate(2, url, nullptr, {}) == Start::Deferred,
                "opening the source editor cancels its existing request and defers automatic dispatch");
            qobject_cast<QDialog *>(QApplication::activeModalWidget())->reject();
        });
        window.editSubscription(2);
        require(available == 3 && !window.subscriptionEditorOpen_, "closing the editor signals availability");

        require(ProfileStore::writeConfig(response, updatedObject), "write a valid response for stale requests");
        const auto assertStale = [&](auto change) {
            cancelled = false;
            require(window.startSubscriptionUpdate(2, window.subscriptions_[2].location, nullptr, expectCancellation)
                == Start::Started, "start a request before the source changes");
            auto sources = window.subscriptions_;
            change(sources);
            require(window.saveSubscriptions(sources), "persist the source change before the pending reply");
            require(waitFor([&] { return cancelled; }, 26000), "stale completion is discarded");
            const auto persisted = reopened.loadSubscriptions();
            require(persisted.size() == sources.size() && (sources.size() < 3
                || (persisted[2].location == sources[2].location && persisted[2].refresh == sources[2].refresh
                    && persisted[2].payload == sources[2].payload)),
                "stale completion leaves the latest settings and snapshot intact");
        };
        assertStale([](auto &sources) { sources[2].refresh.setInterval(0, QDateTime::currentDateTimeUtc()); });
        assertStale([&](auto &sources) { sources[2].location = replacedUrl; });
        require(ProfileStore::writeConfig(response, "{}"), "write an invalid response for the removed source");
        assertStale([](auto &sources) { sources.removeAt(2); });
        window.rebuildSubscriptionRows();

        writeResponse(QJsonArray{second, first});
        window.openSubscription(0);
        bool groupFinished = false;
        require(window.startSubscriptionUpdate(0, replacedUrl, nullptr,
            [&](const QString &failure, bool changed, bool selectionLost, bool stopped) {
                require(failure.isEmpty() && changed && !selectionLost && !stopped, "open group refresh succeeds");
                groupFinished = true;
            }) == Start::Started, "start a background update while the group is open");
        window.subscriptionList_->setCurrentRow(0);
        const auto groupFocus = QApplication::focusWidget();
        require(waitFor([&] { return groupFinished; }, 26000)
            && window.openSubscription_ == 0 && window.subscriptionList_->isVisible()
            && window.subscriptionList_->currentRow() == 1 && QApplication::focusWidget() == groupFocus
            && reopened.loadSubscriptions()[0].selected == 1,
            "refresh matches the latest selection and keeps the open group and focus");

        writeResponse(QJsonArray{first, second});
        require(window.startSubscriptionUpdate(0, replacedUrl, nullptr,
            [](const QString &, bool, bool, bool) { require(false, "shutdown suppresses refresh callbacks"); })
            == Start::Started && waitFor([&] {
                const auto *running = window.subscriptionUpdate_;
                const auto *process = running ? running->findChild<QProcess *>() : nullptr;
                return process && process->state() == QProcess::Running;
            }, 26000), "start Core validation before shutdown");
        const int beforeShutdown = available;
        window.quitRequested_ = true;
        window.finishSubscriptionUpdate();
        require(!window.subscriptionUpdate_ && available == beforeShutdown
            && reopened.loadSubscriptions()[0].entries == QJsonArray{second, first},
            "shutdown cancels validation without scheduling work or replacing the snapshot");
        xrayScheduledHttps(url, response, first);
    }

    static void xrayScheduledHttps(const QString &url, const QString &response, const QJsonObject &entry) {
        QTemporaryDir root;
        require(root.isValid(), "temporary scheduled HTTPS store");
        const auto entries = QJsonArray{entry};
        const auto payload = QJsonDocument(entries).toJson();
        const auto now = QDateTime::currentDateTimeUtc();
        QList<Subscription> fixtures;
        for (int row = 0; row < 4; ++row) {
            Subscription source;
            source.name = QString::number(row);
            source.location = url + "?source=" + source.name;
            source.remote = true;
            source.entries = entries;
            source.payload = payload;
            source.selected = 0;
            source.refresh.setInterval(row == 3 ? 0 : 1, now);
            fixtures.append(source);
        }
        fixtures[0].refresh.nextDue = now.addSecs(-10);
        fixtures[1].refresh.nextDue = now.addSecs(-20);
        const QString profileRoot = root.filePath("profiles");
        ProfileStore disk(profileRoot);
        require(disk.saveSubscriptions(fixtures), "persist schedules before startup");
        require(ProfileStore::writeConfig(response, "{}"), "serve invalid scheduled HTTPS response");

        const auto previousRoot = qgetenv("BIMERON_VISUAL_CHECK_PROFILE_ROOT");
        qputenv("BIMERON_VISUAL_CHECK_PROFILE_ROOT", profileRoot.toUtf8());
        MainWindow scheduler;
        if (previousRoot.isNull()) qunsetenv("BIMERON_VISUAL_CHECK_PROFILE_ROOT");
        else qputenv("BIMERON_VISUAL_CHECK_PROFILE_ROOT", previousRoot);

        const auto &sources = scheduler.subscriptions_;
        QTimer::singleShot(0, &scheduler, [&] {
            require(waitFor([&] { return !scheduler.subscriptionRefreshTimer_->isActive(); })
                && !scheduler.subscriptionUpdate_ && sources[1].refresh == fixtures[1].refresh,
                "an overdue request waits for the editor without polling or increasing the retry delay");
            qobject_cast<QDialog *>(QApplication::activeModalWidget())->reject();
        });
        scheduler.editSubscription(1);
        constexpr int refreshTimeout = 26000;
        require(waitFor([&] { return sources[1].refresh.retryDelaySeconds == 300; }, refreshTimeout)
            && waitFor([&] { return sources[0].refresh.retryDelaySeconds == 300; }, refreshTimeout),
            "closing the editor releases each overdue startup request within its refresh budget");
        const auto saved = disk.loadSubscriptions();
        require(saved[1].refresh.retryDelaySeconds == 300 && saved[1].refresh.nextDue <= saved[0].refresh.nextDue,
            "the earliest deadline retries first");
        require(saved[0].payload == payload && saved[0].selected == 0 && saved[1].payload == payload
            && saved[1].selected == 0 && saved[2].refresh == fixtures[2].refresh && saved[3].refresh == SubscriptionRefresh{},
            "failed refresh retains snapshots and selections while future and manual sources wait");

        const auto makeDue = [&] {
            auto due = sources;
            due[0].refresh.nextDue = QDateTime::currentDateTimeUtc().addSecs(-1);
            require(scheduler.saveSubscriptions(due), "advance scheduled retry fixture");
        };
        for (const int delay : {900, 1800, 3600}) {
            makeDue();
            require(waitFor([&] { return sources[0].refresh.retryDelaySeconds == delay; }, refreshTimeout)
                && disk.loadSubscriptions()[0].refresh == sources[0].refresh,
                "automatic retry escalates and survives reload");
        }

        makeDue();
        const auto overdue = disk.loadSubscriptions()[0].refresh;
        QLockFile lock(root.filePath("subscriptions.json.lock"));
        require(lock.tryLock(0), "lock store during automatic retry");
        require(waitFor([&] { return sources[0].refresh.nextDue > now; }, refreshTimeout)
            && sources[0].refresh.retryDelaySeconds == 3600 && disk.loadSubscriptions()[0].refresh == overdue,
            "failed retry write keeps the bounded delay in memory and the old deadline on disk");
        lock.unlock();
        require(waitFor([&] {
            return !scheduler.subscriptionUpdate_ && scheduler.subscriptionRefreshTimer_->remainingTime() > 1000;
        }), "the in-memory deadline prevents an immediate retry");

        require(ProfileStore::writeConfig(response, payload), "serve identical valid scheduled HTTPS response");
        makeDue();
        require(waitFor([&] { return sources[0].refresh.lastSuccess.isValid(); }, refreshTimeout),
            "scheduled refresh recovers with an identical valid response");
        const auto recovered = disk.loadSubscriptions()[0];
        require(recovered.refresh.retryDelaySeconds == 0
            && recovered.refresh.nextDue == recovered.refresh.lastSuccess.addSecs(3600)
            && recovered.payload == payload && recovered.selected == 0,
            "recovery persists the normal interval and preserves the selected snapshot");

        makeDue();
        const auto beforeCancellation = sources[0].refresh;
        require(waitFor([&] { return scheduler.subscriptionUpdate_; }), "start an overdue request before editing");
        QTimer::singleShot(0, &scheduler, [&] {
            require(!scheduler.subscriptionUpdate_ && scheduler.subscriptionRefreshTimer_->remainingTime() > 0,
                "opening the editor cancels the request and leaves a short delay");
            qobject_cast<QDialog *>(QApplication::activeModalWidget())->reject();
        });
        scheduler.editSubscription(0);
        require(!scheduler.subscriptionUpdate_ && scheduler.subscriptionRefreshTimer_->remainingTime() > 0
            && sources[0].refresh == beforeCancellation,
            "closing the editor preserves the cancellation delay and saved retry state");

        scheduler.quitRequested_ = true;
        scheduler.subscriptionRefreshTimer_->stop();
        scheduler.runScheduledSubscriptionRefresh();
        emit scheduler.subscriptionUpdateAvailable();
        require(!scheduler.subscriptionUpdate_ && !scheduler.subscriptionRefreshTimer_->isActive()
            && disk.loadSubscriptions()[0].refresh == beforeCancellation,
            "shutdown prevents a due refresh from restarting");
    }

    static void profileEditorInlineFlag() {
        const QString encoded = "%F0%9F%87%B7%F0%9F%87%BA Encoded%20Profile";
        ProfileEditorDialog dialog("[Profile]\nName = " + encoded
            + "\n\n[AccessKey]\nSOCKS5 = socks5://192.0.2.1:1080\n\n[Interface]\nMode = proxy\n",
            QJsonObject{{"proxy", true}});
        dialog.show();
        QApplication::processEvents();
        auto *name = dialog.findChild<ProfileNameEdit *>("profileName");
        auto *mode = dialog.findChild<QComboBox *>("profileMode");
        require(name && mode && name->parentWidget() == mode->parentWidget()
            && mode->geometry().top() - name->geometry().bottom() < 4 * name->height(),
            "ordinary profile controls remain at the top of the general tab");
        require(name->text() == QStringLiteral("🇷🇺 Encoded Profile")
            && name->toPlainText().front() == QChar::ObjectReplacementCharacter
            && dialog.savedConfigText().contains("Name = " + encoded), "encoded name stays untouched");
        auto cursor = name->textCursor();
        cursor.setPosition(0);
        cursor.movePosition(QTextCursor::Right, QTextCursor::KeepAnchor);
        name->setTextCursor(cursor);
        name->copy();
        require(QApplication::clipboard()->text() == QStringLiteral("🇷🇺"), "copy returns one Unicode flag");
        QKeyEvent remove(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
        QApplication::sendEvent(name, &remove);
        if (name->text().startsWith(' ')) {
            QKeyEvent space(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
            QApplication::sendEvent(name, &space);
        }
        require(dialog.savedConfigText().contains("Name = Encoded Profile"), "delete removes the whole flag");
        QApplication::clipboard()->setText(QStringLiteral("🇪🇺 "));
        name->paste();
        require(name->text() == QStringLiteral("🇪🇺 Encoded Profile")
            && name->toPlainText().front() == QChar::ObjectReplacementCharacter,
            "paste renders the replacement emoji inline");
        const auto saved = dialog.savedConfigText();
        require(saved.contains(QStringLiteral("Name = 🇪🇺 Encoded Profile")), "replacement saves as Unicode");
        ProfileEditorDialog reopened(saved, QJsonObject{{"proxy", true}});
        require(reopened.findChild<ProfileNameEdit *>("profileName")->text() == name->text(),
            "replacement survives reopening");
    }

    static void xraySubscriptionSummaryFlags() {
        MainWindow window;
        window.core_.cancel();
        QTemporaryDir root;
        require(root.isValid(), "temporary subscription store");
        window.store_ = ProfileStore(root.filePath("profiles"));
        window.subscriptions_.clear();
        QJsonArray entries;
        const QStringList rawNames{QStringLiteral("🇪🇺 EU - Europe"), "%F0%9F%87%A9%F0%9F%87%AA Germany", "QA Synthetic Profile"};
        const QStringList displayNames{"EU - Europe", "Germany", "QA Synthetic Profile"};
        for (const auto &name : rawNames) entries.append(QJsonObject{{"remarks", name},
            {"outbounds", QJsonArray{fixtureVlessOutbound()}}});
        const int row = window.profiles_.size();
        const auto payload = QJsonDocument(entries).toJson() + "  \n";
        window.subscriptions_.append({QStringLiteral("🇪🇺 Group"), root.filePath("source.json"), false, entries, -1, payload});
        window.rebuildSubscriptionRows();
        const QSize rowSize = window.profileList_->item(row)->sizeHint();
        for (int entry = 0; entry < rawNames.size(); ++entry) {
            window.openSubscription(0);
            window.subscriptionList_->setCurrentRow(entry);
            window.closeSubscription();
            const auto *item = window.profileList_->item(row);
            require(item->text() == "Group\n" + displayNames[entry] && item->sizeHint() == rowSize,
                "Back updates the displayed source profile without changing row height");
            const auto actual = item->data(Qt::UserRole + 4).value<QIcon>();
            require(!item->data(Qt::UserRole + 3).value<QIcon>().isNull(), "group title renders its literal flag");
            require(actual.cacheKey() == ProfileFlag::fromName(rawNames[entry]).icon.cacheKey(),
                "source summary uses the selected profile's icon, including no icon");
        }
        require(window.subscriptions_[0].entries == entries, "raw names stay unchanged");
        ProfileStore reopened(root.filePath("profiles"));
        QString error;
        const auto persisted = reopened.loadSubscriptions(&error);
        require(error.isEmpty() && persisted.size() == 1 && persisted[0].selected == 2
            && persisted[0].entries == entries && persisted[0].payload == payload, "reopened store restores raw bytes and selection");
        require(window.store_.saveSubscriptions({}, &error) && !reopened.saveSubscriptions(persisted, &error),
            "a stale writer cannot restore a removed source");
    }

    static void xraySubscriptionNavigation() {
        const auto qa = ProfileFlag::fromName("QA Synthetic Profile");
        require(qa.name == "QA Synthetic Profile" && qa.icon.isNull(), "country letters remain text");
        const auto russian = ProfileFlag::fromName(QStringLiteral("🇷🇺 😎 RU Node"));
        require(russian.name == QStringLiteral("😎 RU Node") && !russian.icon.isNull(), "first emoji flag is extracted");
        const auto afterEmoji = ProfileFlag::fromName(QStringLiteral("😎 🇷🇺 RU Node"));
        require(afterEmoji.name == QStringLiteral("😎 🇷🇺 RU Node") && afterEmoji.icon.isNull(),
            "an earlier emoji blocks later flags");
        const auto multiple = ProfileFlag::fromName(QStringLiteral("Node 🇷🇺 🇷🇺 🇪🇺"));
        require(multiple.name == QStringLiteral("Node  🇷🇺 🇪🇺") && multiple.icon.cacheKey() == russian.icon.cacheKey(),
            "only the exact first flag is removed, including after text");
        const QString encoded = "%f0%9F%87%b7%F0%9F%87%BA RU%20Node";
        const auto encodedProfile = ProfileFlag::fromName(encoded);
        const auto encodedGroup = ProfileFlag::fromName(encoded, false);
        require(encodedProfile.name == "RU%20Node" && encodedProfile.icon.cacheKey() == russian.icon.cacheKey()
            && encodedGroup.name == encoded && encodedGroup.icon.isNull(), "only profiles decode the flag token");
        const auto decodedSpaces = ProfileFlag::fromName(encoded, true, true);
        require(decodedSpaces.name == "RU Node" && decodedSpaces.encoded && decodedSpaces.offset == 0
            && decodedSpaces.length == 24, "encoded extraction retains the token span and decodes display spaces");
        const auto keycap = ProfileFlag::fromName(QStringLiteral("7️⃣ 🇷🇺 RU Node"));
        require(keycap.icon.isNull(), "a preceding keycap counts as emoji");
        for (const auto &prefix : {QStringLiteral("\u00A9"), QStringLiteral("\U0001F1E6"),
                                  QStringLiteral("#\u20E3"), QStringLiteral("\U0001F1FF\U0001F1FF")}) {
            const auto literalName = prefix + QStringLiteral(" 🇷🇺 RU Node");
            const auto encodedName = prefix + ' ' + encoded;
            for (const auto &name : {literalName, encodedName}) {
                const auto flag = ProfileFlag::fromName(name);
                require(flag.name == name && flag.icon.isNull(), "only a supported first emoji flag is extracted");
            }
            const auto group = ProfileFlag::fromName(literalName, false);
            require(group.name == literalName && group.icon.isNull(), "earlier emoji also block group flags");
        }
        const auto literalGroup = ProfileFlag::fromName(encoded + QStringLiteral(" 🇷🇺"), false);
        require(literalGroup.name == encoded && literalGroup.icon.cacheKey() == russian.icon.cacheKey(),
            "group titles skip encoded flags and extract literal flags");

        QTemporaryDir normal;
        require(normal.isValid(), "temporary normal profile root");
        MainWindow window;
        window.core_.cancel();
        window.store_ = ProfileStore(normal.filePath("profiles"));
        window.subscriptions_.clear();
        const QString localPath = normal.filePath("profiles/local.conf");
        require(ProfileStore::writeConfig(localPath, "[Profile]\nName = 🇩🇪 DE - Local example\n[AccessKey]\nType = vless\n"),
            "write local profile for flag rendering");
        require(window.store_.save({{ProfileStore::identity(localPath), QStringLiteral("🇩🇪 DE - Local example"), localPath}}),
            "save local profile");
        window.refreshProfiles();
        const int localCount = window.profiles_.size();
        require(localCount == 1 && window.profiles_[0].name == QStringLiteral("🇩🇪 DE - Local example")
            && window.profileList_->item(0)->text().startsWith("DE - Local example\n"),
            "local list strips prefix without changing the stored name");
        const QJsonObject entry{{"remarks", QStringLiteral("🇪🇺 EU - ⚠ Inactive subscription ⚠")}, {"outbounds",
            QJsonArray{fixtureVlessOutbound()}}};
        const QJsonArray duplicates{entry, entry};
        window.subscriptions_.append({"Synthetic", normal.filePath("demo.json"), false, duplicates,
            -1, QJsonDocument(duplicates).toJson()});
        window.rebuildSubscriptionRows();
        require(window.profileList_->count() == localCount + 1, "one row per subscription");
        const int scroll = window.profileList_->verticalScrollBar()->value();
        auto *source = window.profileList_->item(localCount);
        auto *refresh = window.sourceRefresh_;
        require(refresh && !refresh->icon().isNull() && refresh->toolTip() == "Refresh", "source has a refresh tool button");
        require(refresh->size() == window.profileGear_->size() && refresh->iconSize() == window.profileGear_->iconSize()
            && refresh->styleSheet() == window.profileGear_->styleSheet()
            && refresh->focusPolicy() == window.profileGear_->focusPolicy(), "source and edit actions share presentation");
        window.profileList_->setCurrentItem(source);
        require(window.removeProfileButton_->isEnabled(), "Remove is available on a selected source");
        require(window.connectButton_->toolTip().contains("Core interface")
            && window.connectButton_->parentWidget()->toolTip() == window.connectButton_->toolTip()
            && window.connectButton_->testAttribute(Qt::WA_TransparentForMouseEvents)
            && !window.findChild<QLabel *>("subscriptionStatus"), "source provides the reason only on Connect");
        window.profileList_->itemClicked(source);
        require(window.profileLists_->currentIndex() == 0 && window.selectedSubscription() == 0,
            "single click only selects the source");
        window.profileList_->itemDoubleClicked(source);
        require(window.profileLists_->currentIndex() == 0 && !window.connectButton_->isEnabled()
            && window.operation_.isEmpty(), "double click shares unavailable connection path");
        window.sourceOpen_->click();
        require(window.profileLists_->currentIndex() == 1, "the row arrow opens the list");
        if (QGuiApplication::platformName() == "windows") {
            window.show();
            QApplication::processEvents();
            const auto *button = window.findChild<QPushButton *>("subscriptionConnectButton");
            auto *container = button->parentWidget();
            const QPoint point = container->mapTo(&window, container->rect().center());
            require(container->size() == button->size() && window.childAt(point) == container,
                "disabled button's hover area is exactly its enabled container");
            const bool faded = QApplication::isEffectEnabled(Qt::UI_FadeTooltip);
            const bool animated = QApplication::isEffectEnabled(Qt::UI_AnimateTooltip);
            QApplication::setEffectEnabled(Qt::UI_FadeTooltip, false);
            QApplication::setEffectEnabled(Qt::UI_AnimateTooltip, false);
            QHelpEvent hover(QEvent::ToolTip, container->rect().center(), window.mapToGlobal(point));
            QApplication::sendEvent(container, &hover);
            const bool shown = QToolTip::isVisible() && QToolTip::text() == button->toolTip();
            QToolTip::hideText();
            QApplication::setEffectEnabled(Qt::UI_AnimateTooltip, animated);
            QApplication::setEffectEnabled(Qt::UI_FadeTooltip, faded);
            require(shown, "Windows Qt displays the actual Xray JSON tooltip");
        }
        require(window.subscriptionList_->count() == 2, "nested list contains only source profiles");
        require(window.subscriptionList_->item(0)->text().startsWith("EU - ⚠ Inactive subscription ⚠\n")
            && window.subscriptions_[0].entries[0].toObject().value("remarks").toString().startsWith(QStringLiteral("🇪🇺 EU")),
            "nested list shows a cleaned name while preserving the raw remark");
        require(window.subscriptionList_->item(0)->sizeHint() == source->sizeHint(), "ordinary row height");
        require(!window.findChild<QPushButton *>("subscriptionConnectButton")->isEnabled(), "Core is required");
        if (const auto screenshot = qEnvironmentVariable("BIMERON_XRAY_LIST_SCREENSHOT"); !screenshot.isEmpty()) {
            window.show();
            QApplication::processEvents();
            require(window.grab().save(screenshot), "capture subscription list");
        }
        window.subscriptionList_->setCurrentRow(1);
        window.subscriptionList_->itemClicked(window.subscriptionList_->item(1));
        require(window.subscriptions_[0].selected == 1
            && window.findChild<QPushButton *>("subscriptionConnectButton")->toolTip() == window.connectButton_->toolTip(),
            "a warning in the name does not disable selection or change the connection tooltip");
        window.closeSubscription();
        if (const auto screenshot = qEnvironmentVariable("BIMERON_XRAY_LOCAL_SCREENSHOT"); !screenshot.isEmpty())
            require(window.grab().save(screenshot), "capture ordinary profile flag");
        require(window.profileLists_->currentIndex() == 0, "Back restores the profile list");
        require(window.profileList_->currentRow() == localCount, "Back restores source selection");
        require(window.profileList_->verticalScrollBar()->value() == scroll, "Back restores scroll position");
        require(window.profileList_->currentItem()->text().contains("⚠ Inactive subscription ⚠"), "source displays selected entry");
        require(window.openListButton_->isEnabled(), "footer open action is available on the selected source");
        window.openListButton_->click();
        require(window.profileLists_->currentIndex() == 1 && window.subscriptionList_->currentRow() == 1,
            "the footer opens the list and restores the selection");
        require(window.subscriptionList_->item(1)->text().endsWith("VLESS → System VPN"), "nested row shows protocol and mode");
        window.closeSubscription();
        window.moveProfile(-1);
        require(window.profiles_.size() == localCount, "local actions ignore the source row");
        QTemporaryDir fixture;
        require(fixture.isValid(), "temporary subscription source");
        const QString path = fixture.filePath("source.json");
        window.subscriptions_[0].location = path;
        const QJsonArray replacement{entry};
        auto respond = [&](QMessageBox::StandardButton button) {
            auto *timer = new QTimer(&window);
            QObject::connect(timer, &QTimer::timeout, &window, [timer, button] {
                auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                if (!box) return;
                timer->stop();
                timer->deleteLater();
                require(box->button(button), "subscription refresh confirmation");
                box->button(button)->click();
            });
            timer->start(10);
            window.sourceRefresh_->click();
            require(waitFor([&] { return !window.subscriptionUpdate_; }), "local source refresh finishes");
        };
        respond(QMessageBox::Ok);
        require(window.subscriptions_[0].entries.size() == 2, "read failure retains entries");
        require(window.subscriptions_[0].selected == 1, "read failure retains selection");
        QFile file(path);
        require(file.open(QIODevice::WriteOnly), "write synthetic subscription");
        require(file.write(QJsonDocument(replacement).toJson()) > 0, "write replacement entries");
        file.close();
        window.sessionActive_ = true;
        window.activeProfileId_ = "fixture-active-profile";
        window.sourceRefresh_->click();
        require(waitFor([&] { return !window.subscriptionUpdate_; }), "replacement source refresh finishes");
        require(window.subscriptions_[0].entries == replacement, "refresh applies replacement without confirmation");
        require(window.sessionActive_ && window.activeProfileId_ == "fixture-active-profile" && window.operation_.isEmpty(),
            "refresh leaves the active connection untouched");
        require(window.subscriptions_[0].selected == 0, "refresh keeps the unique exact match");
        require(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "write ambiguous subscription");
        require(file.write(QJsonDocument(QJsonArray{entry, entry}).toJson()) > 0, "write duplicate entries");
        file.close();
        respond(QMessageBox::Ok);
        require(window.subscriptions_[0].selected == -1 && window.subscriptions_[0].entries.size() == 2,
            "ambiguous refresh clears the selected entry");
        require(window.sessionActive_ && window.activeProfileId_ == "fixture-active-profile",
            "clearing selection does not change the active session");
        const auto removeSource = [&](const QString &label) {
            QTimer::singleShot(0, &window, [label] {
                auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                require(box && box->text().contains("from Desktop"), "source removal uses confirmation");
                for (auto *button : box->buttons()) {
                    if (button->text() == label) {
                        button->click();
                        return;
                    }
                }
                require(false, "source removal confirmation action");
            });
            window.removeProfileButton_->click();
        };
        removeSource("Cancel");
        require(window.subscriptions_.size() == 1, "cancel keeps the source");
        removeSource("Remove");
        require(window.subscriptions_.isEmpty() && window.profiles_.size() == localCount,
            "remove forgets only the selected source");
        require(QFileInfo::exists(path), "remove preserves the original file");
        require(!window.connectButton_->toolTip().contains("Xray JSON")
            && window.connectButton_->parentWidget()->toolTip().isEmpty()
            && !window.connectButton_->testAttribute(Qt::WA_TransparentForMouseEvents),
            "non-subscription selection has no Xray JSON tooltip");
        require(window.sessionActive_ && window.activeProfileId_ == "fixture-active-profile" && window.operation_.isEmpty(),
            "remove preserves an unrelated active session");

    }

    static void ipcErrorPrivacy() {
        MainWindow window;
        window.core_.cancel();
        window.validationExecutable_ = qEnvironmentVariable("BIMERON_PROBLEMS_CORE", "missing-core");
        const QString marker = QStringLiteral("private_identifier");
        QList<QJsonObject> replies;
        const QString exchange = qEnvironmentVariable("BIMERON_IPC_ERROR_FIXTURE");
        if (!exchange.isEmpty()) {
            QFile file(exchange);
            require(file.open(QIODevice::ReadOnly), "read Core contract response");
            replies.append(QJsonDocument::fromJson(file.readAll()).object());
            require(replies.first().value("error") == "invalid_configuration", "Core rejected fixture configuration");
        } else {
            for (const QString &code : {QStringLiteral("invalid_configuration"), marker}) {
                const QJsonObject problem{{"code", marker}, {"message", "https://private_identifier@example.invalid/"}, {"line", 7}};
                replies.append({{"error", code}, {"detail", "/private/private_identifier"}, {"problems", QJsonArray{problem}}});
            }
        }
        for (const auto &reply : replies) {
            const QString code = reply.value("error").toString();
            QTimer::singleShot(0, [&] {
                auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                require(box && box->detailedText().contains("line 7"), "IPC rejection retains the line number");
                if (exchange.isEmpty() && code == "invalid_configuration") require(box->detailedText().contains(code), "known IPC code retained");
                if (!exchange.isEmpty()) require(box->detailedText().contains("interface_name_invalid"), "known Core problem retained");
                require(!(box->text() + box->detailedText()).contains(marker), "IPC error dialog keeps private fields out");
                box->accept();
            });
            window.showCoreError(reply, {});
            require(!window.log_->toPlainText().contains(marker), "IPC error log keeps private fields out");
            const QJsonObject report{{"schema", 1}, {"status", QJsonObject{{"last_error", code}}}, {"events", QJsonArray{reply}}};
            const QByteArray exported = safeDiagnosticReport(QJsonDocument(report).toJson());
            require(!exported.isEmpty() && !exported.contains(marker.toUtf8()), "diagnostic export keeps private fields out");
        }
    }

    static void reconnectProgress() {
        const QVariant previousLanguage = QSettings().value("app/language");
        const QVariant previousNotifications = QSettings().value("app/notifications");
        MainWindow window;
        window.core_.cancel();
        window.validationExecutable_ = "missing-core";
        window.helloReady_ = true;
        window.statusNeeded_ = false;
        window.startupPreparationPending_ = false;
        window.cleanupBlocked_ = false;
        window.repairSession_ = false;
        window.development_->failed_ = false;
        window.development_->busy_ = false;
        QSettings().setValue("app/notifications", false);
        JsonTranslator translator;
        require(translator.load(QFileInfo(QString::fromUtf8(__FILE__)).dir().filePath("../assets/translations/ru.json")), "load reconnect translator");
        const auto catalog = CoreErrorCatalog::fromJson(R"({"version":1,"codes":{"unclassified":{"en":"Unknown","ru":"Неизвестная ошибка"},"transport_check_failed":{"en":"Server connectivity check failed.","ru":"Сервер не прошёл проверку подключения."}}})");
        for (const QString language : {QStringLiteral("en"), QStringLiteral("ru")}) {
            QSettings().setValue("app/language", language);
            if (language == "ru") QCoreApplication::installTranslator(&translator);
            for (int attempt = 1; attempt <= 3; ++attempt) {
                window.handleStatus({{"State", "reconnecting"}, {"ReconnectAttempt", attempt}, {"ReconnectLimit", 3}, {"LastError", "transport_check_failed"}});
                require(window.connectionLabel_->text() == (language == "ru" ? QString("Переподключение… (%1/3)") : QString("Reconnecting… (%1/3)")).arg(attempt), "localized reconnect progress");
                require(window.connectionLabel_->toolTip().startsWith("transport_check_failed\n"), "status tooltip retains code");
            }
            require(coreConnectionProblemText(catalog, "transport_check_failed") == "transport_check_failed\n" + (language == "ru" ? QString("Сервер не прошёл проверку подключения.") : QString("Server connectivity check failed.")), "localized problem and code");
            for (const QJsonObject invalid : {QJsonObject{}, QJsonObject{{"ReconnectAttempt", 0}, {"ReconnectLimit", 3}}, QJsonObject{{"ReconnectAttempt", 4}, {"ReconnectLimit", 3}}, QJsonObject{{"ReconnectAttempt", 1.5}, {"ReconnectLimit", 3}}, QJsonObject{{"ReconnectAttempt", "1"}, {"ReconnectLimit", 3}}}) {
                auto status = invalid; status["State"] = "reconnecting";
                window.handleStatus(status);
                require(window.connectionLabel_->text() == MainWindow::tr("Reconnecting…"), "legacy/invalid progress");
                require(window.connectionLabel_->toolTip().isEmpty(), "missing problem clears tooltip");
            }
            window.handleStatus({{"State", "failed"}, {"LastError", "transport_check_failed"}});
            require(window.connectionLabel_->toolTip().startsWith("transport_check_failed\n"), "failed cause");
            window.handleStatus({{"State", "connected"}});
            require(window.connectionLabel_->toolTip().isEmpty(), "success clears tooltip");
            require(!coreConnectionProblemText(catalog, "private_identifier").contains("private_identifier"), "unknown identifiers stay private");
            require(!coreConnectionProblemText(catalog, "vless://secret <b>bad</b>").contains("secret"), "legacy errors stay private");
            if (language == "ru") QCoreApplication::removeTranslator(&translator);
        }
        if (previousLanguage.isValid()) QSettings().setValue("app/language", previousLanguage);
        else QSettings().remove("app/language");
        if (previousNotifications.isValid()) QSettings().setValue("app/notifications", previousNotifications);
        else QSettings().remove("app/notifications");
    }

#ifdef Q_OS_WIN
    static void emergencyRecoveryView() {
        const QString busyEndpoint = "bimeron-busy-check-" + QUuid::createUuid().toString(QUuid::Id128);
        const auto busyPipe = (QStringLiteral("\\\\.\\pipe\\") + busyEndpoint).toStdWString();
        const HANDLE occupied = CreateNamedPipeW(busyPipe.c_str(), PIPE_ACCESS_DUPLEX,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1, 4096, 4096, 0, nullptr);
        require(occupied != INVALID_HANDLE_VALUE, "create single-instance check pipe");
        const HANDLE holder = CreateFileW(busyPipe.c_str(), GENERIC_READ | GENERIC_WRITE,
            0, nullptr, OPEN_EXISTING, 0, nullptr);
        require(holder != INVALID_HANDLE_VALUE, "occupy the sole check pipe instance");
        CoreClient busyClient;
        busyClient.setEndpoint(busyEndpoint);
        bool timedOut = false;
        QObject::connect(&busyClient, &CoreClient::failed, &busyClient,
            [&](const QString &, CoreClient::Failure reason, const QString &) {
                timedOut = reason == CoreClient::Failure::Timeout;
            });
        require(busyClient.request("hello", {}, 250) && busyClient.busy() && !timedOut,
                "busy IPC must return to the UI event loop before timing out");
        require(waitFor([&] { return timedOut && !busyClient.busy(); }), "busy pipe still has a bounded timeout");
        CloseHandle(holder);
        CloseHandle(occupied);

        QLocalServer server;
        require(server.listen("bimeron-emergency-" + QUuid::createUuid().toString()), "emergency endpoint");
        const auto previousEndpoint = qgetenv("BIMERON_TEST_EMERGENCY_ENDPOINT");
        qputenv("BIMERON_TEST_EMERGENCY_ENDPOINT", server.serverName().toUtf8());
        MainWindow window;
        window.core_.setEndpoint("bimeron-idle-" + QUuid::createUuid().toString());
        window.validationExecutable_ = "missing-core";
        QStringList commands;
        QJsonObject observation;
        QJsonObject status{{"State", "disconnected"}};
        bool routeDetailsSupported = false;
        bool supported = false;
        bool stale = false;
        bool withholdHello = false;
        QObject::connect(&server, &QLocalServer::newConnection, &server, [&] {
            auto *socket = server.nextPendingConnection();
            QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            QObject::connect(socket, &QLocalSocket::readyRead, socket, [&, socket] {
                if (!socket->canReadLine()) return;
                const auto request = QJsonDocument::fromJson(socket->readLine()).object();
                const auto command = request.value("command").toString();
                commands << command;
                require(command == "hello" || command == "status" || command == "observe_windows_network",
                        "emergency view sends only passive requests");
                if (withholdHello && command == "hello") return;
                QJsonObject reply{{"version", 1}, {"id", request.value("id")}, {"instance", "emergency"},
                                  {"status", status}};
                if (command == "hello" && supported)
                    reply["capabilities"] = QJsonObject{{"windows_network_observation_contract", 1},
                        {"kill_switch_update_hold", true}, {"kill_switch_update_resume", true},
                        {"wintun_adapter_reset", 1},
                        {"windows_network_route_details_contract", routeDetailsSupported ? 1 : 0}};
                if (command == "observe_windows_network") {
                    require(request.value("instance") == "emergency", "observation is instance-bound");
                    reply["windows_network_observation"] = observation;
                    if (stale) reply["instance"] = "restarted";
                }
                socket->write(QJsonDocument(reply).toJson(QJsonDocument::Compact) + '\n');
            });
        });

        window.updateCoreAvailability();
        window.coreManagement_->show();
        require(window.serviceRecoveryButton_->isVisible() && window.serviceRecoveryButton_->isEnabled(),
                "emergency entry visible in service management");
        window.serviceRecoveryButton_->click();
        auto *dialog = window.emergencyRecovery_.data();
        require(dialog, "emergency dialog opened");
        auto *title = dialog->findChild<QLabel *>("emergencyRecoveryTitle");
        auto *summary = dialog->findChild<QLabel *>("emergencyRecoverySummary");
        auto *routeDetails = dialog->findChild<QPlainTextEdit *>("emergencyRouteDetails");
        auto *details = dialog->findChild<QWidget *>("emergencyRecoveryDetails");
        auto *technical = dialog->findChild<QToolButton *>("emergencyDetailsToggle");
        const auto button = [dialog](const QString &text) -> QPushButton * {
            for (auto *candidate : dialog->findChildren<QPushButton *>())
                if (candidate->text() == text) return candidate;
            return nullptr;
        };
        auto *again = button(MainWindow::tr("Check", "emergency-action"));
        auto *serviceDiagnostics = button(MainWindow::tr("Bimeron service"));
        auto *start = button(MainWindow::tr("Start service"));
        auto *retry = button(MainWindow::tr("Retry connection"));
        auto *close = button(MainWindow::tr("Close"));
        auto *routes6 = dialog->findChild<QLabel *>("emergencyRoutes6");
        require(title && summary && routeDetails && details && again && serviceDiagnostics && start && technical && retry && close && routes6,
                "emergency dialog controls");
        auto *scroll = dialog->findChild<QScrollArea *>();
        require(technical->icon().isNull() && scroll && !scroll->widget()->autoFillBackground()
                && !scroll->viewport()->autoFillBackground(), "emergency uses plain disclosure and transparent scrolling");
        const auto waiting = [&] {
            require(title->text() == MainWindow::tr("Checking network settings"), "emergency waiting replaces prior result");
            for (const auto *name : {"emergencyVpn", "emergencyDns", "emergencyProtection", "emergencyService",
                                     "emergencyLocalDns", "emergencyRoutes4", "emergencyRoutes6", "emergencyFilters"}) {
                const auto *value = dialog->findChild<QLabel *>(QLatin1String(name));
                require(value && value->text() == QStringLiteral("—"), "emergency pending values use a dash");
            }
            require(!again->isEnabled() && again->text() == MainWindow::tr("Check", "emergency-action")
                    && technical->isEnabled() && close->isEnabled(), "only checking is disabled during a read");
        };
        waiting();
        const auto collapsed = dialog->size();
        const auto titlePos = title->mapTo(dialog, QPoint{});
        technical->click();
        QCoreApplication::processEvents();
        const auto expanded = dialog->size();
        require(expanded.height() > collapsed.height() && expanded.width() == collapsed.width()
                && title->mapTo(dialog, QPoint{}) == titlePos, "emergency expands below the result");
        require(!details->isHidden(), "technical details can open while reading");
        require(waitFor([&] { return again->isEnabled(); }), "legacy emergency status");
        require(commands == QStringList{"hello", "status"}, "old Core receives hello and status");
        require(title->text() == MainWindow::tr("Network state is incomplete") && retry->isHidden()
                && dialog->size() == expanded, "legacy result preserves geometry");
        technical->click();
        QCoreApplication::processEvents();
        require(dialog->size() == collapsed && title->mapTo(dialog, QPoint{}) == titlePos && commands.size() == 2,
                "collapse restores the original size without another request");

        supported = true;
        observation = QJsonObject{{"effective_dns", "other"}, {"local_dns_rule", "absent"},
            {"routes4", 0}, {"routes6", 0}, {"protection_filters", "absent"}};
        withholdHello = true;
        commands.clear();
        again->click();
        waiting();
        require(waitFor([&] { return again->isEnabled(); }, 6500)
                && title->text() == MainWindow::tr("Network check timed out")
                && commands == QStringList{"hello"} && serviceDiagnostics->isVisible() && serviceDiagnostics->isEnabled()
                && start->isHidden(), "a running and unresponsive service offers diagnostics only");
        withholdHello = false;
        commands.clear();
        again->click();
        waiting();
        require(waitFor([&] { return again->isEnabled(); })
                && title->text() == MainWindow::tr("No leftover Bimeron settings detected")
                && serviceDiagnostics->isHidden()
                && commands == QStringList{"hello", "status", "observe_windows_network"},
                "one click after timeout immediately clears the warning and reads fresh healthy state");

        dialog->resize(330, dialog->height());
        QCoreApplication::processEvents();
        const auto checkRect = QRect(again->mapTo(dialog, QPoint{}), again->size());
        const auto closeRect = QRect(close->mapTo(dialog, QPoint{}), close->size());
        require(dialog->rect().contains(checkRect) && dialog->rect().contains(closeRect)
                && !checkRect.intersects(closeRect), "emergency footer fits the narrow window");
        const auto nextTabStop = [](QWidget *widget) {
            for (auto *next = widget->nextInFocusChain(); next != widget; next = next->nextInFocusChain()) {
                if (next->isVisible() && next->isEnabled() && (next->focusPolicy() & Qt::TabFocus))
                    return next;
            }
            return widget;
        };
        require(nextTabStop(technical) == again && nextTabStop(again) == close, "emergency keyboard order");
        technical->click();
        QCoreApplication::processEvents();
        const auto narrowExpanded = dialog->size();

        supported = true;
        struct Case {
            QJsonObject observation;
            const char *heading;
            const char *route6;
            bool stale = false;
        };
        const QList<Case> cases{
            {{{"effective_dns", "tunnel"}, {"local_dns_rule", "unknown"}, {"routes4", 1},
              {"routes6", QJsonValue::Null}, {"protection_filters", "present"}},
             "A tunnel DNS rule was detected", "Unknown"},
            {{{"effective_dns", "unknown"}, {"local_dns_rule", "present"}, {"routes4", 0},
              {"routes6", 0}, {"protection_filters", "unknown"}}, "A tunnel DNS rule was detected", "0"},
            {{{"effective_dns", "other"}, {"local_dns_rule", "absent"}, {"routes4", 0},
              {"routes6", 0}, {"protection_filters", "absent"}}, "No leftover Bimeron settings detected", "0"},
            {{{"routes6", 2}}, "Possible leftover VPN routes detected", "2"},
            {{{"routes6", 2}}, "Could not determine network state", "Unknown", true},
        };
        for (const auto &fixture : cases) {
            observation = fixture.observation;
            stale = fixture.stale;
            commands.clear();
            again->click();
            waiting();
            require(waitFor([&] { return again->isEnabled(); }), "emergency refresh completed");
            require(commands == QStringList{"hello", "status", "observe_windows_network"}, "bounded passive refresh");
            require(title->text() == MainWindow::tr(fixture.heading), "emergency summary");
            require(routes6->text() == MainWindow::tr(fixture.route6), "emergency route details");
            require(dialog->size() == narrowExpanded && !details->isHidden(), "emergency refresh preserves size and details");
        }
        stale = false;
        routeDetailsSupported = true;
        observation = QJsonObject{{"routes4", 1}, {"routes6", 0}, {"route_matches4", QJsonObject{
            {"entries", QJsonArray{QJsonObject{{"prefix", "128.0.0.0/1"}, {"interface_index", 17}, {"next_hop", "0.0.0.0"}}}},
            {"complete", true}}}};
        again->click();
        require(waitFor([&] { return again->isEnabled(); }), "route details refresh completes");
        require(summary->text().contains("could not confirm") && routeDetails->toPlainText().contains("128.0.0.0/1")
            && routeDetails->toPlainText().contains("Interface 17") && routeDetails->toPlainText().contains("Next hop 0.0.0.0")
            && routeDetails->toPlainText().contains("Unknown") && dialog->size() == narrowExpanded, "route details remain diagnostic");
        observation["route_matches4"] = QJsonObject{{"entries", QJsonArray{}}, {"complete", false}};
        observation["route_matches6"] = QJsonObject{{"entries", QJsonArray{}}, {"complete", true}};
        again->click();
        require(waitFor([&] { return again->isEnabled(); })
            && routeDetails->toPlainText().contains("Some matching routes are unavailable")
            && routeDetails->toPlainText().contains("No matching routes")
            && routes6->text() == "0", "partial and empty route lists keep their independent counts");
        observation = QJsonObject{{"protection_filters", "present"}};
        again->click();
        require(waitFor([&] { return again->isEnabled(); }) && summary->text().contains("whether they block traffic")
            && retry->isHidden(), "observed filters do not imply a session hold or retry");
        status = QJsonObject{{"State", "failed"}, {"KillSwitch", "holding"},
            {"Session", QJsonObject{{"id", "held-session"}, {"active", true}}}};
        again->click();
        require(waitFor([&] { return again->isEnabled(); })
            && title->text() == MainWindow::tr("Protection is held by the current VPN session")
            && retry->isHidden(), "confirmed session hold remains subject to the retry gate");
        status = QJsonObject{{"State", "disconnected"}};
        auto *resetTun = dialog->findChild<QPushButton *>("emergencyWintunReset");
        require(resetTun && resetTun->text() == "Reset TUN adapter" && resetTun->isHidden(),
                "emergency reset shares the plain label and requires an adapter observation");
        QLocalServer resetServer;
        require(resetServer.listen("emergency-reset-" + QUuid::createUuid().toString()), "private reset endpoint");
        window.wintunResetClient_.setEndpoint(resetServer.serverName());
        window.instance_ = "emergency";
        window.helloReady_ = true;
        window.capabilities_.insert("wintun_adapter_reset", 1);
        const auto adapter = [&](const QString &state, const QString &token, const QString &instance = "emergency") {
            window.finishWintunReset("get_wintun_adapter_status", {{"instance", instance},
                {"wintun_adapter_state", state}, {"wintun_adapter_token", token}});
        };
        adapter("absent", {});
        require(resetTun->isHidden(), "absent adapter has no emergency reset");
        adapter("idle", "foreign-token", "other-core");
        require(resetTun->isHidden(), "wrong Core instance cannot enable emergency reset");
        adapter("idle", "idle-token");
        require(resetTun->isVisible() && resetTun->isEnabled(), "verified idle adapter enables emergency reset");
        window.wintunAdapterReadAt_ = -1;
        window.renderWintunReset();
        require(resetTun->isHidden(), "expired observation cannot enable emergency reset");
        adapter("active", "active-token");
        QTimer::singleShot(0, dialog, [&] {
            auto *prompt = dialog->findChild<QMessageBox *>("confirmWintunReset");
            require(prompt && prompt->parentWidget() == dialog && !window.wintunResetButton_->isEnabled()
                && !resetTun->isEnabled(), "active confirmation is modal to the emergency window and gates both actions");
            window.requestWintunReset(&window);
            require(!resetServer.hasPendingConnections(), "another entry point cannot request reset during confirmation");
            for (auto *action : prompt->buttons())
                if (action->text() == MainWindow::tr("Disconnect and reset")) { action->click(); return; }
            require(false, "active VPN warning offers Disconnect and reset");
        });
        resetTun->click();
        require(waitFor([&] { return resetServer.hasPendingConnections(); }), "emergency reset reaches the shared IPC client");
        auto *resetPeer = resetServer.nextPendingConnection();
        require(waitFor([&] { return resetPeer->canReadLine(); }), "emergency reset request is readable");
        const auto resetRequest = QJsonDocument::fromJson(resetPeer->readLine()).object();
        require(resetRequest.value("command") == "reset_wintun_adapter"
            && resetRequest.value("wintun_adapter_token") == "active-token", "emergency sends the verified adapter token");
        window.requestWintunReset(&window);
        require(!resetServer.hasPendingConnections() && !resetTun->isEnabled(), "pending IPC blocks repeats from either entry point");
        window.wintunResetClient_.cancel();
        window.finishWintunReset("reset_wintun_adapter", {{"instance", "emergency"}});
        window.capabilities_.remove("wintun_adapter_reset");
        window.helloReady_ = false;
        require(waitFor([&] { return again->isEnabled(); }) && resetTun->isHidden(), "reset completion refreshes and requires new evidence");
        window.sessionActive_ = true; // The last IPC status may predate the SCM stop.
        window.setProperty("emergencyFixtureStopped", true);
        again->click();
        require(start->isHidden(), "service start is hidden during a check");
        require(waitFor([&] { return start->isVisible(); }), "fresh stopped SCM exposes service start");
        require(title->text() == MainWindow::tr("Bimeron Core is stopped") && dialog->size() == narrowExpanded,
                "stopped service preserves emergency geometry");
        window.manualServiceStartPending_ = true;
        again->click();
        require(start->isVisible() && !start->isEnabled(),
                "a pending guarded start keeps the emergency action visible and disabled");
        require(waitFor([&] { return again->isEnabled(); }), "service check completes during guarded start");
        window.manualServiceStartPending_ = false;
        again->click();
        require(waitFor([&] { return start->isEnabled() && start->isVisible(); }),
                "retry becomes available after a fresh stopped observation");
        start->click();
        require(title->text() == MainWindow::tr("Service start canceled"), "canceled service start is explicit");
        window.cleanupBlocked_ = true;
        again->click();
        require(waitFor([&] { return again->isEnabled(); }) && start->isHidden()
                && serviceDiagnostics->isVisible() && !window.repairSession_,
                "blocked startup links back to service diagnostics without changing the network");
        window.cleanupBlocked_ = false;
        window.sessionActive_ = false;
        observation = {};
        window.core_.setEndpoint(resetServer.serverName());
        int starts = 0;
        window.repairInspectionTest_ = [](auto done) { done({DevelopmentCore::StartBlock::None, {}}); };
        window.repairCommandTest_ = [&](const QStringList &command) {
            require(command == QStringList{"service", "start"}, "neither emergency Start nor an update hold can dispatch repair");
            ++starts;
        };
        const auto startThenObserve = [&](const QJsonObject &observed) {
            window.setProperty("emergencyFixtureStopped", true);
            status = QJsonObject{{"State", "disconnected"}};
            again->click();
            require(waitFor([&] { return start->isVisible() && start->isEnabled(); }), "fresh emergency start");
            start->click();
            require(window.manualServiceStartPending_, "emergency start waits for the selected command");
            window.setProperty("emergencyFixtureStopped", false);
            window.finishServiceCommand(0);
            window.core_.cancel();
            const QJsonObject ready{{"instance", "emergency"}, {"status", status}};
            window.handleReply("hello", ready);
            window.handleReply("status", ready);
            window.updateCoreAvailability();
            status = observed;
            commands.clear();
            require(waitFor([&] { return again->isEnabled() && commands.contains("observe_windows_network"); }),
                    "emergency verifies the current service");
        };
        startThenObserve({{"State", "failed"}, {"KillSwitch", "residual"}});
        require(title->text() == MainWindow::tr("Network recovery required"),
                "failed start with residual protection cannot report readiness");
        require(serviceDiagnostics->isVisible() && !window.repairSession_, "residual protection offers diagnostics");
        status = {{"State", "disconnected"}, {"LastError", "cleanup_failed_run_recover"}};
        again->click();
        require(waitFor([&] { return again->isEnabled(); }) && serviceDiagnostics->isVisible()
                && starts == 1, "an explicit recovery code links to service diagnostics without a command");
        status = {{"State", "failed"}, {"KillSwitch", "residual"}, {"ResidualReason", "update"},
                  {"LastError", "cleanup_failed_run_recover"}, {"ResidualProfile", QString(64, 'a')},
                  {"ResidualGeneration", QString(64, 'b')}};
        again->click();
        require(waitFor([&] { return again->isEnabled(); }) && serviceDiagnostics->isHidden()
                && title->text() == MainWindow::tr("Protection after an update is active"),
                "update protection stays in its own flow");
        window.serviceObservation_ = MainWindow::ServiceObservation::Running;
        window.capabilities_ = {{"kill_switch_update_hold", true}, {"kill_switch_update_resume", true}};
        window.cleanupBlocked_ = true;
        window.updateCoreAvailability();
        require(window.settingsRetry_->isEnabled(), "running service with ordinary leftovers offers inspection");
        window.instance_ = QString(32, 'a');
        window.statusNeeded_ = false;
        window.repairHelloTest_ = [&](QDeadlineTimer &) {
            return QJsonObject{{"instance", window.instance_},
                {"status", window.updateResidual_.isEmpty() ? QJsonObject{{"KillSwitch", "residual"}} : status},
                {"capabilities", QJsonObject{{"conditional_recovery_contract", 1}}},
                {"recovery_identity", QJsonObject{{"owner", "system"}, {"instance", window.instance_},
                                                  {"generation", QString(64, 'b')}}}};
        };
        QMetaObject::invokeMethod(&window, [&] {
            auto *prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            require(prompt && prompt->button(QMessageBox::Yes), "service interruption needs confirmation");
            window.handleStatus(status);
            window.updateCoreAvailability();
            prompt->button(QMessageBox::Yes)->click();
        }, Qt::QueuedConnection);
        window.startRepairSession();
        require(!window.repairSession_ && starts == 1, "an update hold arriving during consent prevents dispatch");
        require(!window.updateResidual_.isEmpty() && window.settingsRetry_->isHidden()
                && !window.settingsRetry_->isEnabled() && window.coreManagementTitle_->text() == title->text(),
                "service management must not offer ordinary repair for an update hold");
        window.startRepairSession();
        require(!window.repairSession_ && starts == 1, "a confirmed update hold cannot enter repair");
        window.invalidateConnection();
        window.serviceObservation_ = MainWindow::ServiceObservation::Stopped;
        window.setProperty("emergencyFixtureStopped", true);
        window.updateCoreAvailability();
        require(window.updateResidual_.isEmpty() && window.settingsRetry_->isEnabled()
                && !window.settingsRetry_->property("plainServiceStart").toBool(),
                "a stopped service without live status requires protected inspection");
        window.cleanupBlocked_ = false;
        startThenObserve({{"State", "stopping"}});
        require(title->text() != MainWindow::tr("Bimeron Core is ready"), "stopping is not ready");
        startThenObserve({{"State", "disconnected"}});
        require(title->text() == MainWindow::tr("Bimeron Core is ready") && starts == 3,
                "a verified clean start reports readiness exactly once per click");
        status = {{"State", "failed"}, {"KillSwitch", "residual"}};
        window.wintunResetPending_ = true;
        emit window.wintunResetChanged();
        window.wintunResetPending_ = false;
        emit window.wintunResetChanged();
        require(waitFor([&] { return again->isEnabled(); }) && serviceDiagnostics->isVisible()
                && title->text() != MainWindow::tr("Bimeron Core is ready") && starts == 3,
                "a refreshed residual supersedes a previous successful start");
        window.repairCommandTest_ = {};
        window.repairInspectionTest_ = {};
        status = {{"State", "disconnected"}};
        again->click();
        require(waitFor([&] { return again->isEnabled(); }) && start->isHidden(),
                "running SCM hides service start");
        again->click();
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(dialog, &escape);
        require(!dialog->isVisible(), "Escape closes emergency recovery while reading");
        require(waitFor([&] { return window.emergencyRecovery_.isNull(); }), "closed emergency window is released");
        withholdHello = true;
        window.serviceRecoveryButton_->click();
        auto *diagnosticWindow = window.emergencyRecovery_.data();
        require(diagnosticWindow, "emergency window reopens for a timeout");
        QPushButton *backToService = nullptr;
        for (auto *candidate : diagnosticWindow->findChildren<QPushButton *>())
            if (candidate->text() == MainWindow::tr("Bimeron service")) { backToService = candidate; break; }
        require(backToService && waitFor([&] { return backToService->isVisible(); }, 6500),
                "timeout exposes the service diagnostics transition");
        auto *existingServiceWindow = window.coreManagement_;
        backToService->click();
        require(!diagnosticWindow->isVisible() && window.coreManagement_ == existingServiceWindow
                && existingServiceWindow->isVisible() && !window.repairSession_,
                "diagnostics returns to the existing service window without starting repair");
        window.invalidateConnection();
        window.availabilityIpcCheckPending_ = false;
        window.availabilityIpcCheckQueued_ = false;
        window.serviceObservation_ = MainWindow::ServiceObservation::Running;
        window.availabilityFailure_ = CoreClient::Failure::Timeout;
        window.repairSnapshotTest_ = [](auto &snapshot) {
            snapshot.helperAvailable = true;
            snapshot.helperTrusted = true;
        };
        window.updateCoreAvailability();
        require(window.repairDiagnosis_.cause == ConnectionRepair::Cause::Unresponsive
                && window.serviceRecoveryButton_->isHidden(), "unresponsive service never links back to network recovery");
        if (TrustedCore::repairExecutable().isEmpty()) {
            require(window.settingsRetry_->isHidden() && window.settingsAvailability_->text().contains("trusted repair component"),
                    "missing broker explains why repair is unavailable");
        }
        window.repairCommandTest_ = [](const QStringList &) {};
        window.updateCoreAvailability();
        require(window.settingsRetry_->isVisible() && window.settingsRetry_->isEnabled()
                && !window.settingsAvailability_->text().contains("unavailable"),
                "a trusted repair path exposes the existing consent action");
        if (previousEndpoint.isNull()) qunsetenv("BIMERON_TEST_EMERGENCY_ENDPOINT");
        else qputenv("BIMERON_TEST_EMERGENCY_ENDPOINT", previousEndpoint);
    }
#endif

    // Reconnect policy view (#60) through a private IPC endpoint. The policy field
    // names are provisional; ReconnectPolicy::fromIpc() is the only mapping.
    static void reconnectPolicyView() {
        const QVariant previousNotifications = QSettings().value("app/notifications");
        const QVariant previousAutoConnect = QSettings().value("app/autoConnect");
        QSettings().setValue("app/notifications", false);
        QSettings().setValue("app/autoConnect", false);
        QTemporaryDir directory;
        require(directory.isValid(), "reconnect policy directory");
        QLocalServer server;
        require(server.listen("bimeron-reconnect-" + QUuid::createUuid().toString()), "reconnect policy endpoint");
        MainWindow window;
        window.core_.setEndpoint(server.serverName());
        window.validationExecutable_ = "missing-core";
        window.startupPreparationPending_ = false;
        window.cleanupBlocked_ = false;
        window.repairSession_ = false;
        window.development_->failed_ = false;
        window.development_->busy_ = false;
        for (const QString name : {QStringLiteral("A"), QStringLiteral("B")}) {
            const QString path = directory.filePath(name + ".conf");
            QFile file(path);
            require(file.open(QIODevice::WriteOnly), "write reconnect profile");
            file.write("[Profile]\nName = " + name.toUtf8() + "\n[AccessKey]\nSOCKS5 = socks5://localhost:1080\n");
            file.close();
            window.profiles_.append({ProfileStore::identity(path), name, path});
            window.profileList_->addItem(name);
        }
        const QString profile = window.profiles_[0].id;
        const auto session = [&](bool active) {
            return QJsonObject{{"id", "s1"}, {"active", active}, {"profile_id", profile}, {"mode", "vpn"}};
        };
        const auto nextAttempt = [](qint64 ms) {
            return QDateTime::fromMSecsSinceEpoch(QDateTime::currentMSecsSinceEpoch() + ms, QTimeZone::utc()).toString(Qt::ISODate);
        };
        // Core omits ReconnectAttempt/ReconnectLimit while waiting and sends NextAttemptAt in whole seconds.
        QJsonObject status{{"State", "reconnecting"}, {"Session", session(true)}, {"ReconnectCycle", 1},
                           {"ReconnectPhase", "waiting"}, {"NextAttemptAt", nextAttempt(59000)}, {"KillSwitch", "holding"}};
        QJsonObject capabilities{{"vpn", true}, {"proxy", true}, {"reconnect_now", true}, {"kill_switch_hold", true}};
        QString instance = "reconnect";
        bool rejectReconnect = false;
        bool rejectStart = false;
        QStringList commands;
        QObject::connect(&server, &QLocalServer::newConnection, &server, [&] {
            auto *socket = server.nextPendingConnection();
            QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            QObject::connect(socket, &QLocalSocket::readyRead, socket, [&, socket] {
                while (socket->canReadLine()) {
                    const auto request = QJsonDocument::fromJson(socket->readLine()).object();
                    const QString command = request.value("command").toString();
                    commands << command;
                    require((command != "start" || rejectStart) && command != "shutdown" && command != "recover",
                            "reconnect view never starts or recovers");
                    QJsonObject reply{{"version", 1}, {"id", request.value("id")}, {"instance", instance},
                                      {"core", QJsonObject{{"version", "0.4.0"}}}, {"capabilities", capabilities}};
                    if (command == "reconnect_now") {
                        require(request.value("instance") == instance && request.value("session") == "s1",
                                "reconnect_now is guarded like stop");
                        if (rejectReconnect) {
                            reply.insert("error", "reconnect_not_pending");
                            rejectReconnect = false;
                        } else if (status.value("ReconnectPhase") == "waiting") {
                            status = {{"State", "reconnecting"}, {"Session", session(true)}, {"ReconnectAttempt", 1},
                                      {"ReconnectLimit", 10}, {"ReconnectCycle", 2}, {"ReconnectPhase", "attempting"},
                                      {"KillSwitch", "holding"}};
                        } else {
                            status = {{"State", "reconnecting"}, {"Session", session(true)}, {"ReconnectAttempt", 1},
                                      {"ReconnectLimit", 3}, {"ReconnectPhase", "attempting"}, {"KillSwitch", "holding"}};
                        }
                    } else if (command == "stop") {
                        status = {{"State", "disconnected"}, {"Session", session(false)}};
                    } else if (command == "start") {
                        reply.insert("error", "session_already_running");
                    }
                    reply.insert("status", status);
                    socket->write(QJsonDocument(reply).toJson(QJsonDocument::Compact) + '\n');
                    socket->flush();
                }
            });
        });
        const auto synchronized = [&] { return window.helloReady_ && !window.statusNeeded_ && !window.core_.busy() && window.operation_.isEmpty(); };
        const auto refresh = [&] {
            window.statusNeeded_ = true;
            window.poll();
            require(waitFor(synchronized), "reconnect status refresh");
        };
        const QRegularExpression waitingTitle(QStringLiteral("^Server unavailable · retrying in 0:5\\d$"));

        window.poll();
        require(waitFor(synchronized), "reconnect hello and status");
        require(waitingTitle.match(window.connectionLabel_->text()).hasMatch(), "waiting title with countdown");
        require(window.connectionLabel_->styleSheet().contains("#c62828"), "waiting state is red");
        require(!window.reconnectDetailLabel_->isHidden()
                && window.reconnectDetailLabel_->text() == "Internet access is paused until the VPN connects.", "held line while waiting");
        require(!window.retryNowButton_->isHidden() && window.retryNowButton_->isEnabled(), "Retry now with capability");
        require(window.reconnectCountdown_->isActive(), "countdown ticks while waiting");
        require(window.connectButton_->text() == "Disconnect" && window.connectButton_->isEnabled()
                && window.connectButton_->toolTip() == "Internet will work without VPN protection.", "Disconnect with a warning while waiting");
        window.profileList_->setCurrentRow(1);
        require(window.connectButton_->text() == "Disconnect", "held protection never offers a profile switch");

        window.reconnect_.nextAttemptAtMs -= 10000;
        window.renderReconnectView();
        require(QRegularExpression(QStringLiteral("^Server unavailable · retrying in 0:4\\d$")).match(window.connectionLabel_->text()).hasMatch(),
                "countdown re-renders every tick");

#ifdef Q_OS_WIN
        const auto previousEmergencyEndpoint = qgetenv("BIMERON_TEST_EMERGENCY_ENDPOINT");
        qputenv("BIMERON_TEST_EMERGENCY_ENDPOINT", server.serverName().toUtf8());
        window.recoverNetwork();
        if (previousEmergencyEndpoint.isNull()) qunsetenv("BIMERON_TEST_EMERGENCY_ENDPOINT");
        else qputenv("BIMERON_TEST_EMERGENCY_ENDPOINT", previousEmergencyEndpoint);
        auto *recovery = window.emergencyRecovery_.data();
        require(waitFor([&] {
            return recovery->findChild<QLabel *>("emergencyRecoveryTitle")->text() == MainWindow::tr("VPN lost its connection");
        }), "emergency retry available");
        QPushButton *check = nullptr;
        QPushButton *retryAction = nullptr;
        QPushButton *closeAction = nullptr;
        for (auto *button : recovery->findChildren<QPushButton *>()) {
            if (button->text() == MainWindow::tr("Check", "emergency-action")) check = button;
            if (button->text() == MainWindow::tr("Retry connection")) retryAction = button;
            if (button->text() == MainWindow::tr("Close")) closeAction = button;
        }
        require(check && retryAction && closeAction, "emergency retry footer controls");
        QCoreApplication::processEvents();
        const auto checkPos = check->mapTo(recovery, QPoint{});
        const auto retryPos = retryAction->mapTo(recovery, QPoint{});
        const auto closePos = closeAction->mapTo(recovery, QPoint{});
        const auto recoverySize = recovery->size();
        require(checkPos.x() < retryPos.x() && retryPos.x() < closePos.x(), "emergency retry follows Check before Close");
        retryAction->click();
        retryAction->click();
        QCoreApplication::processEvents();
        require(retryAction->isHidden() && check->mapTo(recovery, QPoint{}) == checkPos
                && closeAction->mapTo(recovery, QPoint{}) == closePos && recovery->size() == recoverySize,
                "emergency footer stays in place when retry disappears");
#else
        window.retryNowButton_->click();
#endif
        require(waitFor([&] { return commands.count("reconnect_now") == 1 && synchronized(); }), "Retry now sends the command");
        require(window.connectionLabel_->text() == "Reconnecting… (1/10)", "next cycle attempt");
        require(window.connectionLabel_->styleSheet().contains("#d69200"), "attempts are yellow");
        require(window.retryNowButton_->isHidden() && !window.reconnectCountdown_->isActive(), "no Retry now while attempting");
        require(!window.reconnectDetailLabel_->isHidden(), "held line while attempting");
        require(window.reconnectNotifications_.recovering(), "cycle notification recorded");
#ifdef Q_OS_WIN
        auto *result = recovery->findChild<QLabel *>("emergencyRecoveryTitle");
        require(result->text() == MainWindow::tr("Connecting VPN"), "retry acknowledgment is not success");
        status = {{"State", "connected"}, {"Session", session(true)}, {"KillSwitch", "active"}};
        refresh();
        require(result->text() == MainWindow::tr("VPN reconnected"), "fresh connected status confirms retry");
        require(commands.count("reconnect_now") == 1, "double click sends one retry");
        recovery->close();
#endif

        const QJsonObject heldFailure{{"State", "failed"}, {"Session", session(true)}, {"ReconnectAttempt", 3},
                                      {"ReconnectLimit", 3}, {"KillSwitch", "holding"}, {"LastError", "transport_check_failed"}};
        const QString heldText = "Couldn't connect. Check your internet connection and access key. "
                                 "Internet access stays paused until you select Disconnect.";
        status = heldFailure;
        refresh();
        require(window.connectionLabel_->text() == heldText, "held failure text");
        require(window.connectionLabel_->styleSheet().contains("#c62828") && window.reconnectDetailLabel_->isHidden(), "held failure view");
        require(window.connectButton_->text() == "Disconnect" && window.connectButton_->isEnabled()
                && window.connectButton_->toolTip() == "Internet will work without VPN protection.", "held failure keeps Disconnect with the warning");
        require(!window.retryNowButton_->isHidden() && window.retryNowButton_->isEnabled(), "held failure can retry");

        rejectReconnect = true;
        window.retryNowButton_->click();
        require(waitFor([&] { return commands.count("reconnect_now") == 2 && synchronized(); }), "rejected retry refreshes status");
        require(window.log_->toPlainText().contains("reconnect_not_pending") && window.connectionLabel_->text() == heldText,
                "reconnect_not_pending is logged without changing the view");

        window.retryNowButton_->click();
        require(waitFor([&] { return commands.count("reconnect_now") == 3 && synchronized(); }), "held retry sends the command");
        require(window.connectionLabel_->text() == "Connecting… (1/3)" && !window.reconnectDetailLabel_->isHidden()
                && window.connectButton_->text() == "Disconnect" && window.connectButton_->toolTip() == "Internet will work without VPN protection.",
                "held retry restarts the initial attempts");

        status = heldFailure;
        refresh();
        window.toggleConnection();
        require(waitFor([&] { return commands.contains("stop") && synchronized(); }), "Disconnect stops the held session");
        require(window.pendingStartPath_.isEmpty() && window.state_ == "disconnected", "held stop never switches profiles");
        require(window.connectButton_->text() == "Connect", "Connect after release");

        window.profileList_->setCurrentRow(0);
        status = {{"State", "connected"}, {"Session", session(true)}, {"KillSwitch", "active"}};
        refresh();
        require(window.connectButton_->text() == "Disconnect" && window.connectButton_->toolTip().isEmpty(),
                "connected: Disconnect without the warning");
        window.profileList_->setCurrentRow(1);

        status = {{"State", "failed"}, {"Session", session(false)}, {"LastError", "transport_check_failed"}};
        refresh();
        require(window.connectionLabel_->text() == "Connection failed" && window.connectButton_->text() == "Connect",
                "unheld failure offers Connect");

        // Leftover protection after a crash or reboot, and other *_run_recover codes.
        status = {{"State", "failed"}, {"LastError", "cleanup_failed_run_recover"}, {"LastErrorPermanent", true},
                  {"KillSwitch", "residual"}};
        refresh();
        require(window.cleanupBlocked_, "residual protection routes to network recovery");
        require(window.connectionLabel_->text() == "Internet is blocked by leftover VPN protection."
                && window.connectionLabel_->styleSheet().contains("#c62828"), "residual text");
        require(!window.availabilityDetails_->isHidden(), "residual offers the recovery path");
        require(window.retryNowButton_->isHidden() && window.reconnectDetailLabel_->isHidden(), "residual is not holding");
        require(!window.connectButton_->isEnabled() && window.connectButton_->text() == "Connect",
                "residual blocks Connect and never offers Disconnect");
        window.cleanupBlocked_ = false;
        status = {{"State", "failed"}, {"Session", session(false)}, {"LastError", "kill_switch_pending_run_recover"}};
        refresh();
        require(window.cleanupBlocked_ && window.connectionLabel_->text() == "Could not prepare connection",
                "any run_recover code routes to network recovery");
        window.cleanupBlocked_ = false;
        status = {{"State", "disconnected"}, {"Session", session(false)}};
        refresh();
        require(!window.cleanupBlocked_, "recovery routing ends with the code");

        // A repeated start of the running profile is answered quietly: a log line and a status refresh.
        status = {{"State", "connected"}, {"Session", session(true)}, {"KillSwitch", "active"}};
        refresh();
        rejectStart = true;
        bool dialogShown = false;
        QTimer dialogWatch;
        dialogWatch.setInterval(20);
        QObject::connect(&dialogWatch, &QTimer::timeout, &dialogWatch, [&] {
            if (auto *modal = QApplication::activeModalWidget()) { dialogShown = true; modal->close(); }
        });
        dialogWatch.start();
        window.operation_ = "start";
        require(window.core_.request("start", {{"config", window.profiles_[0].path}}, 120000), "repeated start request");
        require(waitFor([&] { return commands.count("start") == 1 && synchronized(); }), "repeated start reply");
        dialogWatch.stop();
        rejectStart = false;
        require(!dialogShown && window.log_->toPlainText().contains("session_already_running")
                && window.state_ == "connected" && window.operation_.isEmpty(), "session_already_running is quiet");

        // The last poll reported active protection. The rejection carries its own snapshot.
        QString rejectionText;
        bool recoveryAtRejection = false;
        QTimer rejectionWatch;
        QObject::connect(&rejectionWatch, &QTimer::timeout, &window, [&] {
            if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                rejectionText = box->text();
                recoveryAtRejection = window.cleanupBlocked_;
                box->accept();
            }
        });
        rejectionWatch.start(10);
        window.handleReply("start", {{"instance", instance}, {"version", 1}, {"error", "session_start_failed"},
            {"start_failure_reason", "kill_switch_arm_failed_run_recover"},
            {"status", QJsonObject{{"State", "failed"}, {"KillSwitch", "residual"}}}});
        rejectionWatch.stop();
        const QString reasonCode = "kill_switch_arm_failed_run_recover";
        const QString reasonText = coreCodeText(window.errorCatalog(), reasonCode);
        require(rejectionText.contains(reasonText.isEmpty() ? reasonCode : reasonText)
                && rejectionText.contains(ReconnectPolicy::residualProtectionText()) && recoveryAtRejection,
                "start rejection reports its residual snapshot and enables recovery");
        window.cleanupBlocked_ = false;
        window.handleReply("resume_update", {{"instance", instance}, {"version", 1}, {"error", "kill_switch_held"},
            {"status", QJsonObject{{"State", "failed"}, {"KillSwitch", "holding"}, {"Session", session(true)}}}});
        require(window.log_->toPlainText().contains("Protection is held by the current VPN session") && !window.cleanupBlocked_,
                "held resume rejection reports held protection without requiring recovery");

        // Desktop 0.3.0 Core (a restarted daemon): no policy fields or capabilities.
        instance = "legacy";
        capabilities = {{"vpn", true}, {"proxy", true}};
        status = {{"State", "reconnecting"}, {"Session", session(true)}, {"ReconnectAttempt", 2}, {"ReconnectLimit", 3}};
        refresh();
        require(waitFor([&] { return window.instance_ == "legacy" && synchronized(); }), "old Core hello");
        require(window.connectionLabel_->text() == "Reconnecting… (2/3)", "legacy progress unchanged");
        require(window.retryNowButton_->isHidden() && window.reconnectDetailLabel_->isHidden(), "legacy view has no policy controls");
        window.profileList_->setCurrentRow(0);
        require(window.connectButton_->text() == "Disconnect", "legacy button unchanged");

        status = {{"State", "connected"}, {"Session", session(true)}};
        refresh();
        require(window.reconnectDetailLabel_->isHidden() && !window.reconnectCountdown_->isActive()
                && !window.reconnectNotifications_.recovering(), "connected clears the reconnect view");
        require(commands.count("start") == 1, "only the repeated start fixture sent start");

        if (previousNotifications.isValid()) QSettings().setValue("app/notifications", previousNotifications);
        else QSettings().remove("app/notifications");
        if (previousAutoConnect.isValid()) QSettings().setValue("app/autoConnect", previousAutoConnect);
        else QSettings().remove("app/autoConnect");
    }

    // Core keeps the last session's profile_id after failed/disconnected. Only a live,
    // starting, reconnecting or stopping session may block deleting that profile.
    static void inactiveSessionProfileRemoval() {
        QTemporaryDir directory;
        require(directory.isValid(), "profile removal fixture directory");
        MainWindow window;
        window.core_.cancel();
        for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
        window.store_ = ProfileStore(directory.filePath("profiles"));
        window.helloReady_ = true;
        window.statusNeeded_ = false;
        window.startupPreparationPending_ = false;
        const auto addProfile = [&](const QString &name) {
            const QString path = directory.filePath(name + ".conf");
            QFile file(path);
            require(file.open(QIODevice::WriteOnly) && file.write("[Interface]\nMode = proxy\n") > 0, "write removal fixture");
            file.close();
            auto profiles = window.store_.load();
            profiles.push_back({ProfileStore::identity(path), name, path});
            require(window.store_.save(profiles), "save removal fixture index");
            window.refreshProfiles();
            return path;
        };
        struct Case { QString state; bool active; bool held; };
        const QList<Case> cases{
            {"connecting", true, true}, {"connected", true, true}, {"reconnecting", true, true},
            {"stopping", true, true}, {"connected", false, true}, {"disconnected", true, true},
            {"failed", false, false}, {"disconnected", false, false}};
        for (const auto &scenario : cases) {
            const QString path = addProfile("Removal fixture");
            const QString id = ProfileStore::identity(path);
            window.handleStatus({{"State", scenario.state}, {"Session", QJsonObject{
                {"id", "removal-session"}, {"active", scenario.active},
                {"profile_id", id}, {"profile_name", "Removal fixture"}}}});
            require(window.profileHeldBySession(id) == scenario.held, "session hold follows state and activity");
            require(!window.profileHeldBySession(QString{}), "empty identity is never held");
            window.profileList_->setCurrentRow(window.profiles_.size() - 1, QItemSelectionModel::ClearAndSelect);
            QString shown;
            QTimer::singleShot(0, [&] {
                auto *message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                require(message, "removal shows a dialog");
                shown = message->text();
                for (auto *button : message->buttons()) {
                    const auto role = message->buttonRole(button);
                    if (role == QMessageBox::DestructiveRole || role == QMessageBox::AcceptRole) { button->click(); return; }
                }
                message->close();
            });
            window.removeProfile();
            require(shown.contains(scenario.held ? "Disconnect the active session first." : "Delete profile"), "removal dialog matches session hold");
            require(QFileInfo::exists(path) == scenario.held, "inactive session profile is removable");
            require(window.profiles_.size() == (scenario.held ? 1 : 0), "index follows removal");
            if (scenario.held) {
                window.handleStatus({{"State", "disconnected"}});
                QTimer::singleShot(0, [&] {
                    auto *message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                    require(message, "cleanup removal dialog");
                    for (auto *button : message->buttons())
                        if (message->buttonRole(button) == QMessageBox::DestructiveRole) { button->click(); return; }
                });
                window.removeProfile();
                require(window.profiles_.isEmpty() && !QFileInfo::exists(path), "fixture removed after session ends");
            }
        }
    }

    // Routing tab: a rule whose database is unavailable keeps Enabled and Type editable,
    // disables Target, explains the block, and does not prevent saving. Needs a real Core
    // for the profile document bridge.
    static void geoDataRoutingNotice() {
        const QString core = qEnvironmentVariable("BIMERON_GEODATA_CORE");
        if (core.isEmpty()) return;
        auto *selection = GeoDataSelection::instance();
        const auto previous = selection->selection();
        QString error;
        GeoDataSelection::Selection none = previous;
        none.paths = {{"geoip", QString()}, {"geosite", QString()}};
        require(selection->apply(none, core, {}, &error), "no shared databases");
        QTemporaryDir directory;
        const QString path = directory.filePath("routing.conf");
        const QString text = "[Profile]\nVersion=1\nName=Routing\n[AccessKey]\nType=shadowsocks\nServer=example.invalid\nPort=443\n"
                             "Method=aes-256-gcm\nPassword=SYNTHETIC\n[Interface]\nMode=proxy\n[Routing]\nDefault=proxy\n"
                             "[Rule]\nGeoIP=ru\nAction=direct\n";
        require(ProfileStore::writeConfig(path, text.toUtf8(), &error), "routing profile");
        const QJsonObject capabilities{{"proxy", true}, {"vpn", true}, {"geoip_split", true}, {"geosite_split", true},
                                       {"geodata_schema", "v2ray-protobuf"}, {"ip_split", true}, {"domain_split", true}};
        ProfileEditorDialog editor(text, capabilities, nullptr, {}, core, path);
        auto *rules = editor.findChild<QTableWidget *>();
        auto *status = editor.findChild<QLabel *>("routingStatus");
        auto *scroll = editor.findChild<QScrollArea *>("routingStatusScroll");
        require(rules && status && scroll, "routing widgets");
        require(waitFor([&] { QApplication::processEvents(); return rules->rowCount() > 0 && rules->cellWidget(0, 2)
            && !rules->cellWidget(0, 2)->isEnabled(); }, 8000), "unavailable database disables the rule target");
        require(rules->cellWidget(0, 1)->isEnabled() && !scroll->isHidden()
            && status->text().contains("No country database is selected"), "type stays editable and the block is explained");
        require(editor.routingError().isEmpty(), "a missing database does not block saving");
        require(editor.findChild<QPushButton *>("manageDatabases")->text() == "Manage databases", "label without ellipsis");
        selection->apply(previous, core, {}, &error);
    }
    // Loyalsoldier defaults: automatic updates, the manager's Loyalsoldier states, and
    // blocking connections whose rules need an unavailable database. Uses the synthetic
    // validator, a fixture network, and temporary files and settings only.
    static void geoDataDefaults() {
        using Source = GeoDataSelection::Source;
        const QString fake = QCoreApplication::applicationFilePath();
        auto *selection = GeoDataSelection::instance();
        const auto previous = selection->selection();
        QTemporaryDir directory;
        require(directory.isValid(), "defaults directory");
        const QString bundled = directory.filePath("bundled");
        require(QDir().mkpath(bundled), "bundled directory");
        const auto write = [](const QString &path, const QByteArray &bytes) {
            QFile file(path);
            require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "defaults fixture file");
        };
        write(bundled + "/release.json", "{\"tag\":\"202601010000\"}");
        write(bundled + "/geoip.dat", "bundled geoip");
        write(bundled + "/geosite.dat", "bundled geosite");
        const QByteArray previousBundled = qgetenv("BIMERON_BUNDLED_GEODATA");
        qputenv("BIMERON_BUNDLED_GEODATA", bundled.toUtf8());
        qputenv("BIMERON_FAKE_GEODATA", "ok");
        QSettings().setValue("app/notifications", false);
        QString error;
        GeoDataSelection::Selection defaults;
        defaults.autoUpdate = true;
        for (const QString &kind : GeoDataSelection::kinds()) {
            defaults.paths[kind] = GeoDataSelection::bundledRelease(kind).path;
            defaults.sources[kind] = Source::Loyalsoldier;
            defaults.tags[kind] = "202601010000";
        }
        require(selection->apply(defaults, fake, {}, &error), "select shipped defaults");

        // Automatic updates: up to date, a newer release, and a failed check.
        GeoDataFixture::Network network;
        GeoDataDownload download(&network);
        GeoDataUpdater updater([fake] { return fake; }, [] { return QList<Profile>{}; }, nullptr, &download);
        bool finished = false, failed = false;
        QStringList updated;
        QObject::connect(&updater, &GeoDataUpdater::finished, [&](bool value) { finished = true; failed = value; });
        QObject::connect(&updater, &GeoDataUpdater::updated, [&](const QStringList &kinds) { updated = kinds; });
        const auto run = [&] {
            finished = false; failed = false; updated.clear();
            require(updater.check(true), "update check starts");
            require(waitFor([&] { return finished; }, 8000), "update check finishes");
        };
        network.responses = {{GeoDataFixture::metadata("geoip", "202601010000")}, {GeoDataFixture::metadata("geosite", "202601010000")}};
        run();
        require(!failed && updated.isEmpty() && selection->paths() == defaults.paths
            && GeoDataUpdater::lastCheck().isValid() && !GeoDataUpdater::lastCheckFailed(), "same release downloads nothing");
        const QString stale = GeoDataSelection::managedDirectory() + "/" + QString(64, 'b');
        require(QDir().mkpath(stale), "stale managed copy");
        write(stale + "/geoip.dat", "old managed geoip");
        const QByteArray fresh("fresh geoip");
        network.responses = {{GeoDataFixture::metadata("geoip", "202611112204")}, {GeoDataFixture::checksum(fresh)}, {fresh},
                             {GeoDataFixture::metadata("geosite", "202601010000")}};
        run();
        const QString updatedPath = selection->paths().value("geoip");
        require(!failed && updated == QStringList{"geoip"} && selection->selection().tags.value("geoip") == "202611112204"
            && updatedPath.startsWith(GeoDataSelection::managedDirectory()) && QFile::exists(updatedPath),
            "a newer release replaces the Loyalsoldier database after the Core check");
        require(!QFile::exists(stale + "/geoip.dat") && QFile::exists(bundled + "/geoip.dat"),
            "older managed copies are removed; the shipped and previous copies stay");
        network.responses = {{{}, 429, {}, -1, false, false, QNetworkReply::UnknownContentError},
                             {GeoDataFixture::metadata("geosite", "202601010000")}};
        run();
        require(failed && GeoDataUpdater::lastCheckFailed() && selection->paths().value("geoip") == updatedPath,
            "a failed check keeps the current database");
        selection->apply(defaults, fake, {}, &error);
        GeoDataSelection::Selection own = defaults;
        own.sources["geosite"] = Source::Custom;
        require(selection->apply(own, fake, {}, &error), "own site file");
        network.responses = {{GeoDataFixture::metadata("geoip", "202601010000")}};
        run();
        require(network.responses.isEmpty() && !failed, "own files are never checked for updates");
        selection->apply(defaults, fake, {}, &error);
        QSettings().remove("geodata/lastCheckFailed");

        // The manager names the source and restores Loyalsoldier databases.
        MainWindow parent; parent.core_.cancel();
        parent.core_.setEndpoint("bimeron-defaults-" + QUuid::createUuid().toString());
        for (auto *timer : parent.findChildren<QTimer *>()) timer->stop();
        QTimer::singleShot(0, &parent, [&] {
            auto *manager = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            require(manager && manager->objectName() == "sharedGeoDataDialog", "defaults manager");
            require(waitFor([&] { QApplication::processEvents(); return !selection->catalogsBusy()
                && manager->findChild<QLabel *>("geositeStatus")->property("status").toString() == "Checked"
                && manager->findChild<QLabel *>("geoipStatus")->property("status").toString() == "Checked"; }), "defaults checked");
            auto *status = manager->findChild<QLabel *>("geoipStatus");
            require(status->property("line").toString() == "Loyalsoldier · 01.01.2026" && status->text() == "01.01.2026"
                && manager->findChild<QLabel *>("geoipSource")->text() == "Loyalsoldier ·", "Loyalsoldier status line");
            // Rows are never clipped: each row gets its full height and keeps its actions inside the card.
            auto *card = manager->findChild<QFrame *>("geodataCard");
            for (const QString &kind : {QStringLiteral("geoip"), QStringLiteral("geosite")}) {
                auto *row = manager->findChild<QWidget *>(kind + "Row");
                auto *actions = manager->findChild<QPushButton *>(kind + "Actions");
                require(row && card && row->height() >= row->minimumSizeHint().height()
                    && actions->mapTo(card, QPoint(actions->width(), actions->height())).x() <= card->width()
                    && actions->width() >= actions->sizeHint().width(), "card row is not clipped");
            }
            require(manager->findChild<QAction *>("geoipUpdate")->isVisible() && !manager->findChild<QAction *>("geoipInstall")->isVisible(),
                "Loyalsoldier row offers Update now");
            auto *installAll = manager->findChild<QPushButton *>("geodataInstallAll");
            auto *autoUpdate = manager->findChild<QCheckBox *>("geodataAutoUpdate");
            auto *apply = manager->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Apply);
            require(autoUpdate->isChecked() && !installAll->isVisible() && !apply->isEnabled(), "defaults hide the restore action");
            manager->findChild<QAction *>("geositeClear")->trigger();
            autoUpdate->setChecked(false);
            QApplication::processEvents();
            require(installAll->isVisible() && installAll->isEnabled() && apply->isEnabled()
                && manager->findChild<QLabel *>("geositeFile")->text() == "Not used", "changes enable restore and Apply");
            installAll->click();
            require(waitFor([&] { QApplication::processEvents(); return !selection->catalogsBusy()
                && manager->findChild<QLabel *>("geositeStatus")->property("status").toString() == "Checked"; }), "restored site database");
            require(autoUpdate->isChecked() && !installAll->isVisible() && !apply->isEnabled(), "restore returns the defaults and updates");
            manager->findChild<QAction *>("geositeClear")->trigger();
            QApplication::processEvents();
            apply->click();
        });
        manageSharedGeoData(&parent, fake, QString(), {});
        require(selection->source("geosite") == Source::None && selection->paths().value("geosite").isEmpty()
            && selection->source("geoip") == Source::Loyalsoldier && selection->autoUpdate(), "Apply persists the disabled kind");

        // Connecting a profile whose enabled rules need the disabled database is blocked.
        const QString profilePath = directory.filePath("sites.conf");
        write(profilePath, "[Profile]\nName=Sites\n[AccessKey]\nSOCKS5 = socks5://localhost:1080\n[Interface]\nMode = proxy\n"
                           "[Rule]\nGeoSite=github\nAction=proxy\n");
        parent.profiles_ = {{ProfileStore::identity(profilePath), "Sites", profilePath}};
        parent.validationExecutable_ = fake;
        require(parent.geoDataBlocker(0).contains("no site database is selected"), "missing database blocks the profile");
        parent.automaticStart_ = true;
        parent.reportUnavailableProfile(0, parent.geoDataBlocker(0));
        parent.automaticStart_ = false;
        require(!QApplication::activeModalWidget() && parent.log_->toPlainText().contains("Could not connect “Sites”"),
            "automatic connection only logs and notifies");
        bool shown = false;
        QTimer::singleShot(0, &parent, [&] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            require(box && box->objectName() == "profileUnavailable" && box->informativeText().contains("site rules")
                && box->findChild<QPushButton *>("manageDatabases") && box->findChild<QPushButton *>("editProfile"),
                "manual connection explains the block with actions");
            shown = true;
            box->reject();
        });
        parent.reportUnavailableProfile(0, parent.geoDataBlocker(0));
        require(shown, "manual connection shows the dialog");
        write(profilePath, "[Profile]\nName=Sites\n[AccessKey]\nSOCKS5 = socks5://localhost:1080\n[Interface]\nMode = proxy\n"
                           "# [Rule]\n# GeoSite=github\n# Action=proxy\n");
        require(parent.geoDataBlocker(0).isEmpty(), "disabled rules no longer block");
        write(profilePath, "[Profile]\nName=Sites\n[AccessKey]\nSOCKS5 = socks5://localhost:1080\n[Interface]\nMode = proxy\n"
                           "[Rule]\nGeoIP=ru\nAction=direct\n");
        qputenv("BIMERON_FAKE_GEODATA", "unsupported");
        GeoDataSelection::instance()->cancelCatalog(GeoDataSelection::catalogKey(fake, "geoip", selection->paths().value("geoip")));
        require(parent.geoDataBlocker(0).contains("country database failed its check: validation unavailable"),
            "an unusable database blocks with its reason");

        qputenv("BIMERON_FAKE_GEODATA", "ok");
        GeoDataSelection::Selection restore = previous;
        selection->apply(restore, fake, {}, &error);
        QDir(GeoDataSelection::managedDirectory()).removeRecursively();
        qunsetenv("BIMERON_FAKE_GEODATA");
        qputenv("BIMERON_BUNDLED_GEODATA", previousBundled);
        QSettings().remove("geodata/lastCheck");
        QSettings().remove("geodata/lastCheckFailed");
    }
    // Shared database manager states driven by this executable's synthetic `geodata groups`
    // validator (BIMERON_FAKE_GEODATA). Uses temporary files and isolated settings only.
    static void geoDataManagerStates() {
        const QString fake = QCoreApplication::applicationFilePath();
        auto *selection = GeoDataSelection::instance();
        const auto previous = selection->paths();
        QTemporaryDir directory;
        require(directory.isValid(), "manager state directory");
        const QString ip = directory.filePath("countries-with-a-deliberately-long-file-name-that-must-be-elided-in-the-middle-of-the-row.dat");
        const QString site = directory.filePath("sites.dat");
        for (const QString &path : {ip, site}) {
            QFile file(path);
            require(file.open(QIODevice::WriteOnly) && file.write("fixture") == 7, "manager state database");
        }
        MainWindow parent; parent.core_.cancel();
        parent.core_.setEndpoint("bimeron-manager-states-" + QUuid::createUuid().toString());
        for (auto *timer : parent.findChildren<QTimer *>()) timer->stop();
        qputenv("BIMERON_FAKE_GEODATA", "ok");
        QString error;
        const auto forget = [&] {
            for (const QString &kind : {QStringLiteral("geoip"), QStringLiteral("geosite")})
                for (const QString &path : {ip, site}) selection->cancelCatalog(GeoDataSelection::catalogKey(fake, kind, path));
        };
        const auto label = [](QDialog *manager, const QString &name) { return manager->findChild<QLabel *>(name); };
        const auto settled = [&](QDialog *manager) {
            return waitFor([&] {
                QApplication::processEvents();
                return !selection->catalogsBusy() && label(manager, "geoipStatus")->property("status").toString() != "Checking…"
                    && label(manager, "geositeStatus")->property("status").toString() != "Checking…";
            });
        };
        const auto open = [&](const std::function<void(QDialog *)> &check, GeoDataDownload *transport = nullptr) {
            const QVariant stored = QSettings().value("geodata/paths");
            const auto selected = selection->paths();
            bool visited = false;
            QTimer::singleShot(0, &parent, [&] {
                auto *manager = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                require(manager && manager->objectName() == "sharedGeoDataDialog", "manager state dialog");
                require(settled(manager), "manager checks settle");
                check(manager);
                visited = true;
                manager->reject();
            });
            manageSharedGeoData(&parent, fake, QString(), {}, transport);
            require(visited, "manager state check ran");
            require(selection->paths() == selected && QSettings().value("geodata/paths") == stored,
                    "opening, checking and canceling never rewrite the shared selection");
        };

        require(selection->apply(GeoDataSelection::Paths{}, fake, {}, &error), "empty selection");
        open([&](QDialog *manager) {
            require(label(manager, "geoipFile")->text() == "Not used", "empty row text");
            for (const QString &kind : {QStringLiteral("geoip"), QStringLiteral("geosite")}) {
                require(manager->findChild<QPushButton *>(kind + "Actions")->isVisible()
                    && manager->findChild<QAction *>(kind + "Install")->isVisible()
                    && manager->findChild<QAction *>(kind + "ChooseAction")->isVisible()
                    && !manager->findChild<QAction *>(kind + "Update")->isVisible()
                    && !manager->findChild<QAction *>(kind + "Clear")->isVisible()
                    && !label(manager, kind + "Status")->isVisible(), "empty row offers install and own file");
            }
            require(manager->findChild<QPushButton *>("geodataInstallAll")->isVisible(), "install action shown when not default");
            require(!manager->findChild<QToolButton *>("geodataDetails")->isVisible()
                && !manager->findChild<QPlainTextEdit *>("geodataInformation")->isVisible(), "no disclosure without files or errors");
            require(!manager->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Apply)->isEnabled(), "Apply needs a change");
            auto *source = label(manager, "geodataSource");
            auto *table = manager->findChild<QFrame *>("geodataCard");
            require(source->isVisible() && source->mapTo(manager, QPoint()).y() < table->mapTo(manager, QPoint()).y(),
                    "download source sits above the table");
            require(manager->width() == 520, "compact manager width");
        });

        require(selection->apply({{"geoip", ip}, {"geosite", site}}, fake, {}, &error), "select synthetic databases");
        forget();
        open([&](QDialog *manager) {
            require(label(manager, "geoipStatus")->property("status").toString() == "Checked" && label(manager, "geositeStatus")->property("status").toString() == "Checked", "checked rows");
            auto *file = label(manager, "geoipFile");
            require(file->text() != QFileInfo(ip).fileName() && file->text().contains("…")
                && file->toolTip() == QDir::toNativeSeparators(ip), "long names elide with the full path available");
            require(manager->width() == 520, "long names never widen the manager");
            require(manager->findChild<QPushButton *>("geoipActions")->isVisible()
                && manager->findChild<QAction *>("geoipInstall")->isVisible()
                && manager->findChild<QAction *>("geoipChooseAction")->text() == "Choose another file"
                && label(manager, "geoipStatus")->property("line").toString() == "Own file"
                && label(manager, "geoipSource")->text() == "Own file" && !label(manager, "geoipStatus")->isVisible(),
                "own file row names its source");
            auto *details = manager->findChild<QToolButton *>("geodataDetails");
            require(details->isVisible() && details->text() == "File information", "file information offered");
            details->click();
            const QString facts = manager->findChild<QPlainTextEdit *>("geodataInformation")->toPlainText();
            require(facts.contains(QDir::toNativeSeparators(ip)) && facts.contains("2 groups")
                && facts.contains("does not confirm that the service can read"), "structured file facts");
            require(!facts.contains("Loyalsoldier"), "manual files are not attributed to the download source");
        });

        // The pinned release Core answers `unknown command`: keep both files selected.
        qputenv("BIMERON_FAKE_GEODATA", "unsupported");
        forget();
        open([&](QDialog *manager) {
            for (const QString &kind : {QStringLiteral("geoip"), QStringLiteral("geosite")})
                require(label(manager, kind + "Status")->property("status").toString() == "Validation unavailable", "unsupported validator status");
            require(label(manager, "geositeFile")->text() == "sites.dat", "file name survives validator failure");
            manager->findChild<QToolButton *>("geodataDetails")->click();
            const QString facts = manager->findChild<QPlainTextEdit *>("geodataInformation")->toPlainText();
            require(facts.contains("cannot check databases") && facts.contains("unknown command")
                && facts.contains(QDir::toNativeSeparators(fake)), "unsupported validator diagnostics");
            require(!facts.contains("Invalid database"), "unsupported validator is not a corrupt database");
        });

        qputenv("BIMERON_FAKE_GEODATA", "rejected");
        forget();
        open([&](QDialog *manager) {
            require(label(manager, "geoipStatus")->property("status").toString() == "Invalid database", "authoritative rejection");
            manager->findChild<QToolButton *>("geodataDetails")->click();
            require(manager->findChild<QPlainTextEdit *>("geodataInformation")->toPlainText().contains("geodata_invalid"),
                    "rejection reason shown");
        });

        // Mixed: one checked row, one missing file; the success must not clear the other error.
        qputenv("BIMERON_FAKE_GEODATA", "ok");
        forget();
        require(QFile::rename(site, site + ".moved"), "hide site database");
        open([&](QDialog *manager) {
            require(label(manager, "geoipStatus")->property("status").toString() == "Checked" && label(manager, "geositeStatus")->property("status").toString() == "File not found"
                && label(manager, "geositeFile")->text() == "sites.dat", "mixed success and missing file");
            auto *apply = manager->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Apply);
            manager->findChild<QAction *>("geositeClear")->trigger();
            QApplication::processEvents();
            require(label(manager, "geositeFile")->text() == "Not used" && apply->isEnabled(), "disabling changes only the draft");
        });
        require(QFile::rename(site + ".moved", site), "restore site database");

        // A failed update keeps the current file and its status; the attempt is reported separately.
        forget();
        GeoDataFixture::Network network;
        GeoDataDownload download(&network);
        // While a selected row updates, Cancel replaces the narrow row menu and must fit.
        network.responses = {{{}, 200, {}, -1, true}};
        open([&](QDialog *manager) {
            manager->findChild<QAction *>("geositeUpdate")->trigger();
            QApplication::processEvents();
            auto *cancel = manager->findChild<QPushButton *>("geositeCancel");
            require(cancel->isVisible() && cancel->width() >= cancel->sizeHint().width()
                && cancel->mapTo(manager, QPoint(cancel->width(), 0)).x() <= manager->width(), "row Cancel is never clipped");
            cancel->click();
            QApplication::processEvents();
            require(manager->findChild<QPushButton *>("geositeActions")->isVisible(), "cancel restores the row menu");
        }, &download);
        network.responses = {{{}, 429, {}, -1, false, false, QNetworkReply::UnknownContentError}};
        open([&](QDialog *manager) {
            manager->findChild<QAction *>("geoipUpdate")->trigger();
            require(waitFor([&] { return !download.busy("geoip"); }), "update failure completes");
            QApplication::processEvents();
            require(label(manager, "geoipStatus")->property("status").toString() == "Checked" && label(manager, "geoipFile")->toolTip() == QDir::toNativeSeparators(ip)
                && label(manager, "geodataMessage")->text() == "Countries · Update failed. The current file is kept.", "failed update keeps the file");
        }, &download);
        // A downloaded candidate that the validator rejects never replaces the selection.
        network.responses = {{GeoDataFixture::metadata()}, {GeoDataFixture::checksum("candidate")}, {"candidate"}};
        open([&](QDialog *manager) {
            qputenv("BIMERON_FAKE_GEODATA", "rejected");
            manager->findChild<QAction *>("geoipUpdate")->trigger();
            require(waitFor([&] { QApplication::processEvents();
                return !download.busy("geoip") && !label(manager, "geodataMessage")->text().isEmpty(); }), "candidate rejection completes");
            require(label(manager, "geoipStatus")->property("status").toString() == "Checked"
                && label(manager, "geodataMessage")->text() == "Countries · Update failed: Invalid database", "rejected candidate keeps the file");
            qputenv("BIMERON_FAKE_GEODATA", "ok");
        }, &download);
        require(QFile::exists(ip) && QFile::exists(site), "manager never deletes selected files");
        forget();
        // Restore while the synthetic validator is still active, then disable it.
        require(selection->apply(previous, fake, {}, &error), "restore shared selection");
        forget();
        qunsetenv("BIMERON_FAKE_GEODATA");
    }
    // The Settings startup selector writes preferences only on explicit user activation.
    static void autoConnectSelector() {
        QTemporaryDir directory;
        require(directory.isValid(), "selector fixture directory");
        const QByteArray packet("[Profile]\nName = Packet\n[AccessKey]\nSOCKS5 = socks5://localhost:1080\n[Interface]\nMode = proxy\n");
        const QByteArray native("[Profile]\nName = Native\n[IKEv2]\nWindowsProfile = Fixture\nServerName = vpn.invalid\n[Interface]\nMode = vpn\n");
        const QByteArray unsupported("[Profile]\nName = Unsupported\n[AccessKey]\nType = future\n");
        QList<Profile> profiles;
        const auto add = [&](const QString &file, const QString &name, const QByteArray &bytes) {
            const QString path = directory.filePath(file);
            QFile config(path);
            require(config.open(QIODevice::WriteOnly) && config.write(bytes) == bytes.size(), "write selector fixture");
            profiles.append({ProfileStore::identity(path), name, path});
        };
        add("alpha.conf", "Alpha", packet);
        add("same-1.conf", "Same", packet);
        add("same-2.conf", "Same", packet);
        add("native.conf", "Native", native);
        add("unsupported.conf", "Unsupported", unsupported);
        const QString alpha = profiles[0].id, first = profiles[1].id, second = profiles[2].id, nativeId = profiles[3].id;
        QSettings().remove("app/autoConnect");
        QSettings().remove("app/autoConnectProfile");

        MainWindow window;
        window.core_.cancel();
        window.core_.setEndpoint("bimeron-auto-connect-selector-" + QUuid::createUuid().toString());
        for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
        window.autoConnectAttempted_ = true;
        window.store_ = ProfileStore(directory.filePath("profiles"));
        require(window.store_.save(profiles), "save selector fixture");
        auto *selector = window.findChild<QComboBox *>("settingsAutoConnect");
        require(selector && selector == window.autoConnectProfile_ && selector->isEnabled(), "single always-usable selector");
        for (auto *box : window.findChildren<QCheckBox *>())
            require(!box->text().contains("automatically", Qt::CaseInsensitive), "former auto-connect checkbox removed");
        const auto stored = [] {
            const QSettings settings;
            return QVariantList{settings.contains("app/autoConnect"), settings.value("app/autoConnect"),
                                settings.contains("app/autoConnectProfile"), settings.value("app/autoConnectProfile")};
        };
        const auto refreshWithoutWrites = [&](const char *message) {
            const auto before = stored();
            window.refreshProfiles();
            require(stored() == before && window.operation_.isEmpty(), message);
        };
        const auto activate = [&](int index) { emit selector->activated(index); QApplication::processEvents(); };
        const auto enabled = [&](int index) {
            return (selector->model()->index(index, 0).flags() & Qt::ItemIsEnabled) != 0;
        };

        refreshWithoutWrites("initial population creates no preferences");
        require(selector->currentIndex() == 0 && selector->currentText() == "Off" && selector->count() == 5,
                "Off, separator and three eligible profiles");
        require(!enabled(1) && selector->itemData(1).isNull(), "separator is not selectable");
        require(selector->itemData(2) == alpha && selector->itemData(3) == first && selector->itemData(4) == second,
                "eligible profiles keep their order and stable IDs");
        require(selector->findData(nativeId) < 0 && selector->findData(profiles[4].id) < 0,
                "native and non-connectable profiles are excluded");
        require(window.autoConnectHint_->text() == "When Bimeron starts", "startup hint");

        selector->setFocus();
        QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
        QApplication::sendEvent(selector, &down);
        require(selector->currentIndex() == 2 && QSettings().value("app/autoConnect").toBool()
                && QSettings().value("app/autoConnectProfile") == alpha && window.operation_.isEmpty(),
                "keyboard selection skips the separator, enables auto-connect and connects nothing");

        activate(selector->findData(second));
        require(QSettings().value("app/autoConnectProfile") == second && selector->currentData() == second
                && selector->toolTip() == "Same", "duplicate display names resolve to their own IDs");
        activate(0);
        require(!QSettings().value("app/autoConnect").toBool() && QSettings().value("app/autoConnectProfile") == second
                && selector->currentIndex() == 0 && selector->toolTip().isEmpty(), "Off retains the remembered profile");
        refreshWithoutWrites("refresh keeps Off");
        require(selector->currentIndex() == 0, "disabled preference shows Off despite a remembered profile");

        QSettings().setValue("app/autoConnect", true);
        profiles.move(2, 0);
        profiles[0].name = "Renamed";
        require(window.store_.save(profiles), "save renamed fixture");
        refreshWithoutWrites("rename and reorder refresh without writes");
        require(selector->currentData() == second && selector->currentText() == "Renamed" && selector->itemData(2) == second,
                "selection follows the stable ID after rename and reorder");

        for (const QString &missing : {QStringLiteral("removed-profile"), nativeId}) {
            QSettings().setValue("app/autoConnectProfile", missing);
            refreshWithoutWrites("stale selection is preserved");
            require(selector->currentIndex() == 1 && selector->currentText() == "Profile unavailable" && !enabled(1)
                    && selector->itemData(1).isNull() && enabled(0) && selector->count() == 6
                    && window.autoConnectHint_->text().contains("removed"), "unavailable placeholder without fallback");
            activate(1);
            require(QSettings().value("app/autoConnect").toBool() && QSettings().value("app/autoConnectProfile") == missing,
                    "placeholder is never stored as a profile ID");
        }
        QKeyEvent up(QEvent::KeyPress, Qt::Key_Up, Qt::NoModifier);
        QApplication::sendEvent(selector, &up);
        require(selector->currentIndex() == 0 && !QSettings().value("app/autoConnect").toBool()
                && QSettings().value("app/autoConnectProfile") == nativeId, "keyboard Off from the placeholder");

        require(window.store_.save({profiles[3], profiles[4]}), "save ineligible fixture");
        refreshWithoutWrites("empty eligible list refreshes without writes");
        require(selector->count() == 1 && selector->currentIndex() == 0
                && window.autoConnectHint_->text() == "No profiles can connect automatically yet.", "no eligible profiles");
        require(window.store_.save(profiles), "restore eligible fixture");
        refreshWithoutWrites("a new profile does not enable auto-connect");
        require(selector->currentIndex() == 0 && !QSettings().value("app/autoConnect").toBool(), "Off survives new profiles");

        auto *databases = window.findChild<QPushButton *>("settingsGeoData");
        require(databases && databases->isEnabled(), "header database action exists");
        for (QWidget *parent = databases->parentWidget(); parent; parent = parent->parentWidget())
            require(parent->objectName() != "settingsCard", "database action is in the page header, not a preference card");
        QSettings().remove("app/autoConnect");
        QSettings().remove("app/autoConnectProfile");
    }

    static void settingsGeoDataChecking() {
        const QString core = qEnvironmentVariable("BIMERON_GEODATA_CORE");
        if (core.isEmpty()) return;
        QTemporaryDir directory;
        const QString path = directory.filePath("selected.dat");
        QFile file(path); require(file.open(QIODevice::WriteOnly), "selected database fixture");
        file.write(QByteArray::fromHex("0a0e0a02727512080a04cb0071001018")); file.close();
        auto *selection = GeoDataSelection::instance();
        const auto previous = selection->paths();
        QString error;
        require(selection->apply({{"geoip", path}}, core, {}, &error), "select local database");
        MainWindow window; window.core_.cancel();
        window.core_.setEndpoint("bimeron-settings-geodata-" + QUuid::createUuid().toString());
        for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
        window.validationExecutable_ = core;
        auto *action = window.findChild<QPushButton *>("settingsGeoData");
        require(action && !action->text().isEmpty(), "ordinary Settings database action exists");
        const auto open = [&](bool cached, bool missing) {
            QTimer::singleShot(0, &window, [&, cached, missing] {
                auto *manager = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                require(manager && manager->objectName() == "sharedGeoDataDialog", "Settings opens shared manager");
                auto *status = manager->findChild<QLabel *>("geoipStatus");
                auto *bar = manager->findChild<QProgressBar *>("geoipProgress");
                auto *cancel = manager->findChild<QPushButton *>("geoipCancel");
                auto *apply = manager->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Apply);
                require(!bar->isVisible() && !cancel->isVisible() && !apply->isEnabled(), "passive inspection has no transfer UI or unsafe Apply");
                require(status->property("status").toString() == (cached ? "Checked" : "Checking…"), "cached result or explicit initial checking");
                if (cached) require(!selection->catalogsBusy(), "cached reopen starts no Core process");
                require(waitFor([&] { return !selection->catalogsBusy(); }), "passive catalog completes");
                QApplication::processEvents();
                require(status->property("status").toString() == (missing ? "File not found" : "Checked"), "passive validation result");
                require(manager->findChild<QLabel *>("geoipFile")->text() == "selected.dat", "file name stays visible in every state");
                require(!bar->isVisible() && !cancel->isVisible(), "passive success and failure hide progress");
                require(manager->width() == 520, "compact manager width");
                manager->reject();
            });
            action->click();
        };
        open(false, false);
        open(true, false);
        require(QFile::remove(path), "remove selected database fixture");
        open(false, true);
        require(selection->paths().value("geoip") == path, "inspection does not replace shared choices");
        require(selection->apply(previous, core, {}, &error), "restore test selection");
    }
    static void downloadFeedback(const QString &destination = {}) {
        using GeoDataFixture::metadata;
        using GeoDataFixture::checksum;
        GeoDataFixture::Network network;
        network.responses = {{{}, 200, {}, -1, true}, {{}, 429, {}, -1, false, false, QNetworkReply::UnknownContentError}};
        GeoDataDownload download(&network);
        MainWindow parent; parent.core_.cancel();
        parent.core_.setEndpoint("bimeron-feedback-" + QUuid::createUuid().toString());
        for (auto *timer : parent.findChildren<QTimer *>()) timer->stop();
        auto *selection = GeoDataSelection::instance();
        const auto previous = selection->paths();
        const QString core = qEnvironmentVariable("BIMERON_GEODATA_CORE");
        QTemporaryDir directory;
        const QString manual = directory.filePath("manual-geoip.dat");
        const QByteArray bytes = QByteArray::fromHex("0a0e0a02727512080a04cb0071001018");
        if (!core.isEmpty()) {
            QFile file(manual); require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "prior manual file"); file.close();
            QString error; require(selection->apply({{"geoip", manual}}, core, {}, &error), "prior shared selection");
        }
        const auto expected = selection->paths();
        // Install for an empty row (no shipped copy in tests, so it downloads); Update once
        // a Loyalsoldier file is selected.
        const auto startDownload = [](QDialog *manager) {
            auto *update = manager->findChild<QAction *>("geoipUpdate");
            if (update->isVisible()) update->trigger();
            else manager->findChild<QAction *>("geoipInstall")->trigger();
        };
        QTimer::singleShot(500, &parent, [&] {
            auto *manager = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            require(manager, "feedback manager");
            auto *actions = manager->findChild<QPushButton *>("geoipActions");
            auto *cancel = manager->findChild<QPushButton *>("geoipCancel");
            auto *bar = manager->findChild<QProgressBar *>("geoipProgress");
            auto *file = manager->findChild<QLabel *>("geoipFile");
            const auto *status = manager->findChild<QLabel *>("geoipStatus");
            require(waitFor([&] { return !selection->catalogsBusy(); }), "initial prior validation");
            QApplication::processEvents();
            const QString fileBefore = file->text(), statusBefore = status->property("status").toString();
            startDownload(manager); QApplication::processEvents();
            require(!actions->isVisible() && cancel->isVisible() && cancel->isEnabled(), "single Cancel replaces row actions");
            require(!bar->isTextVisible() && bar->isVisible(), "row progress has no percent reservation");
            download.progress("geoip", 50, 100); QApplication::processEvents();
            if (!destination.isEmpty()) require(manager->grab().save(destination + ".transfer.png"), "transfer screenshot");
            cancel->click(); QApplication::processEvents();
            require(!download.busy("geoip") && !bar->isVisible() && actions->isVisible(), "row cancellation restores actions");
            require(file->text() == fileBefore && status->property("status").toString() == statusBefore, "cancellation keeps the current file and status");
            startDownload(manager); network.replies.first()->finish();
            require(waitFor([&] { return !download.busy("geoip"); }), "retry HTTP failure");
            QApplication::processEvents();
            require(file->text() == fileBefore, "failed download keeps the file name");
            auto *message = manager->findChild<QLabel *>("geodataMessage");
            require(core.isEmpty() ? !message->isVisible()
                : message->isVisible() && message->text() == QObject::tr("Countries") + " · " + QObject::tr("Update failed. The current file is kept."),
                "failed attempt reported once, separately from the current file");
            if (core.isEmpty()) require(status->isVisible() && status->property("status").toString() == QObject::tr("Download failed"), "empty row shows the failed download");
            else require(status->property("status").toString() == statusBefore, "failed update keeps the current file status");
            auto *details = manager->findChild<QToolButton *>("geodataDetails");
            require(details->isVisible() && details->focusPolicy() != Qt::NoFocus && !details->accessibleName().isEmpty(), "accessible error disclosure");
            if (!destination.isEmpty()) require(manager->grab().save(destination + ".failure.png"), "error screenshot");
            details->setFocus();
            QKeyEvent space(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
            QKeyEvent release(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
            QApplication::sendEvent(details, &space); QApplication::sendEvent(details, &release);
            auto *information = manager->findChild<QPlainTextEdit *>("geodataInformation");
            require(details->isChecked() && information->isVisible(), "keyboard expands error details");
            const QString facts = information->toPlainText();
            require(facts.contains("Phase: metadata") && facts.contains("HTTP 429") && facts.contains("Qt network code")
                && !facts.contains("SYNTHETIC_") && !facts.contains("token="), "safe detailed error facts");
            if (!destination.isEmpty()) require(manager->grab().save(destination + ".error-popup.png"), "error details screenshot");
            manager->reject();
        });
        manageSharedGeoData(&parent, core, QString(), {}, &download);
        require(selection->paths() == expected, "cancel/failure preserves shared selection");
        if (!core.isEmpty()) {
            network.responses = {{metadata()}, {checksum(bytes)}, {bytes}, {{}, 200, {}, -1, true}};
            QString staged;
            const auto observer = QObject::connect(&download, &GeoDataDownload::candidateReady, &parent,
                [&](QString kind, QString path, QString) {
                staged = path;
                QTimer::singleShot(0, &parent, [&, kind, path] {
                    auto *manager = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                    require(manager && QFile::exists(path), "catalog cancellation owns candidate");
                    const QString key = GeoDataSelection::catalogKey(core, kind, path);
                    manager->findChild<QPushButton *>("geoipCancel")->click();
                    QStringList canceledGroups; QString canceledError;
                    require(!selection->cachedCatalog(core, kind, path, &canceledGroups, &canceledError), "cancellation erases candidate cache");
                    require(!QFile::exists(path) && !download.busy(kind) && !selection->catalogsBusy(), "catalog cancellation stops process and removes candidate");
                    startDownload(manager);
                    selection->catalogResult(key, {"ru"}, {}, GeoDataSelection::CatalogFailure::None); // Late result from canceled validation.
                    require(download.busy(kind) && manager->findChild<QPushButton *>("geoipCancel")->isVisible(), "stale catalog result cannot alter retry");
                    manager->findChild<QPushButton *>("geoipCancel")->click();
                    manager->reject();
                });
            });
            QTimer::singleShot(500, &parent, [&] {
                auto *manager = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                require(manager && waitFor([&] { return !selection->catalogsBusy(); }), "prior catalog settles before retry");
                startDownload(manager);
            });
            manageSharedGeoData(&parent, core, QString(), {}, &download);
            QObject::disconnect(observer);
            require(!staged.isEmpty() && !QFile::exists(staged) && selection->paths() == expected, "catalog cancel preserves previous selection");
            for (const bool valid : {true, false}) {
                const QByteArray candidate = valid ? bytes : QByteArray("invalid protobuf");
                network.responses = {{metadata()}, {checksum(candidate)}, {candidate}};
                QString completedPath;
                const auto capture = QObject::connect(&download, &GeoDataDownload::candidateReady, &parent,
                    [&](QString, QString path, QString) { completedPath = path; });
                QTimer::singleShot(500, &parent, [&] {
                    auto *manager = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                    require(manager && waitFor([&] { return !selection->catalogsBusy(); }), "prior catalog settled");
                    startDownload(manager);
                    require(waitFor([&] { return !completedPath.isEmpty() && !download.busy("geoip") && !selection->catalogsBusy(); }), "candidate completion");
                    QApplication::processEvents();
                    QStringList groups; QString failure;
                    require(!selection->cachedCatalog(core, "geoip", completedPath, &groups, &failure), "completed candidate catalog released");
                    require(!QFile::exists(completedPath), "completed candidate removed");
                    const QString status = manager->findChild<QLabel *>("geoipStatus")->property("status").toString();
                    const QString message = manager->findChild<QLabel *>("geodataMessage")->text();
                    require(status == QObject::tr("Checked") && (valid ? message.isEmpty()
                        : message == QObject::tr("Countries") + " · " + QObject::tr("Update failed: %1").arg(QObject::tr("Invalid database"))),
                        "completion result shown without hiding the current file");
                    manager->reject();
                });
                manageSharedGeoData(&parent, core, QString(), {}, &download);
                QObject::disconnect(capture);
                require(selection->paths() == expected, "completion without Apply preserves selection");
            }
            QFile file(manual); require(file.open(QIODevice::ReadOnly) && file.readAll() == bytes, "cancel/failure preserves manual bytes");
            QString error; require(selection->apply(previous, core, {}, &error), "restore prior test selection");
        }
    }
    static void geoDataReconnect() {
        QTemporaryDir directory;
        require(directory.isValid(), "GeoData reconnect directory");
        auto *selection = GeoDataSelection::instance();
        const auto previous = selection->selection();
        const QString realCore = qEnvironmentVariable("BIMERON_GEODATA_RECONNECT_CORE");
        const QString core = realCore.isEmpty() ? QCoreApplication::applicationFilePath() : realCore;
        if (realCore.isEmpty()) {
            qputenv("BIMERON_FAKE_GEODATA", "ok");
            qputenv("BIMERON_FAKE_GEODATA_RECONNECT", "1");
        }
        const QString path = directory.filePath("vpn.conf");
        const QString oldDatabase = directory.filePath("old.dat");
        const QString oldSiteDatabase = directory.filePath("old-site.dat");
        const auto config = "[Profile]\nVersion=1\nName=Test VPN\n[AccessKey]\nType=shadowsocks\n"
            "Server=example.invalid\nPort=443\nMethod=aes-256-gcm\nPassword=SYNTHETIC\n"
            "[Interface]\nMode=vpn\n[Rule]\nGeoIP=ru\nAction=direct\n[Rule]\nGeoSite=github\nAction=direct\n"
            "[GeoData]\nGeoIPFile=" + oldDatabase.toUtf8() + "\nGeoSiteFile=" + oldSiteDatabase.toUtf8() + "\n";
        const QByteArray oldBytes = QByteArray::fromHex("0a0e0a02727512080a04cb0071001018");
        const QByteArray newBytes = QByteArray::fromHex("0a0e0a02727512080a04c63364001018");
        const QByteArray oldSiteBytes = QByteArray::fromHex("0a180a06676974687562120e0802120a6769746875622e636f6d");
        const QByteArray newSiteBytes = QByteArray::fromHex("0a180a06676974687562120e0802120a6769746875622e6e6574");
        const auto writeDatabase = [](const QString &path, const QByteArray &data) {
            QFile database(path);
            require(database.open(QIODevice::WriteOnly) && database.write(data) == data.size(), "write old database");
        };
        writeDatabase(oldDatabase, oldBytes);
        writeDatabase(oldSiteDatabase, oldSiteBytes);
        const Profile profile{ProfileStore::identity(path), "Test VPN", path};
        const QList<Profile> profiles{profile};
        const auto readProfile = [&] {
            QFile file(path);
            require(file.open(QIODevice::ReadOnly), "read VPN profile");
            return file.readAll();
        };

        QLocalServer server;
        require(server.listen("bimeron-geodata-" + QUuid::createUuid().toString()), "GeoData IPC endpoint");
        MainWindow window;
        window.core_.cancel();
        window.core_.setEndpoint(server.serverName());
        for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
        window.validationExecutable_ = core;
        window.profiles_ = profiles;
        window.profileList_->addItem(profile.name);
        window.profileList_->setCurrentRow(0);
        window.autoConnectAttempted_ = true;
        const QJsonObject capabilities{{"vpn", true}, {"ipv6", true}, {"domain_split", true},
            {"geoip_split", true}, {"geosite_split", true}, {"geodata_schema", "v2ray-protobuf"}, {"daemon_session_guards", true}};
        const auto statusFor = [&](const QString &state, const QString &sessionId, bool active) {
            return QJsonObject{{"State", state}, {"Session", QJsonObject{
                {"id", sessionId}, {"active", active}, {"profile_id", profile.id}, {"mode", "vpn"}}}};
        };
        QJsonObject status = statusFor("connected", "old-session", true);
        QStringList mutations;
        QString expectedPath;
        QString expectedSitePath;
        bool consent = false;
        QObject::connect(&server, &QLocalServer::newConnection, &server, [&] {
            auto *socket = server.nextPendingConnection();
            QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            QObject::connect(socket, &QLocalSocket::readyRead, socket, [&, socket] {
                if (!socket->canReadLine()) return;
                const auto request = QJsonDocument::fromJson(socket->readLine()).object();
                const auto command = request.value("command").toString();
                if (command == "stop") {
                    require(mutations.isEmpty() && readProfile() == config, "stop precedes profile preparation");
                    require(!consent || (request.value("instance") == "geodata-instance"
                        && request.value("session") == "old-session"), "update stop targets the consented session");
                    mutations << command;
                    status = statusFor("disconnected", "old-session", false);
                } else if (command == "start") {
                    require(mutations == QStringList{"stop"} && request.value("config").toString() == path,
                            "one stop before starting the same profile");
                    const QByteArray prepared = readProfile();
                    require(prepared.contains(expectedPath.toUtf8()) && !prepared.contains(oldDatabase.toUtf8())
                            && prepared.contains(expectedSitePath.toUtf8()),
                            "start uses the newly applied database");
                    mutations << command;
                    status = statusFor("connected", "new-session", true);
                }
                const QJsonObject reply{{"version", 1}, {"id", request.value("id")}, {"instance", "geodata-instance"},
                    {"status", status}, {"capabilities", capabilities}};
                socket->write(QJsonDocument(reply).toJson(QJsonDocument::Compact) + '\n');
                socket->flush();
            });
        });
        const auto synchronized = [&] { return window.helloReady_ && !window.statusNeeded_ && !window.core_.busy(); };
        window.poll();
        require(waitFor(synchronized), "GeoData IPC synchronization");

        const auto screens = QApplication::screens();
        const QString platform = QApplication::platformName();
        const bool checkPlacement = platform == "windows" || platform == "offscreen";
        window.show();
        for (const QString action : {QString("now"), QString("later"), QString("escape"), QString("close"), QString("return")}) {
            auto *screen = action == "later" ? screens.last() : screens.first();
            window.move(screen->availableGeometry().topLeft() + QPoint(47, 71));
            if (checkPlacement)
                require(waitFor([&] { return window.screen() == screen; }), "main window reaches the target screen");
            consent = action == "now";
            mutations.clear();
            status = statusFor("connected", "old-session", true);
            window.handleStatus(status);
            require(ProfileStore::writeConfig(path, config), "reset VPN configuration");
            GeoDataSelection::Selection original;
            original.paths["geoip"] = oldDatabase;
            original.sources["geoip"] = GeoDataSelection::Source::Loyalsoldier;
            original.tags["geoip"] = "202601010000";
            original.paths["geosite"] = oldSiteDatabase;
            original.sources["geosite"] = GeoDataSelection::Source::Loyalsoldier;
            original.tags["geosite"] = "202601010000";
            QString error;
            require(selection->apply(original, core, profiles, &error), "select old GeoData");
            require(mutations.isEmpty() && readProfile() == config, "selection alone does not change the VPN");

            bool prompted = false;
            QTimer answer;
            answer.setInterval(10);
            QTimer watchdog;
            watchdog.setSingleShot(true);
            QObject::connect(&watchdog, &QTimer::timeout, &window, [] {
                require(false, "GeoData reconnect dialog and selection timed out");
            });
            QObject::connect(&answer, &QTimer::timeout, &window, [&] {
                auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                if (!box || box->objectName() != "geoDataReconnect") return;
                answer.stop();
                const QPoint parentCenter = window.frameGeometry().center();
                const QPoint dialogCenter = box->frameGeometry().center();
                const QPoint delta = dialogCenter - parentCenter;
                qInfo() << "GeoData reconnect placement:" << action << box->screen()->name()
                        << "main:" << parentCenter << "dialog:" << dialogCenter << "delta:" << delta;
                if (checkPlacement)
                    require(box->screen() == screen && std::abs(delta.x()) <= 1 && std::abs(delta.y()) <= 1,
                            "GeoData reconnect dialog is centered over the main window on the target screen");
                prompted = true;
                expectedPath = selection->paths().value("geoip");
                expectedSitePath = selection->paths().value("geosite");
                require(expectedPath != oldDatabase && mutations.isEmpty() && readProfile() == config
                    && window.sessionId_ == "old-session" && window.state_ == "connected",
                    "download applies before consent without touching the active session");
                require((expectedSitePath == oldSiteDatabase) == (action == "later"),
                        "the prompt follows all applied downloads");
                require(box->defaultButton() && box->escapeButton() == box->defaultButton()
                    && box->buttonRole(box->defaultButton()) == QMessageBox::RejectRole, "Later is default and escape");
                if (action == "close") box->close();
                else if (action == "later") box->defaultButton()->click();
                else if (consent) {
                    window.statusNeeded_ = true;
                    for (auto *button : box->buttons())
                        if (box->buttonRole(button) == QMessageBox::AcceptRole) { button->click(); break; }
                } else {
                    QKeyEvent key(QEvent::KeyPress, action == "escape" ? Qt::Key_Escape : Qt::Key_Return, Qt::NoModifier);
                    QApplication::sendEvent(box, &key);
                }
            });
            answer.start();
            watchdog.start(10000);
            GeoDataFixture::Network network;
            network.responses = {{GeoDataFixture::metadata("geoip", "202601020000")},
                {GeoDataFixture::checksum(newBytes)}, {newBytes}};
            GeoDataDownload download(&network);
            if (action == "later") {
                QTimer::singleShot(0, &window, [&] {
                    auto *manager = QApplication::activeModalWidget();
                    require(manager && manager->objectName() == "sharedGeoDataDialog", "manual GeoData manager");
                    require(waitFor([&] { return !selection->catalogsBusy(); }), "initial manager catalog");
                    manager->findChild<QAction *>("geoipUpdate")->trigger();
                    auto *apply = manager->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Apply);
                    require(waitFor([&] { return apply->isEnabled(); }), "download enables Apply");
                    require(!prompted && selection->paths().value("geoip") == oldDatabase, "draft download awaits Apply");
                    apply->click();
                });
                manageSharedGeoData(&window, core, {}, {}, &download);
            } else {
                network.responses.append({GeoDataFixture::metadata("geosite", "202601020000")});
                network.responses.append({GeoDataFixture::checksum(newSiteBytes, "geosite")});
                network.responses.append({newSiteBytes});
                GeoDataUpdater updater([&] { return core; }, [&] { return profiles; }, &window, &download);
                QObject::connect(&updater, &GeoDataUpdater::updated, &window, [&](const QStringList &kinds) {
                    emit window.geoDataUpdater_->updated(kinds);
                });
                require(updater.check(true) && waitFor([&] { return prompted; }), "automatic update offers reconnection");
            }
            require(prompted, "applied download prompts once");
            watchdog.stop();
            if (!consent) {
                require(mutations.isEmpty() && window.sessionId_ == "old-session" && readProfile() == config,
                        "declining keeps the active VPN and current profile file");
                window.toggleConnection();
                require(waitFor([&] { return window.cleanDisconnected() && synchronized(); }), "manual disconnect");
                window.toggleConnection();
            }
            const bool reconnected = waitFor([&] {
                return mutations.size() == 2 && window.sessionId_ == "new-session" && synchronized();
            }, 10000);
            if (!reconnected)
                qWarning().noquote() << "GeoData reconnect action:" << action << "IPC:" << mutations
                    << "state:" << window.state_ << "operation:" << window.operation_ << window.log_->toPlainText();
            require(reconnected, "updated profile reaches connected after one stop and one start");
        }
        QString error;
        require(selection->apply(previous, core, {}, &error), "restore GeoData selection");
        if (realCore.isEmpty()) {
            qunsetenv("BIMERON_FAKE_GEODATA_RECONNECT");
            qunsetenv("BIMERON_FAKE_GEODATA");
        }
    }

    static void sharedGeoDataPreparation() {
        const QString core = qEnvironmentVariable("BIMERON_GEODATA_CORE");
        if (core.isEmpty()) return;
        QTemporaryDir directory; require(directory.isValid(), "shared profile directory");
        const auto read = [](const QString &path) { QFile f(path); require(f.open(QIODevice::ReadOnly), "read shared profile"); return f.readAll(); };
        const QString ip = directory.filePath("geoip.dat"), updated = directory.filePath("updated.dat");
        // One GeoIP group 'ru', CIDR 203.0.113.0/24.
        const QByteArray bytes = QByteArray::fromHex("0a0e0a02727512080a04cb0071001018");
        for (const auto &path : {ip, updated}) { QFile f(path); require(f.open(QIODevice::WriteOnly), "write shared database"); f.write(bytes); }
        const QByteArray source = "[Profile]\nVersion=1\nName=Shared\n[AccessKey]\nType=shadowsocks\nServer=example.invalid\nPort=443\nMethod=aes-256-gcm\nPassword=SYNTHETIC\n[Interface]\nMode=proxy\n[Routing]\nDefault=proxy\n# retained\n[Rule]\nGeoIP=ru\nAction=direct\n# [Rule]\n# GeoSite=missing\n# Action=block\n";
        const QString first = directory.filePath("first.conf"), second = directory.filePath("second.conf");
        require(ProfileStore::writeConfig(first, source) && ProfileStore::writeConfig(second, source), "create managed profiles");
        const QList<Profile> profiles{{ProfileStore::identity(first), "First", first}, {ProfileStore::identity(second), "Second", second}};
        auto *selection = GeoDataSelection::instance(); const auto previous = selection->paths();
        QString error;
        const QString site = directory.filePath("geosite.dat");
        require(ProfileStore::writeConfig(site, QByteArray::fromHex("0a1c0a0667697468756212120802120e6769746875622e6578616d706c65")), "write github GeoSite fixture");
        require(selection->apply({{"geoip", ip}, {"geosite", site}}, core, profiles, &error), "apply global GeoData");
        require(read(first) == source && read(second) == source, "shared Apply must not rewrite profiles");
        MainWindow window; window.core_.cancel();
        window.core_.setEndpoint("bimeron-shared-test-" + QUuid::createUuid().toString());
        for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
        window.validationExecutable_ = core;
        window.capabilities_ = {{"geoip_split", true}, {"geosite_split", true}, {"geodata_schema", "v2ray-protobuf"}, {"proxy", true}};
        bool causesMatch = true;
        // Exercise the actual modal Raw Save gate, not just preparation after acceptance.
        for (const bool stale : {false, true}) {
            QByteArray original = source;
            original.replace("[Rule]\nGeoIP=ru\nAction=direct\n", "");
            original += " # [FutureDesktop]\n# Opaque=retained\n";
            if (stale) original += "[GeoData]\nGeoIPFile=missing-old.dat\n";
            const QByteArray validDraft = original + "[Rule]\nGeoIP=ru\nAction=direct\n";
            for (const int action : {0, 1, 2, 3, 4}) {
                require(ProfileStore::writeConfig(first, original), "reset Raw Save original");
                window.profiles_ = {profiles.first()};
                bool visited = false, rejected = false;
                QTimer::singleShot(0, &window, [&] {
                    auto *dialog = qobject_cast<ProfileEditorDialog *>(QApplication::activeModalWidget());
                    require(dialog, "actual editProfile modal"); visited = true;
                    auto *tabs = dialog->findChild<QTabWidget *>();
                    tabs->setCurrentIndex(tabs->count() - 1);
                    auto *raw = dialog->findChild<QPlainTextEdit *>("rawConfig");
                    QByteArray draft = validDraft;
                    if (action == 1) draft.replace("GeoIP=ru", "GeoIP=MISSING");
                    if (action == 4) draft = original + "[Rule]\nDomain=example.org\nAction=direct\n[Rule]\nGeoSite=github,MISSING\nAction=direct\n[Rule]\nGeoIP=absent\nAction=direct\n";
                    if (action == 3) draft += "[FutureDesktop]\nOpaque=retained\n";
                    raw->setPlainText(QString::fromUtf8(draft));
                    auto *buttons = dialog->findChild<QDialogButtonBox *>();
                    if (action == 2) {
                        QTimer::singleShot(0, dialog, [] {
                            auto *prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                            require(prompt, "Cancel asks to discard unsaved Raw draft");
                            for (auto *button : prompt->buttons())
                                if (prompt->buttonRole(button) == QMessageBox::DestructiveRole) { button->click(); return; }
                            require(false, "discard action exists");
                        });
                        buttons->button(QDialogButtonBox::Cancel)->click(); return;
                    }
                    // Save reports a rejection either as a message box or, when the Core
                    // publishes structured problems, as the editor's problem dialog.
                    QTimer watchdog;
                    watchdog.setInterval(10);
                    int ticks = 0;
                    QObject::connect(&watchdog, &QTimer::timeout, dialog, [&] {
                        // Fail instead of hanging if Save neither finishes nor reports a problem.
                        require(++ticks < 3000, "Raw Save produced no result within 30 seconds");
                        QWidget *modal = QApplication::activeModalWidget();
                        if (!modal || modal == dialog) return;
                        QString text;
                        if (auto *message = qobject_cast<QMessageBox *>(modal)) text = message->text();
                        else if (modal->objectName() == "coreProblemDialog") text = modal->findChild<QLabel *>("coreProblemText")->text();
                        else require(false, "unexpected dialog during Raw Save");
                        if (action == 0) fprintf(stderr, "Raw validation: %s\n", qPrintable(text));
                        require(action == 1 || action == 3 || action == 4, "valid Raw Save must not show validation error");
                        require(raw->toPlainText().toUtf8() == draft && read(first) == original,
                            "invalid groups and unknown fields retain Raw draft and original");
                        CoreProblem expected;
                        if (action == 1 || action == 4) {
                            expected.code = "geodata_group_unknown";
                            expected.section = "Rule";
                            expected.field = action == 4 ? "GeoSite" : "GeoIP";
                            expected.rule = action == 4 ? 2 : 1;
                            causesMatch &= text.contains("missing", Qt::CaseSensitive);
                        } else {
                            expected.code = "section_unknown";
                            expected.line = draft.left(draft.lastIndexOf("[FutureDesktop]")).count('\n') + 1;
                        }
                        auto *details = modal->findChild<QPlainTextEdit *>("coreProblemDetails");
                        const QString location = details ? details->toPlainText().section('\n', 0, 0) : QString();
                        causesMatch &= location == coreProblemDetails(expected);
                        qInfo().noquote() << "Raw Save stale" << stale << location << text;
                        rejected = true;
                        // Close without the problem dialog's navigation action.
                        static_cast<QDialog *>(modal)->reject();
                        QTimer::singleShot(0, dialog, [dialog] { dialog->QDialog::reject(); });
                    });
                    watchdog.start();
                    buttons->button(QDialogButtonBox::Save)->click();
                });
                window.editProfile(0);
                require(visited && ((action != 1 && action != 3 && action != 4) || rejected), "Raw modal regression completed");
                const auto saved = read(first);
                if (action == 0) {
                    require(saved.contains(ip.toUtf8()) && !saved.contains("missing-old.dat")
                        && saved.contains("GeoIP=ru") && saved.contains("# retained")
                        && saved.contains(" # [FutureDesktop]\n# Opaque=retained"),
                        "Raw Save materializes shared selection and preserves opaque content");
                } else require(saved == original, "invalid Save and Cancel preserve original bytes");
            }
        }
        require(ProfileStore::writeConfig(first, source), "restore preparation profile");
        require(window.prepareSharedGeoData(first, &error), "prepare first shared profile");
        require(read(first).contains(ip.toUtf8()) && read(first).contains("# retained") && read(first).contains("# GeoSite=missing"), "materialize only active kinds without losing blocks");
        require(read(second) == source && ProfileStore::identity(first) == profiles.first().id, "preserve inactive profile bytes and original identity");
        require(window.prepareSharedGeoData(second, &error) && read(second).contains(ip.toUtf8()), "second profile reuses shared file");
        const QByteArray secondSaved = read(second);
        ProfileEditorDialog editor(QString::fromUtf8(read(first)), window.capabilities_, nullptr, {}, core, first);
        auto *name = editor.findChild<ProfileNameEdit *>("profileName");
        require(name, "editor name field"); name->setText("Unsaved unrelated name");
        require(selection->apply({{"geoip", updated}}, core, profiles, &error), "update shared path");
        require(name->text() == "Unsaved unrelated name" && read(second) == secondSaved, "global Apply preserves unsaved controls and inactive files");
        QTimer::singleShot(500, &editor, [&] {
            auto *manager = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            require(manager && manager->objectName() == "sharedGeoDataDialog", "shared manager cancellation fixture");
            require(manager->findChild<QLabel *>("geoipStatus")->property("status").toString() == "Checked", "manual shared candidate is checked");
            QFile corrupt(updated); require(corrupt.open(QIODevice::WriteOnly), "modify manual candidate"); corrupt.write("invalid"); corrupt.close();
            QTimer::singleShot(500, manager, [manager] {
                require(manager->findChild<QLabel *>("geoipStatus")->property("status").toString() == "Invalid database", "manual mutation invalidates the checked state");
                require(!manager->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Apply)->isEnabled(), "invalid candidate disables Apply");
                manager->reject();
            });
        });
        editor.findChild<QPushButton *>("manageDatabases")->click();
        require(selection->paths().value("geoip") == updated && read(second) == secondSaved, "manager Cancel preserves settings and profile bytes");
        { QFile restore(updated); require(restore.open(QIODevice::WriteOnly), "restore manual candidate"); restore.write(bytes); }

        const auto beforeReadOnly = read(first);
        const auto permissions = QFile::permissions(first);
        require(QFile::setPermissions(first, QFileDevice::ReadOwner), "read-only profile fixture");
        require(!window.prepareSharedGeoData(first, &error) && read(first) == beforeReadOnly, "read-only stale profile blocks preparation without writing");
        require(QFile::setPermissions(first, permissions), "restore profile permissions");
        require(window.prepareSharedGeoData(first, &error) && read(first).contains(updated.toUtf8()), "stale references corrected before Start");
        QByteArray invalid = source; invalid.replace("GeoIP=ru", "GeoIP=missing");
        require(ProfileStore::writeConfig(first, invalid), "write invalid fixture");
        require(!window.prepareSharedGeoData(first, &error) && read(first) == invalid, "failed preparation preserves profile bytes");
        require(ProfileStore::writeConfig(first, "[Profile]\nName=No GeoData\n"), "non GeoData fixture");
        window.validationExecutable_ = "missing-core";
        require(window.prepareSharedGeoData(first, &error) && read(first) == "[Profile]\nName=No GeoData\n", "unrelated profile does not require document bridge");
        editor.QDialog::reject();
        require(selection->apply(previous, core, {}, &error), "restore shared test settings");
        require(causesMatch, "Raw Save reports the materialized profile rejection cause");
    }
    static void captureGeoSite(QWidget *parent, const QString &destination) {
        auto settleSearch = [] {
            QEventLoop loop; QTimer::singleShot(200, &loop, &QEventLoop::quit); loop.exec();
        };
        const QString catalogPath = qEnvironmentVariable("BIMERON_GEOSITE_IDS");
        if (!catalogPath.isEmpty()) {
            QFile catalogFile(catalogPath); require(catalogFile.open(QIODevice::ReadOnly), "catalog IDs fixture");
            QStringList catalog;
            for (const auto &id : QJsonDocument::fromJson(catalogFile.readAll()).array()) catalog.append(id.toString().toLower());
            GeoSitePicker picker(parent, catalog, {"category-games-!cn", "youtube", "missing-fixture"}, {});
            picker.findChild<QListWidget *>("geoSiteSections")->setCurrentRow(2);
            // A hidden parent has no reliable monitor placement on multi-screen hosts.
            // Anchor every DPR sample to the primary screen before native creation.
            auto *captureScreen = QApplication::primaryScreen();
            picker.setScreen(captureScreen);
            picker.move(captureScreen->availableGeometry().topLeft() + QPoint(24, 24));
            picker.show(); settleSearch();
            require(picker.grab().save(destination + ".catalog.png"), "native catalog preview");
            auto *topics = picker.findChild<QComboBox *>("geoSiteTopics");
            topics->setCurrentIndex(topics->findData("2-video"));
            settleSearch();
            require(picker.grab().save(destination + ".topic.png"), "native topic preview");
            for (const QString &topicId : {QString("3-operating-systems"), QString("3-updates-drivers"), QString("4-business-crm"), QString("5-weather"), QString("4-ai")}) {
                picker.findChild<QListWidget *>("geoSiteSections")->setCurrentRow(topicId == "4-ai" ? 7 : topicId.startsWith("4-") ? 4 : topicId.startsWith("5-") ? 5 : 3);
                topics->setCurrentIndex(topics->findData(topicId));
                require(topics->currentData() == topicId, "OS split capture selects actual topic");
                settleSearch();
                require(picker.grab().save(destination + "." + topicId + ".png"), "native OS split preview");
            }
            for (const QString &query : {QString("AI"), QString::fromUtf8("ИИ"), QString("Codex"), QString("Claude"), QString("928Net"), QString("RU-CENTER"), QString("CNET"), QString("madshi"), QString("PayPal"), QString("NVIDIA"), QString("xiaomi-ai")}) {
                picker.findChild<QLineEdit *>()->setText(query);
                settleSearch();
                require(picker.grab().save(destination + ".search-" + query + ".png"), "native bilingual topic search preview");
            }
            picker.findChild<QLineEdit *>()->clear();
            for (int section : {6, 7, 8}) {
                picker.findChild<QListWidget *>("geoSiteSections")->setCurrentRow(section);
                settleSearch();
                require(picker.grab().save(destination + ".section-" + QString::number(section) + ".png"), "native eight-section preview");
            }
            for (const QString &id : {QString("google"), QString("youtube"), QString("github"), QString("neuralink")}) {
                picker.findChild<QListWidget *>("geoSiteSections")->setCurrentRow(geoSiteEntries().value(id).section + 1);
                picker.findChild<QLineEdit *>()->setText(id);
                settleSearch();
                require(picker.grab().save(destination + ".distinction-" + id + ".png"), "native ecosystem/product distinction");
            }
            // Capture every newly placed mixed-scope record by exact original ID.
            for (const QString &id : QStringList{"8btc", "cnet", "falungong", "filimo", "hainanairlines", "hinet", "hisense", "hkbn", "hketgroup", "hupu", "icable", "idg", "ifanr", "kkbox", "kuaishou", "ltn", "madshi", "mega", "nvidia", "okaapps", "oschina", "paypal", "phoenix", "pornhub", "protonmail", "quora", "renren", "secom", "sharethis", "sina", "sohu", "tbank-ru", "uc", "verizon", "vivo", "wiwide", "x", "xiaoheihe", "xiaohongshu", "zhangtao"}) {
                picker.findChild<QLineEdit *>()->setText(id);
                settleSearch();
                require(picker.grab().save(destination + ".mixed-" + id + ".png"), "native mixed-scope preview");
            }
            picker.findChild<QLineEdit *>()->clear();
            picker.findChild<QListWidget *>("geoSiteSections")->setCurrentRow(9);
            settleSearch();
            require(picker.grab().save(destination + ".unknown.png"), "native unknown preview");
            picker.findChild<QPushButton *>("geoSiteSelectionCount")->click();
            settleSearch();
            require(picker.grab().save(destination + ".selected.png"), "native selected preview");
            auto *selectedMode = picker.findChild<QPushButton *>("geoSiteSelectionCount");
            auto *query = picker.findChild<QLineEdit *>();
            query->setText("youtube"); settleSearch();
            require(picker.grab().save(destination + ".selected-search.png"), "native selected search intersection");
            query->setText("fixture-no-match"); settleSearch();
            require(picker.grab().save(destination + ".selected-empty.png"), "native selected no-match state");
            query->clear();
            selectedMode->click();
            query->setText("a"); settleSearch();
            require(picker.grab().save(destination + ".grouped-search.png"), "native grouped global search and clear button");
            query->clear();
            picker.resize(590, 350); settleSearch();
            if (picker.size() != QSize(590, 350))
                fprintf(stderr, "Picker minimum: %dx%d, hint %dx%d, DPR %.6f, screen %s\n",
                    picker.width(), picker.height(), picker.minimumSizeHint().width(), picker.minimumSizeHint().height(),
                    picker.devicePixelRatioF(), qPrintable(picker.screen()->name()));
            require(picker.size() == QSize(590, 350), "minimum picker geometry");
            require(picker.grab().save(destination + ".minimum.png"), "native minimum picker preview");
            QFile geometry(destination + ".catalog.json");
            require(geometry.open(QIODevice::WriteOnly), "catalog geometry log");
            geometry.write(QJsonDocument(QJsonObject{{"dpr", picker.devicePixelRatioF()},
                {"width", picker.width()}, {"height", picker.height()},
                {"screen", picker.screen()->name()},
                {"sectionsWidth", picker.findChild<QListWidget *>("geoSiteSections")->width()},
                {"topicWidth", topics->width()}}).toJson());
            picker.reject();
        }
    }
    // Acceptance: recovery controls remain within the window or scroll content.
    static int recoveryGeometry(QApplication &app, QString path) {
        require(app.arguments().contains("--visual-check") && !path.isEmpty(), "isolated recovery capture");
        class Translator final : public QTranslator {
        public:
            QJsonObject strings;
            QString translate(const char *, const char *text, const char *, int) const override { return strings.value(QString::fromUtf8(text)).toString(); }
            bool isEmpty() const override { return strings.isEmpty(); }
        } translator;
        QFile translations(QFileInfo(QString::fromUtf8(__FILE__)).dir().filePath("../assets/translations/ru.json"));
        require(translations.open(QIODevice::ReadOnly), "geometry translations");
        translator.strings = QJsonDocument::fromJson(translations.readAll()).object();
        if (!app.arguments().contains("--geometry-english")) app.installTranslator(&translator);
        const int themeArgument = app.arguments().indexOf("--geometry-theme");
        if (themeArgument >= 0) QSettings().setValue("app/theme", app.arguments().value(themeArgument + 1));
        applyThemePalette(app);
        MainWindow window;
        window.core_.cancel();
        window.developerMode_ = true;
        window.core_.setEndpoint("bimeron-geometry-" + QUuid::createUuid().toString());
        for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
        for (auto *list : window.findChildren<QListWidget *>())
            if (!list->count()) list->addItems({QString::fromUtf8("Основной сервер\nVLESS → Системный VPN"), QString::fromUtf8("Резервный сервер\nVLESS → Системный VPN")});
        window.resize(720, 600);
        auto *captureScreen = QApplication::primaryScreen();
        window.setScreen(captureScreen);
        window.move(captureScreen->availableGeometry().topLeft() + QPoint(40, 40));
        window.coreManagement_->setScreen(captureScreen);
        window.coreManagement_->move(captureScreen->availableGeometry().topLeft() + QPoint(80, 80));
        window.show();
        QJsonArray observations;
        const auto capture = [&](QString state, QWidget *surface) {
            QEventLoop loop;
            QTimer::singleShot(300, &loop, &QEventLoop::quit);
            loop.exec();
            for (auto *button : surface->findChildren<QAbstractButton *>()) {
                if (!button->isVisibleTo(surface)) continue;
                QWidget *bounds = surface;
                for (auto *parent = button->parentWidget(); parent && parent != surface; parent = parent->parentWidget())
                    if (auto *scroll = qobject_cast<QScrollArea *>(parent)) { bounds = scroll->widget(); break; }
                require(bounds && bounds->rect().contains(QRect(button->mapTo(bounds, QPoint()), button->size())),
                        "actionable control inside window or scroll content");
            }
            const QPixmap shot = surface->grab();
            require(shot.save(path + "." + state + ".png"), "native recovery screenshot");
            observations.append(QJsonObject{{"state", state}, {"width", surface->width()}, {"height", surface->height()},
                {"dpr", shot.devicePixelRatioF()}, {"pixelWidth", shot.width()}, {"pixelHeight", shot.height()}});
        };
        window.startupPreparationPending_ = true;
        window.helloReady_ = false;
        window.statusNeeded_ = true;
        window.updateCoreAvailability();
        capture("preparing", &window);
        window.startupPreparationPending_ = false;
        window.helloReady_ = true;
        window.statusNeeded_ = false;
        window.state_ = "disconnected";
        window.connectionLabel_->setText(QObject::tr("Disconnected"));
        window.updateCoreAvailability();
        capture("ready", &window);
        window.helloReady_ = false;
        window.serviceObservation_ = MainWindow::ServiceObservation::Stopped;
        window.serviceStatusLabel_->setText(QObject::tr("stopped"));
        window.updateCoreAvailability();
        capture("error", &window);
        window.settingsNavigation_->click();
        capture("settings", &window);
        window.openCoreManagement();
        require(window.coreManagement_, "management dialog");
        require(window.coreManagement_->findChildren<QDialog *>().isEmpty(), "service actions never open a nested empty management dialog");
        capture("dialog", window.coreManagement_);
        auto *details = window.coreManagement_->findChild<QPushButton *>("coreManagementDetailsToggle");
        require(details && window.coreManagement_->findChildren<QScrollArea *>().isEmpty(), "recovery dialog has no scroll areas");
        require(!window.repairFindings_->isVisibleTo(window.coreManagement_)
            && !window.repairRefresh_->isVisibleTo(window.coreManagement_),
            "collapsed repair excludes findings and refresh");
        require(details->mapTo(window.coreManagement_, QPoint()).y()
            == window.coreManagementClose_->mapTo(window.coreManagement_, QPoint()).y(),
            "Details and Close share one footer");
        const QSize collapsed = window.coreManagement_->size();
        window.serviceStartBlock_ = DevelopmentCore::StartBlock::CleanupUnconfirmed;
        window.startupDiagnostic_ = QObject::tr("System service start is blocked: a local core, session lock or unverified recovery state may remain.");
        window.updateCoreAvailability();
        details->click();
        capture("dialog-expanded", window.coreManagement_);
        require(window.repairFindings_->isVisibleTo(window.coreManagement_), "findings appear only in Details");
        require(window.coreManagement_->height() > collapsed.height(), "expanded dialog fits additional content");
        require(window.coreManagement_->minimumSize() == window.coreManagement_->maximumSize(), "dialog cannot be resized manually");
        details->click();
        window.serviceStartBlock_ = DevelopmentCore::StartBlock::None;
        window.startupDiagnostic_.clear();
        window.updateCoreAvailability();
        capture("dialog-collapsed", window.coreManagement_);
        require(window.coreManagement_->size() == collapsed, "collapsing restores content-sized bounds");
        for (bool available : {false, true}) {
            window.repairSnapshotTest_ = [available](auto &snapshot) {
                snapshot.helperAvailable = available;
                snapshot.helperTrusted = false;
            };
            window.updateCoreAvailability();
            require(window.repairDiagnosis_.cause == (available ? ConnectionRepair::Cause::ComponentsUntrusted
                                                               : ConnectionRepair::Cause::ComponentsMissing),
                    "helper evidence selects consistent cause");
            const QString name = available ? "untrusted-helper" : "missing-helper";
            capture(name + "-collapsed", window.coreManagement_);
            details->click();
            capture(name + "-expanded", window.coreManagement_);
            require(window.serviceInstallButton_->isHidden() && window.serviceStartButton_->isHidden(),
                    "contextual commands stay hidden in expanded details");
            require(window.coreManagement_->findChildren<QDialog *>().isEmpty(), "no nested management modal");
            details->click();
        }
        window.repairSnapshotTest_ = {};
        window.updateCoreAvailability();
        window.repairSnapshotTest_ = [](auto &snapshot) { snapshot.interrupted = true; };
        window.updateCoreAvailability();
        capture("interrupted", window.coreManagement_);
        window.repairSnapshotTest_ = {};
        window.probeCategory_ = "malformed-response";
        window.probeExitCode_ = 7;
        window.probeDurationMs_ = 23;
        window.probeObservedAt_ = QDateTime::currentMSecsSinceEpoch();
        window.updateCoreAvailability();
        details->click();
        capture("probe-failure-expanded", window.coreManagement_);
        details->click();
        window.probeCategory_.clear();
        window.repairCommandPending_ = true;
        window.serviceCommandDescription_ = QObject::tr("Confirming cleanup");
        window.updateCoreAvailability();
        capture("executing", window.coreManagement_);
        window.repairCommandStarted_ = window.pollClock_.elapsed();
        window.repairWatchdogMs_ = 0;
        window.updateCoreAvailability();
        capture("helper-watchdog", window.coreManagement_);
        window.coreManagement_->hide();
        window.openCoreManagement();
        capture("helper-watchdog-reopened", window.coreManagement_);
        window.repairCommandPending_ = false;
        window.repairCommandStarted_ = -1;
        window.repairWatchdogExpired_ = false;
        window.repairWatchdogMs_ = 120000;
        window.updateCoreAvailability();

        for (const auto state : {MainWindow::ServiceObservation::Missing, MainWindow::ServiceObservation::Running,
                                MainWindow::ServiceObservation::Unknown, MainWindow::ServiceObservation::Failed}) {
            window.serviceObservation_ = state;
            window.updateCoreAvailability();
            capture(QString("remedy-%1").arg(int(state)), window.coreManagement_);
        }
        window.serviceStartBlock_ = DevelopmentCore::StartBlock::LockOccupied;
        window.updateCoreAvailability();
        capture("unknown-owner", window.coreManagement_);
        window.settingsRetry_->click();
        capture("unknown-discovery", window.coreManagement_);
        window.serviceStartBlock_ = DevelopmentCore::StartBlock::None;
        window.availabilityFailure_ = CoreClient::Failure::Incompatible;
        window.updateCoreAvailability();
        capture("incompatible", window.coreManagement_);
        window.availabilityFailure_ = CoreClient::Failure::Transport;
        window.repairFailure_ = QObject::tr("Network cleanup could not be confirmed");
        window.updateCoreAvailability();
        capture("failed", window.coreManagement_);
        window.repairFailure_.clear();
        window.availabilityVerificationDeadline_ = window.pollClock_.elapsed() + 30000;
        window.updateCoreAvailability();
        capture("verification", window.coreManagement_);
        window.helloReady_ = true;
        window.statusNeeded_ = false;
        window.updateCoreAvailability();
        capture("success", window.coreManagement_);
        QFile log(path + ".json");
        require(log.open(QIODevice::WriteOnly), "recovery geometry log");
        log.write(QJsonDocument(observations).toJson());
        app.removeTranslator(&translator);
        return 0;
    }

    static int profileGeometry(QApplication &app, const QString &destination) {
        class Translator final : public QTranslator {
        public:
            QJsonObject strings;
            QString translate(const char *, const char *text, const char *, int) const override { return strings.value(QString::fromUtf8(text)).toString(); }
            bool isEmpty() const override { return strings.isEmpty(); }
        } translator;
        QFile translations(QFileInfo(QString::fromUtf8(__FILE__)).dir().filePath("../assets/translations/ru.json"));
        require(translations.open(QIODevice::ReadOnly), "geometry translations");
        translator.strings = QJsonDocument::fromJson(translations.readAll()).object();
        if (!app.arguments().contains("--geometry-english")) app.installTranslator(&translator);
        const int themeArgument = app.arguments().indexOf("--geometry-theme");
        if (themeArgument >= 0) QSettings().setValue("app/theme", app.arguments().value(themeArgument + 1));
        applyThemePalette(app);
        if (app.arguments().contains("--d3-only")) {
            MainWindow window;
            auto plan = NativeIKEv2SessionTest::publicPlan();
            plan.insert("authentication", "IKEv2 only; EAP-MSCHAPv2; no automatic redial");
            plan.insert("ipsec", "IKE AES256/SHA256/DH14; ESP AES256/SHA256; no PFS");
            plan.insert("credentials", "Profile preparation does not read or write credentials.");
            plan.insert("trust", "Administrator-managed CA validation; no trust policy changes.");
            plan.insert("ipv6_routes", QJsonArray{"::/1", "8000::/1"});
            auto *dialog = ProfileEditorDialog::nativeConfirmation(&window, "fixture", "vpn.example", "remove", true, plan);
            dialog->show(); QCoreApplication::processEvents();
            require(dialog->grab().save(destination), "complete D3 plan capture");
            delete dialog;
            NativeIKEv2SessionTest::Fixture provision;
            window.bindNativeController(&provision.controller);
            window.nativeActions_.select("fixture", "vpn.example", "remove");
            provision.controller.setLaunchGates({true,true,true,true});
            window.nativeActions_.preview(); NativeIKEv2SessionTest::startProvision(provision);
            window.show(); QCoreApplication::processEvents();
            require(window.connectionLabel_->wordWrap(), "native connection status wraps");
            require(window.connectionLabel_->isVisible() && window.connectionLabel_->text().contains(MainWindow::tr("Windows profile plan is ready for review.")), "localized review status visible");
            require(window.controlBlocked(), "review retains packet blocking");
            require(window.grab().save(destination + ".review.png"), "D3 review capture");
            for (const auto &code : {QString("ikev2_profile_preview_changed"), QString("ikev2_profile_rollback_incomplete_manual_review_required"), QString("native_operation_failed")}) {
                auto reply = provision.reply(); reply.insert("operation", "failed"); reply.insert("error", code);
                provision.observe(reply); QCoreApplication::processEvents();
                const QString expected = code == "ikev2_profile_preview_changed"
                    ? MainWindow::tr("Windows profile plan changed. A fresh review is required.")
                    : MainWindow::tr("Windows profile operation failed. Manual review is required.");
                require(window.connectionLabel_->isVisible() && window.connectionLabel_->text().contains(expected), "localized failure status visible");
                require(window.controlBlocked(), "provisioning blocks packet connection");
                require(window.grab().save(destination + "." + code + ".png"), "D3 failure capture");
            }
            provision.controller.cancelExchange(); QCoreApplication::processEvents();
            require(window.controlBlocked(), "unknown retains packet blocking");
            require(window.connectionLabel_->isVisible() && window.connectionLabel_->text().contains(MainWindow::tr("Windows profile outcome is unknown. Manual review is required.")), "localized unknown status visible");
            require(window.grab().save(destination + ".unknown.png"), "D3 unknown capture");
            app.removeTranslator(&translator); return 0;
        }
        downloadFeedback(destination);
        MainWindow window;
        window.core_.cancel();
        if (app.arguments().contains("--geosite-only")) {
            require(!qEnvironmentVariable("BIMERON_GEOSITE_IDS").isEmpty(), "real catalog for isolated picker captures");
            captureGeoSite(&window, destination);
            app.removeTranslator(&translator);
            return 0;
        }
        window.developerMode_ = true;
        window.core_.setEndpoint("bimeron-geometry-" + QUuid::createUuid().toString());
        for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
        QTemporaryDir directory;
        require(directory.isValid(), "geometry directory");
        const QString path = directory.filePath("profile.conf");
        require(ProfileStore::writeConfig(path, "[Profile]\nVersion=1\nName=Size\n[AccessKey]\nSSConf=ssconf://example.invalid\n[Interface]\nMode=vpn\n"
            "[Rule]\nGeoIP=cloudflare,private,ru\nAction=direct\n[Rule]\nGeoSite=github,youtube,google\nAction=proxy\n"), "geometry profile");
        window.profiles_ = {{"geometry", "Size", path}};
        window.capabilities_ = {{"vpn", true}, {"proxy", true}, {"ip_split", true}, {"domain_split", true}, {"ipv6", true}, {"kill_switch", true},
            {"geoip_split", true}, {"geosite_split", true}, {"geodata_schema", "v2ray-protobuf"}};
        window.validationExecutable_ = qEnvironmentVariable("BIMERON_GEODATA_CORE");
        QJsonArray observations;
        const auto capture = [&] {
            auto *dialog = qobject_cast<ProfileEditorDialog *>(QApplication::activeModalWidget());
            require(dialog, "geometry modal editor");
            QJsonArray widgets;
            QList<QWidget *> all{dialog};
            all.append(dialog->findChildren<QWidget *>());
            for (auto *widget : all) {
                const QSize hint = widget->minimumSizeHint();
                if (widget == dialog || hint.height() > 200 || widget->minimumHeight() > 200 || qobject_cast<QTabWidget *>(widget))
                    widgets.append(QJsonObject{{"class", widget->metaObject()->className()}, {"name", widget->objectName()},
                        {"visible", widget->isVisibleTo(dialog)}, {"width", widget->width()}, {"height", widget->height()},
                        {"minimumWidth", widget->minimumWidth()}, {"minimumHeight", widget->minimumHeight()},
                        {"hintWidth", hint.width()}, {"hintHeight", hint.height()},
                        {"layoutMinimumHeight", widget->layout() ? widget->layout()->minimumSize().height() : -1},
                        {"sizeHintHeight", widget->sizeHint().height()},
                        {"heightForWidth", widget->heightForWidth(widget->width())},
                        {"layoutHeightForWidth", widget->layout() ? widget->layout()->totalHeightForWidth(widget->width()) : -1}});
            }
            observations.append(QJsonObject{{"width", dialog->width()}, {"height", dialog->height()}, {"dpr", dialog->devicePixelRatioF()}, {"widgets", widgets}});
            return dialog;
        };
        QTimer::singleShot(0, &window, [&] { capture(); });
        QTimer::singleShot(500, &window, [&] {
            auto *dialog = capture();
            auto *tabs = dialog->findChild<QTabWidget *>();
            require(tabs, "geometry tabs");
            for (int index = 0; index < tabs->count(); ++index) {
                if (!tabs->isTabVisible(index) || !tabs->isTabEnabled(index)) continue;
                tabs->setCurrentIndex(index);
                QApplication::processEvents();
                require(dialog->size() == QSize(680, 520), "switching tabs must not grow the dialog");
            }
            tabs->setCurrentIndex(0);
            QApplication::processEvents();
            require(dialog->grab().save(destination), "geometry screenshot");
            require(!window.styleSheet().isEmpty() && !QPixmap(":/icons/check.xpm").isNull()
                && !QPixmap(":/icons/chevron-down.xpm").isNull(), "real application style and embedded picker icons");
            auto *table = dialog->findChild<QTableWidget *>();
            if (!window.validationExecutable_.isEmpty()) {
            require(table && table->rowCount() == 2, "synthetic GeoIP and GeoSite table rows");
            for (int index = 0; index < tabs->count(); ++index)
                if (tabs->widget(index)->isAncestorOf(table)) tabs->setCurrentIndex(index);
            QApplication::processEvents();
            require(table->isVisible() && dialog->size() == QSize(680, 520), "compact visible routing table");
            require(dialog->grab().save(destination + ".routing.png"), "styled routing table screenshot");
            for (int row = 0; row < 2; ++row) {
                auto *target = qobject_cast<QLineEdit *>(table->cellWidget(row, 2));
                require(target && !target->actions().isEmpty() && !target->actions().first()->icon().isNull(), "actual destination picker action");
                const QStringList ids = target->property("groupIds").toString().split(',');
                require(ids.size() == 3, "manual picker IDs");
                for (int pass = 0; pass < 2; ++pass) {
                    QTimer::singleShot(100, dialog, [&, row, pass] {
                        auto *popup = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                        require(popup && popup != dialog && popup->parentWidget() == dialog, "actual inherited-style group popup");
                        auto *list = row == 0 ? popup->findChild<QListWidget *>() : popup->findChild<QListWidget *>("geoSiteGroups");
                        auto *search = popup->findChild<QLineEdit *>();
                        require(list && search && list->sizeHintForRow(0) < 48, "compact native group rows");
                        int groupCount = 0;
                        for (int i = 0; i < list->count(); ++i) groupCount += list->item(i)->data(Qt::UserRole).isValid();
                        require(groupCount == (pass == 0 ? 3 : 2), "all source IDs present independently of metadata headings");
                        require(popup->width() == (row == 0 ? 440 : 728) && popup->height() == (row == 0 ? 420 : 473), "compact group popup geometry");
                        if (row == 0) {
                            QListWidgetItem *russia = nullptr;
                            for (int index = 0; index < list->count(); ++index)
                                if (list->item(index)->data(Qt::UserRole).toString() == "ru") russia = list->item(index);
                            require(russia, "country search fixture");
                            require(russia->text().startsWith(QObject::tr("Russia") + " (RU)"), "country follows active translator");
                            for (const QString &query : {QString("Russia"), QString::fromUtf8("Россия"), QString("RU")}) {
                                search->setText(query);
                                require(!russia->isHidden(), "both country languages and code match independently of UI language");
                            }
                            search->clear();
                        }
                        if (row == 0 && pass == 0) {
                            require(list->item(0)->checkState() == Qt::Checked, "manual selected group starts checked");
                            list->setCurrentRow(0); list->setFocus();
                            QKeyEvent space(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
                            QApplication::sendEvent(list, &space);
                            require(list->item(0)->checkState() == Qt::Unchecked, "Space toggles native check state");
                            search->setText("fixture-no-matching-group");
                            require(list->item(0)->isHidden() && list->item(1)->checkState() == Qt::Checked, "search preserves hidden selections");
                            search->clear();
                        } else if (row == 0) {
                            require(list->item(0)->data(Qt::UserRole).toString() == ids.at(1)
                                && list->item(1)->data(Qt::UserRole).toString() == ids.at(2)
                                && list->item(0)->checkState() == Qt::Checked
                                && list->item(1)->checkState() == Qt::Checked, "reopened picker places checked groups first");
                        }
                        if (row == 1 && pass == 0) {
                            for (int i = 0; i < list->count(); ++i)
                                if (list->item(i)->data(Qt::UserRole) == ids.first()) list->item(i)->setCheckState(Qt::Unchecked);
                        }
                        QApplication::processEvents();
                        const QString suffix = row == 0 ? ".groups.png" : ".geosite-groups.png";
                        if (pass == 0) require(popup->grab().save(destination + suffix), "styled native group popup screenshot");
                        popup->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
                    });
                    target->actions().first()->trigger();
                    require(target->property("groupIds").toString() == ids.mid(1).join(','), "picker acceptance preserves selected IDs");
                }
            }
            }
            captureGeoSite(&window, destination);
            QFile log(destination + ".json");
            require(log.open(QIODevice::WriteOnly), "geometry log");
            log.write(QJsonDocument(observations).toJson()); log.close();
            auto *manage = dialog->findChild<QPushButton *>("manageDatabases");
            require(manage, "database manager action");
            QTimer::singleShot(500, dialog, [&] {
                auto *manager = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                require(manager && manager->objectName() == "sharedGeoDataDialog", "actual database modal path");
                require(manager->width() >= 440 && manager->width() <= 540 && manager->height() <= 340,
                    "database manager must remain compact after native layout events");
                require(!manager->windowIcon().isNull(), "manager uses real application icon");
                require(manager->grab().save(destination + ".databases.png"), "database geometry screenshot");
                if (QApplication::platformName() == "windows") {
                    const QRect frame = manager->frameGeometry();
                    require(manager->screen()->grabWindow(0, frame.x(), frame.y(), frame.width(), frame.height())
                        .save(destination + ".native-frame.png"), "native decorated manager screenshot");
                }
                QFile sizes(destination + ".databases.json"); require(sizes.open(QIODevice::WriteOnly), "database geometry log");
                sizes.write(QJsonDocument(QJsonObject{{"width", manager->width()}, {"height", manager->height()},
                    {"dpr", manager->devicePixelRatioF()}, {"font", manager->font().family()},
                    {"pointSize", manager->font().pointSizeF()}, {"nativeTitleBar", !manager->windowFlags().testFlag(Qt::FramelessWindowHint)}}).toJson());
                auto *details = manager->findChild<QToolButton *>("geodataDetails");
                require(details && !details->isChecked(), "database details start collapsed");
                require(details->arrowType() == Qt::NoArrow && !details->icon().isNull() && details->iconSize() == QSize(9, 5), "compact product chevron");
                const bool selected = !GeoDataSelection::instance()->paths().value("geoip").isEmpty()
                    || !GeoDataSelection::instance()->paths().value("geosite").isEmpty();
                require(details->isVisible() == selected, "file information is offered only for selected files");
                if (selected) {
                    details->click(); QApplication::processEvents();
                    require(details->isChecked() && details->arrowType() == Qt::NoArrow, "accessible expanded state retains product icon");
                    require(manager->height() <= 500, "expanded details remain bounded");
                }
                require(manager->grab().save(destination + ".details.png"), "database details screenshot");
                QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
                QApplication::sendEvent(manager, &tab);
                require(manager->focusWidget(), "manager keyboard focus remains accessible");
                QKeyEvent backtab(QEvent::KeyPress, Qt::Key_Backtab, Qt::ShiftModifier);
                QApplication::sendEvent(manager, &backtab);
                QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
                QApplication::sendEvent(manager, &escape);
                require(manager->result() == QDialog::Rejected, "Escape cancels database manager");
            });
            manage->click();
            dialog->QDialog::reject();
        });
        window.show();
        window.editProfile(0);
        require(observations.size() == 2, "initial and settled geometry observations");
        for (const auto &value : observations) {
            const auto geometry = value.toObject();
            require(geometry.value("width").toInt() == 680 && geometry.value("height").toInt() == 520,
                "profile modal must retain 680x520 after queued native layout events");
        }
        window.core_.cancel();
        app.removeTranslator(&translator);
        return 0;
    }
    static int preview(QApplication &app, const QString &destination, const QString &language) {
        QSettings().setValue("app/theme", app.arguments().contains("--ui-dark") ? "dark" : "light");
        applyThemePalette(app);
        class Translator final : public QTranslator {
        public:
            QJsonObject strings;
            QString translate(const char *, const char *source, const char *, int) const override {
                return strings.value(QString::fromUtf8(source)).toString();
            }
            bool isEmpty() const override { return strings.isEmpty(); }
        } translator;
        if (language == "ru") {
            QFile translations(QFileInfo(QString::fromUtf8(__FILE__)).dir().filePath("../assets/translations/ru.json"));
            require(translations.open(QIODevice::ReadOnly), "preview translations");
            translator.strings = QJsonDocument::fromJson(translations.readAll()).object();
            app.installTranslator(&translator);
        }
        QSettings().setValue("app/theme", app.arguments().contains("--preview-dark") ? "dark" : "light");
        applyThemePalette(app);
        MainWindow window;
#ifdef Q_OS_WIN
        if (app.arguments().contains("--statistics-preview")) {
            window.core_.cancel();
            for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
            window.helloReady_ = true;
            window.instance_ = "fixture";
            const QJsonObject session{{"id", "fixture-session"}, {"profile_name", "Example VPN"},
                                      {"active", true}, {"mode", "vpn"}};
            const QJsonObject status{{"State", "connected"}, {"Attempt", 1}, {"Session", session}};
            QJsonObject response{{"instance", "fixture"}, {"status", status}};
            window.handleReply("status", response);
            const QJsonObject counters{{"tcp_active", 3}, {"tcp_total", 1250}, {"tcp_failed", 9},
                {"udp_active", 1}, {"udp_total", 204}, {"udp_failed", 0}, {"dns_queries", 112},
                {"dns_failed", 2}, {"routed_proxy", 810}, {"routed_direct", 260}, {"routed_block", 4},
                {"bytes_up", 730000}, {"bytes_down", 1340000}};
            response.insert("stats_snapshot", QJsonObject{{"status", status}, {"counters", counters}});
            window.handleReply("stats_snapshot", response);
            window.resize(720, 600);
            window.show();
            auto *open = window.findChild<QPushButton *>("openDiagnostics");
            require(open && open->isVisible(), "profile header must expose diagnostics");
            open->click();
            window.diagnosticTabs_->setCurrentIndex(2);
            app.processEvents();
            auto *dialog = qobject_cast<QDialog *>(window.sessionStatsLabel_->window());
            require(dialog && dialog->isVisible() && dialog->isModal(), "statistics must open in a modal dialog");
            require(dialog->grab().save(destination), "save session statistics");
            return 0;
        }
#endif
        if (app.arguments().contains("--shadowtls-preview")) {
            window.core_.cancel();
            for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
            ProfileEditorDialog editor("[Profile]\nName = Example\n[AccessKey]\nType = shadowsocks\nServer = example.invalid\nPort = 443\nMethod = aes-256-gcm\nPassword = synthetic\n[ShadowTLS]\nServerName = www.example.com\nPassword = synthetic\n", {{"proxy", true}, {"vpn", true}}, &window);
            auto *tabs = editor.findChild<QTabWidget *>();
            tabs->setCurrentIndex(tabs->count() - 2);
            editor.resize(720, 600);
            editor.show();
            app.processEvents();
            require(editor.grab().save(destination), "styled ShadowTLS preview");
            return 0;
        }
        const int geodataPreview = app.arguments().indexOf("--geodata-preview");
        if (geodataPreview >= 0) {
            // State: empty | checked | unsupported | mixed | failed. Uses the synthetic validator.
            const QString state = app.arguments().value(geodataPreview + 1);
            window.core_.cancel();
            for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
            const QString fake = QCoreApplication::applicationFilePath();
            QTemporaryDir directory;
            const QString ip = directory.filePath("geoip-20261101-countries.dat"), site = directory.filePath("geosite.dat");
            for (const QString &path : {ip, site}) { QFile file(path); require(file.open(QIODevice::WriteOnly), "preview database"); file.write("fixture"); }
            qputenv("BIMERON_FAKE_GEODATA", "ok");
            QString error;
            require(GeoDataSelection::instance()->apply(state == "empty" || state == "failed" ? GeoDataSelection::Paths{}
                : GeoDataSelection::Paths{{"geoip", ip}, {"geosite", site}}, fake, {}, &error), "preview selection");
            // Loyalsoldier states: shipped release on both rows, optionally with a failing check.
            if (state == "loyalsoldier" || state == "loyalsoldier-error" || state == "mixed-sources") {
                GeoDataSelection::Selection defaults = GeoDataSelection::instance()->selection();
                for (const QString &kind : GeoDataSelection::kinds()) {
                    defaults.sources[kind] = GeoDataSelection::Source::Loyalsoldier;
                    defaults.tags[kind] = "202611112204";
                }
                if (state == "mixed-sources") { defaults.sources["geosite"] = GeoDataSelection::Source::Custom; defaults.tags["geosite"].clear(); }
                defaults.autoUpdate = true;
                require(GeoDataSelection::instance()->apply(defaults, fake, {}, &error), "preview Loyalsoldier selection");
                QSettings().setValue("geodata/lastCheck", QDateTime::currentDateTimeUtc());
                QSettings().setValue("geodata/lastCheckFailed", false);
                if (state == "loyalsoldier-error") qputenv("BIMERON_FAKE_GEODATA", "unsupported");
            }
            if (state == "unsupported") qputenv("BIMERON_FAKE_GEODATA", "unsupported");
            if (state == "mixed") QFile::remove(site);
            GeoDataFixture::Network network;
            network.responses = {{{}, 429, {}, -1, false, false, QNetworkReply::UnknownContentError}};
            GeoDataDownload download(&network);
            QTimer::singleShot(300, &window, [&] {
                auto *manager = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                require(manager, "preview manager");
                if (state == "failed") manager->findChild<QAction *>("geoipInstall")->trigger();
                require(waitFor([&] {
                    QApplication::processEvents();
                    return !GeoDataSelection::instance()->catalogsBusy() && !download.busy("geoip");
                }), "preview settles");
                QApplication::processEvents();
                require(manager->grab().save(destination), "geodata preview image");
                auto *details = manager->findChild<QToolButton *>("geodataDetails");
                if (details->isVisible()) {
                    details->click();
                    QApplication::processEvents();
                    require(manager->grab().save(destination + ".details.png"), "geodata details image");
                }
                manager->reject();
            });
            manageSharedGeoData(&window, fake, QString(), {}, &download);
            qputenv("BIMERON_FAKE_GEODATA", "ok");
            GeoDataSelection::instance()->apply(GeoDataSelection::Paths{}, fake, {}, &error);
            return 0;
        }
        const int settingsPreview = app.arguments().indexOf("--settings-preview");
        if (settingsPreview >= 0) {
            // State: off | profile | long | stale | empty. Captures the Settings page and its open selector.
            const QString state = app.arguments().value(settingsPreview + 1);
            window.core_.cancel();
            for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
            window.autoConnectAttempted_ = true;
            QTemporaryDir directory;
            QList<Profile> profiles;
            if (state != "empty") {
                const QStringList names{"a20a542725", "Home", "Home",
                    "Office through the very long backup tunnel name that must not overflow"};
                for (int i = 0; i < names.size(); ++i) {
                    const QString path = directory.filePath(QString("p%1.conf").arg(i));
                    QFile config(path);
                    require(config.open(QIODevice::WriteOnly), "settings preview profile");
                    config.write("[Profile]\nName = P\n[AccessKey]\nSOCKS5 = socks5://localhost:1080\n[Interface]\nMode = proxy\n");
                    profiles.append({ProfileStore::identity(path), names[i], path});
                }
            }
            QSettings().setValue("app/autoConnect", state != "off" && state != "empty");
            QSettings().setValue("app/autoConnectProfile", state == "stale" ? QStringLiteral("removed")
                : profiles.isEmpty() ? QString() : profiles[state == "long" ? 3 : 0].id);
            window.store_ = ProfileStore(directory.filePath("profiles"));
            require(window.store_.save(profiles), "settings preview store");
            window.refreshProfiles();
            window.pages_->setCurrentIndex(1);
            window.settingsNavigation_->setChecked(true);
            const int size = app.arguments().indexOf("--settings-size");
            if (size >= 0) {
                const auto parts = app.arguments().value(size + 1).split('x');
                window.resize(parts.value(0).toInt(), parts.value(1).toInt());
            }
            window.show();
            QCoreApplication::processEvents();
            require(window.grab().save(destination), "settings preview image");
            window.raise();
            window.activateWindow();
            QTimer::singleShot(300, &window, [&] {
                window.autoConnectProfile_->setFocus();
                window.autoConnectProfile_->showPopup();
            });
            QTimer::singleShot(900, &window, [&] {
                QWidget *popup = window.autoConnectProfile_->view()->window();
                require(popup->isVisible(), "settings selector popup");
                require(popup->grab().save(destination + ".open.png"), "settings selector popup image");
                window.autoConnectProfile_->hidePopup();
                QCoreApplication::quit();
            });
            app.exec();
            return 0;
        }
        if (app.arguments().contains("--ssh-preview")) {
            window.capabilities_.insert("sshOperation", 1);
            QJsonObject start;
            window.beginSSHOperation(start);
            window.state_ = "connecting";
            window.handleSSHAuthentication({{"id", "preview"}, {"kind", "keyboard_interactive"},
                {"prompts", QJsonArray{"Account password", "One-time authentication code"}}, {"echo", QJsonArray{false, false}}});
            if (app.arguments().contains("--ssh-eight")) {
                window.clearSSHAuthentication();
                QJsonArray prompts, echo;
                for (int i = 0; i < 8; ++i) {
                    prompts.append(QString("Untrusted server prompt %1: ").arg(i + 1) + QString(220, 'x'));
                    echo.append(false);
                }
                window.handleSSHAuthentication({{"id", "eight"}, {"kind", "keyboard_interactive"},
                    {"prompts", prompts}, {"echo", echo}});
            }
            QCoreApplication::processEvents();
            require(window.sshDialog_ && window.sshDialog_->grab().save(destination), "SSH preview image");
            return 0;
        }
        window.helloReady_ = true;
        window.statusNeeded_ = false;
        QTemporaryDir directory;
        const QString path = directory.filePath("preview.conf");
        QFile profile(path);
        require(profile.open(QIODevice::WriteOnly), "preview profile");
        if (app.arguments().contains("--native-preview")) {
            profile.write("[Profile]\nName = Native\n[IKEv2]\nWindowsProfile = Fixture\nServerName = vpn.invalid\n[Interface]\nMode = vpn\n");
            profile.close();
            window.profiles_.append({"native-preview", "Native IKEv2", path});
            window.profileList_->addItem("Native IKEv2");
            window.profileList_->setCurrentRow(0);
            window.handleStatus({{"State", "disconnected"}});
            window.updateProfileAppearance();
            window.updateConnectionButton();
            NativeIKEv2SessionTest::Fixture nativePreview;
            if (app.arguments().contains("--native-bound-preview")) {
                nativePreview.discover();
                nativePreview.observe(nativePreview.sessionReply("connected", true));
                window.bindNativeController(&nativePreview.controller);
                nativePreview.controller.cancelExchange();
            }
            window.show();
            QCoreApplication::processEvents();
            const int uiState = app.arguments().indexOf("--native-ui-state");
            if (uiState >= 0) {
                NativeIKEv2Session::Snapshot snapshot;
                snapshot.state = app.arguments().value(uiState + 1);
                if (snapshot.state == "fixture-775") { snapshot.state = "failed"; snapshot.safeError = "775"; }
                snapshot.authoritative = snapshot.state != "unknown";
                snapshot.wfp = snapshot.dns = snapshot.state == "connected" ? "active" : "unknown";
                snapshot.recoveryRequired = snapshot.state == "retained";
                if (snapshot.recoveryRequired) { snapshot.state = "failed"; snapshot.wfp = "retained"; }
                window.showNativeSnapshot(snapshot);
                require(!window.connectButton_->isEnabled(), "presentation never enables native connection");
                QCoreApplication::processEvents();
            }
            if (app.arguments().contains("--native-editor-preview")) {
                ProfileEditorDialog editor(QString::fromUtf8("[Profile]\nName = Native\n[IKEv2]\nWindowsProfile = Fixture\nServerName = vpn.invalid\n[Interface]\nMode = vpn\n"), {}, &window);
                editor.show();
                if (app.arguments().contains("--ui-minimum")) editor.resize(620, 460);
                QCoreApplication::processEvents();
                require(editor.grab().save(destination), "native editor capture");
                auto *authMethod = editor.findChild<QComboBox *>("nativeAuthMethod");
                auto *authSource = editor.findChild<QComboBox *>("nativeAuthSource");
                for (int method = 0; method < 3; ++method) {
                    authMethod->setCurrentIndex(method);
                    for (int source = 0; source < (method == 0 ? 2 : 1); ++source) {
                        authSource->setCurrentIndex(source);
                        QCoreApplication::processEvents();
                        require(editor.grab().save(destination + QString(".auth-%1-%2.png").arg(method).arg(source)), "authentication capture");
                    }
                }
                authMethod->setCurrentIndex(0); authSource->setCurrentIndex(0);
                auto *actions = editor.findChild<QWidget *>("nativeProfileActions");
                require(actions && actions->isVisible(), "native actions visible");
                for (auto *button : actions->findChildren<QPushButton *>()) require(!button->isEnabled(), "native actions disabled");
                for (const auto &action : {QString("create"), QString("remove"), QString("unchanged"), QString("invalid")}) {
                    auto *confirmation = ProfileEditorDialog::nativeConfirmation(&editor, "<b>Fixture</b>", "vpn.invalid", action, true);
                    confirmation->show();
                    QCoreApplication::processEvents();
                    auto *box = confirmation->findChild<QDialogButtonBox *>();
                    require(box, "confirmation buttons");
                    int accepts = 0;
                    for (auto *button : box->buttons()) if (box->buttonRole(button) == QDialogButtonBox::AcceptRole) ++accepts;
                    require(accepts == (action == "create" || action == "remove" ? 1 : 0), "only reviewed mutations can confirm");
                    for (auto *label : confirmation->findChildren<QLabel *>())
                        if (label->text().contains("<b>")) require(label->textFormat() == Qt::PlainText, "preview markup is literal");
                    require(confirmation->grab().save(destination + "." + action + ".png"), "confirmation capture");
                    confirmation->reject();
                    require(confirmation->result() == QDialog::Rejected, "local cancellation");
                    delete confirmation;
                }
                ProfileEditorDialog packet("[Profile]\nName = Packet\n[AccessKey]\nSOCKS5 = socks5://localhost:1080\n[Interface]\nMode = proxy\n", {{"proxy", true}}, &window);
                packet.show();
                QCoreApplication::processEvents();
                require(!packet.findChild<QWidget *>("nativeProfileActions")->isVisible(), "packet editor has no native actions");
                require(!packet.findChild<QWidget *>("nativeAuthentication")->isVisible(), "packet editor has no native authentication");
                return 0;
            }
            require(window.grab().save(destination), "native unavailable preview image");
            return 0;
        }
        profile.write("[Profile]\nName = Example proxy\n[AccessKey]\nSOCKS5 = socks5://localhost:1080\n[Interface]\nMode = proxy\n");
        profile.close();
        window.profiles_.append({"preview", "Example proxy", path});
        window.profileList_->addItem("Example proxy");
        window.profileList_->setCurrentRow(0);
        window.handleStatus({{"State", "connected"}, {"Session", QJsonObject{
            {"id", "preview"}, {"profile_id", "preview"}, {"active", true}, {"mode", "proxy"}}}});
        window.show();
        QCoreApplication::processEvents();
        auto *unknown = new QListWidgetItem("Unknown example\nUnknown protocol", window.profileList_);
        unknown->setData(Qt::UserRole + 1, true);
        unknown->setSizeHint(QSize(0, 50));
        unknown->setBackground(Qt::white);
        window.profileList_->setCurrentItem(unknown);
        QCoreApplication::processEvents();
        require(window.grab().save(destination), "connection preview image");
        return 0;
    }

    // Acceptance: the service dialog keeps its whole frame, including the
    // title bar, inside the available screen area after it is shown or resized.
    static void serviceManagementFreshCheck() {
        QLocalServer server;
        require(server.listen("bimeron-service-fresh-" + QUuid::createUuid().toString()), "service freshness endpoint");
        MainWindow window;
        for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
        window.core_.setEndpoint(server.serverName());
        window.startupPreparationPending_ = false;
        window.probeTestMode_ = "valid";
        window.repairCommandTest_ = [](const QStringList &) {};
        window.pages_->setCurrentIndex(1);
        window.show();
        auto *open = window.findChild<QPushButton *>("openCoreManagement");
        require(open && open->isVisible(), "service window opener is visible");
        window.repairSnapshotTest_ = [](ConnectionRepair::Snapshot &snapshot) { snapshot.helperAvailable = false; };
        window.updateCoreAvailability();
        require(window.repairDiagnosis_.cause == ConnectionRepair::Cause::ComponentsMissing, "stale diagnosis seeded");

        const auto answer = [&](const QString &command, bool success) {
            require(waitFor([&] { return server.hasPendingConnections(); }), "fresh service request connects");
            auto *socket = server.nextPendingConnection();
            require(waitFor([&] { return socket->canReadLine(); }), "fresh service request arrives");
            const auto request = QJsonDocument::fromJson(socket->readLine()).object();
            require(request.value("command") == command, "fresh service request command");
            QJsonObject reply{{"version", 1}, {"id", request.value("id")}, {"instance", "fresh-service"},
                              {"status", QJsonObject{{"State", "disconnected"}}}};
            if (!success) reply["error"] = "fixture_failure";
            socket->write(QJsonDocument(reply).toJson(QJsonDocument::Compact) + '\n');
            socket->flush();
        };
        const auto checking = [&] {
            return window.repairDiagnosis_.cause == ConnectionRepair::Cause::Checking
                && window.settingsRetry_->isHidden() && !window.settingsRetry_->isEnabled();
        };
        open->click();
        require(checking() && !open->isEnabled() && !window.coreManagement_->isVisible(),
                "first click disables the opener and holds the dialog");
        open->click();
        require(waitFor([&] { return !window.serviceStatusProcess_; }) && checking(),
                "completed SCM probe still waits for fresh Core");
        answer("hello", true);
        require(waitFor([&] { return window.helloReady_; }) && checking(),
                "hello still waits for status");
        answer("status", true);
        require(waitFor([&] { return window.coreManagement_->isVisible(); })
                && window.repairDiagnosis_.cause == ConnectionRepair::Cause::Ready
                && window.settingsRetry_->isHidden() && open->isEnabled() && !server.hasPendingConnections(),
                "fresh status opens the ready window once without another request");
#ifdef Q_OS_WIN
        auto *details = window.coreManagement_->findChild<QPushButton *>("coreManagementDetailsToggle");
        auto *recovery = window.serviceRecoveryButton_;
        auto *close = window.coreManagementClose_;
        auto *footer = details->parentWidget();
        require(recovery->isVisible() && recovery->parentWidget() == footer
                && details->geometry().right() < recovery->geometry().left()
                && recovery->geometry().right() < close->geometry().left()
                && details->y() == close->y(), "network recovery is beside Details in the service footer");
#endif

        window.coreManagement_->reject();
        open->click();
        require(checking() && !window.coreManagement_->isVisible(), "reopening waits for a fresh result");
        answer("status", false);
        require(waitFor([&] { return window.coreManagement_->isVisible(); })
                && window.repairDiagnosis_.cause == ConnectionRepair::Cause::ComponentsMissing
                && !window.settingsRetry_->isHidden() && window.settingsRetry_->isEnabled() && open->isEnabled(),
                "a fresh failure opens the window with the repair action");
#ifdef Q_OS_WIN
        footer->setFixedWidth(340);
        require(waitFor([&] { return recovery->parentWidget() != footer && close->y() == details->y(); })
                && recovery->mapTo(window.coreManagement_, QPoint()).y() < details->mapTo(window.coreManagement_, QPoint()).y()
                && close->y() == window.settingsRetry_->y()
                && footer->rect().contains(window.settingsRetry_->geometry()),
                "primary service action moves recovery above the single-row footer");
        footer->setMinimumWidth(0);
        footer->setMaximumWidth(QWIDGETSIZE_MAX);
#endif
        window.coreManagement_->reject();

        open->click();
        window.pages_->setCurrentIndex(0);
        require(open->isEnabled() && !window.coreManagementOpenTimer_->isActive(), "leaving settings releases the opener");
        answer("hello", false);
        require(waitFor([&] { return !window.availabilityIpcCheckPending_ && !window.serviceStatusProcess_; })
                && !window.coreManagement_->isVisible(), "the retired check does not open the dialog");

        window.pages_->setCurrentIndex(1);
        open->click();
        window.hide();
        require(open->isEnabled() && !window.coreManagementOpenTimer_->isActive(), "hiding the window releases the opener");
        answer("hello", false);
        require(waitFor([&] { return !window.availabilityIpcCheckPending_ && !window.serviceStatusProcess_; })
                && !window.coreManagement_->isVisible(), "hidden window does not receive a delayed dialog");

        window.show();
        open->click();
        require(QMetaObject::invokeMethod(window.coreManagementOpenTimer_, "timeout"), "trigger service check deadline");
        require(window.coreManagement_->isVisible() && open->isEnabled() && window.settingsRetry_->isHidden()
                && window.coreManagementTitle_->text() == MainWindow::tr("Service check timed out"),
                "the bounded timeout opens once with a concrete outcome");
        answer("hello", false);
        require(waitFor([&] { return !window.availabilityIpcCheckPending_; }) && window.settingsRetry_->isHidden(),
                "late failure does not replace the timeout outcome");
        window.coreManagement_->reject();
#ifdef Q_OS_WIN
        window.core_.cancel();
        window.serviceObservation_ = MainWindow::ServiceObservation::Stopped;
        window.helloReady_ = false;
        window.statusNeeded_ = true;
        QStringList starts;
        window.repairInspectionTest_ = [](auto done) { done({DevelopmentCore::StartBlock::None, {}}); };
        window.repairCommandTest_ = [&](const QStringList &command) { starts.append(command.join(' ')); };
        window.requestServiceStart();
        require(starts == QStringList{"service start"} && window.manualServiceStartPending_
                && !window.settingsRetry_->isHidden() && !window.settingsRetry_->isEnabled(),
                "guarded start dispatches once and immediately disables the visible action");
        window.requestServiceStart();
        require(starts.size() == 1 && !window.repairSession_,
                "a second request while stopped adds no privileged command and never enters repair");
        window.serviceObservation_ = MainWindow::ServiceObservation::Transitional;
        window.updateCoreAvailability();
        window.requestServiceStart();
        require(starts.size() == 1 && window.manualServiceStartPending_, "SCM transition cannot trigger a second start");
        window.finishServiceCommand(0);
        window.serviceObservation_ = MainWindow::ServiceObservation::Running;
        window.updateCoreAvailability();
        require(window.manualServiceStartPending_ && !window.settingsRetry_->isEnabled(),
                "running SCM and helper success still wait for fresh IPC");
        answer("hello", true);
        require(waitFor([&] { return window.helloReady_; }) && window.manualServiceStartPending_,
                "fresh hello alone cannot complete a start");
        answer("status", true);
        require(waitFor([&] { return !window.manualServiceStartPending_; }) && window.settingsRetry_->isHidden(),
                "fresh status completes start and hides the action");

        require(MainWindow::plainServiceStart({"service", "start"})
                && !MainWindow::plainServiceStart({"service", "start", "-automatic"})
                && !MainWindow::plainServiceStart({"service", "stop"})
                && !MainWindow::plainServiceStart({"repair-session", "nonce", "123"}),
                "only exact service start uses the ordinary Windows token");
        require(waitFor([&] { return !window.serviceStatusProcess_; }), "running probe completed");
        {
            const auto prior = qgetenv("BIMERON_TEST_EMERGENCY_ENDPOINT");
            qputenv("BIMERON_TEST_EMERGENCY_ENDPOINT", server.serverName().toUtf8());
            starts.clear();
            window.serviceStartGrantRequired_ = true;
            window.updateCoreAvailability();
            require(window.serviceObservation_ == MainWindow::ServiceObservation::Running
                    && window.repairDiagnosis_.cause == ConnectionRepair::Cause::Ready
                    && !window.serviceStartGrantRequired_ && window.settingsRetry_->isHidden() && starts.isEmpty(),
                    "a ready service clears stale migration state without starting or repairing Core");
            window.setProperty("emergencyFixtureStopped", true);
            window.probeTestMode_ = "stopped";
            window.invalidateConnection();
            window.coreManagementResult_ = MainWindow::ServiceWindowResult::Current;
            window.serviceObservation_ = MainWindow::ServiceObservation::Stopped;
            window.requestServiceStart();
            window.finishServiceCommand(78);
            require(waitFor([&] { return !window.serviceStatusProcess_; }),
                    "the stopped service probe finishes after exit 78");
            window.updateCoreAvailability();
            require(starts == QStringList{"service start"} && !window.repairSession_
                    && window.settingsRetry_->isEnabled()
                    && window.settingsRetry_->text() == MainWindow::tr("Restore service"),
                    "first ordinary start after stop reports missing permission without elevation");
            window.settingsRetry_->click();
            require(starts.size() == 2 && window.repairSession_, "owner explicitly requests migration");
            window.finishServiceCommand(126);
            window.coreManagement_->reject();
            open->click();
            require(waitFor([&] { return !window.serviceStatusProcess_; }),
                    "reopening after denial observes the stopped service");
            answer("hello", false);
            require(waitFor([&] { return window.coreManagement_->isVisible() && !window.serviceStatusProcess_; })
                    && window.settingsRetry_->text() == MainWindow::tr("Restore service")
                    && window.settingsRetry_->isEnabled() && starts.size() == 2 && !window.repairSession_,
                    "reopening after denial offers migration without prompting");
            window.settingsRetry_->click();
            require(starts.size() == 3 && starts.last().startsWith("repair-session ") && window.repairSession_,
                    "only explicit retry starts a new owner migration");
            window.finishServiceCommand(126);
            window.coreManagement_->reject();
            window.serviceStartGrantRequired_ = false;
            window.setProperty("emergencyFixtureStopped", false);
            if (prior.isNull()) qunsetenv("BIMERON_TEST_EMERGENCY_ENDPOINT");
            else qputenv("BIMERON_TEST_EMERGENCY_ENDPOINT", prior);
        }

        require(waitFor([&] { return !window.serviceStatusProcess_; }) && starts.size() == 3,
                "denying the migration retry finishes the probe without another command");
        starts.clear();
        const auto previousEndpoint = qgetenv("BIMERON_TEST_EMERGENCY_ENDPOINT");
        qputenv("BIMERON_TEST_EMERGENCY_ENDPOINT", server.serverName().toUtf8());
        window.invalidateConnection();
        window.probeTestMode_.clear();
        window.coreManagementResult_ = MainWindow::ServiceWindowResult::Current;
        window.serviceObservation_ = MainWindow::ServiceObservation::Stopped;
        window.repairSnapshotTest_ = [](auto &s) { s.helperAvailable = s.helperTrusted = true; };
        window.coreManagement_->show();
        const auto action = [&](bool start) {
            window.updateCoreAvailability();
            return window.settingsRetry_->isVisible() && window.settingsRetry_->isEnabled()
                && window.settingsRetry_->property("plainServiceStart").toBool() == start
                && window.settingsRetry_->text() == (start ? MainWindow::tr("Start service") : MainWindow::tr("Restore service"));
        };
        window.setProperty("emergencyFixtureStopped", true);
        require(action(true), "an intact stopped service offers ordinary start");
        window.cleanupBlocked_ = true;
        require(action(false), "unconfirmed cleanup keeps protected repair reachable when stopped");
        window.settingsRetry_->click();
        require(window.repairSession_ && !window.repairDisruption_ && !window.repairNetworkRecovery_,
                "requesting inspection while stopped does not consent to network changes");
        window.finishServiceCommand(126);
        require(action(false) && starts.size() == 1 && !window.repairSession_,
                "denied repair leaves the same action available without dispatching another command");
        window.cleanupBlocked_ = false;
        window.setProperty("emergencyFixtureStopped", false);
        require(action(false), "a missing registered service image still offers protected repair");
        window.settingsRetry_->click();
        window.settingsRetry_->click();
        require(starts.size() == 2 && starts.last().startsWith("repair-session ") && window.repairSession_,
                "only one explicit broker attempt for a missing service image");
        window.finishServiceCommand(1);
        require(action(false) && starts.size() == 2, "failed repair remains retryable without automatic dispatch");
        window.setProperty("emergencyFixtureStopped", true);
        for (const int code : {5, 126, 1}) {
            require(action(true), "ordinary start remains available before an actual start failure");
            window.settingsRetry_->click();
            require(starts.last() == "service start", "ordinary start uses the guarded service command");
            const int count = starts.size();
            window.finishServiceCommand(code);
            require(action(code != 1) && starts.size() == count, "only a failed Core start offers explicit repair");
        }
        window.settingsRetry_->click();
        require(starts.last().startsWith("repair-session "), "failed start can enter protected repair");
        window.repairSessionDone_ = window.repairSessionOK_ = true;
        window.finishServiceCommand(0);
        require(!window.settingsRetry_->isEnabled() && window.repairVerificationPending_
            && !window.helloReady_, "broker success still waits for fresh IPC");
        window.core_.cancel();
        const QJsonObject healthy{{"instance", "verified-service"}, {"status", QJsonObject{{"State", "disconnected"}}}};
        window.handleReply("hello", healthy);
        auto rejected = healthy;
        rejected["error"] = "fixture_failure";
        window.handleReply("status", rejected);
        window.updateCoreAvailability();
        require(window.repairVerificationPending_ && !window.settingsRetry_->isEnabled(),
                "a failed status reply cannot verify repair even when it contains a valid state");
        window.handleReply("hello", healthy);
        auto restarted = healthy;
        restarted["instance"] = "replacement";
        window.handleReply("status", restarted);
        require(window.repairVerificationPending_ && !window.helloReady_,
                "status from a different instance needs a new handshake");
        window.core_.cancel();
        window.handleReply("hello", healthy);
        auto unready = healthy;
        auto residual = healthy;
        residual["status"] = QJsonObject{{"State", "failed"}, {"KillSwitch", "residual"},
                                          {"LastError", "cleanup_failed_run_recover"}};
        const auto verifiedMessage = MainWindow::tr("Service repair completed: ready to connect.");
        unready["status"] = QJsonObject{{"State", "disconnected"}, {"LastError", "dns_restore_unconfirmed"}};
        window.handleReply("status", unready);
        window.updateCoreAvailability();
        require(window.repairVerificationPending_ && !window.repairSnapshot_.ready
                && !window.log_->toPlainText().contains(verifiedMessage),
                "a disconnected service cannot verify repair while DNS restoration is unconfirmed");
        for (const auto state : {"stopping", "failed"}) {
            unready["status"] = QJsonObject{{"State", state}};
            window.handleReply("status", unready);
            window.updateCoreAvailability();
            require(window.repairVerificationPending_ && !window.log_->toPlainText().contains(verifiedMessage),
                    "a failed or stopping status cannot confirm repair");
        }
        window.handleReply("events", healthy);
        window.updateCoreAvailability();
        require(window.repairVerificationPending_, "an event snapshot cannot replace a fresh healthy status");
        window.handleReply("status", healthy);
        window.updateCoreAvailability();
        require(!window.repairVerificationPending_ && window.log_->toPlainText().contains(verifiedMessage),
                "a fresh successful status verifies repair");
        window.handleReply("status", unready);
        window.updateCoreAvailability();
        require(window.repairDiagnosis_.cause == ConnectionRepair::Cause::Ready,
                "a later VPN profile failure does not invalidate a responsive service");
        window.invalidateConnection();
        require(action(true), "a later clean stop uses ordinary start after verified readiness");
        window.settingsRetry_->click();
        const int beforeTimeout = starts.size();
        window.finishServiceCommand(0);
        window.core_.cancel();
        window.availabilityVerificationDeadline_ = window.pollClock_.elapsed();
        require(action(false) && starts.size() == beforeTimeout && !window.manualServiceStartPending_,
                "an unverified start that returns to stopped leaves explicit repair without another launch");
        window.settingsRetry_->click();
        require(window.repairSession_, "the user can request repair after a start timeout");
        window.repairSessionDone_ = window.repairSessionOK_ = true;
        window.finishServiceCommand(0);
        window.core_.cancel();
        window.handleReply("hello", healthy);
        unready["status"] = QJsonObject{{"State", "stopping"}};
        window.handleReply("status", unready);
        window.availabilityVerificationDeadline_ = window.pollClock_.elapsed();
        window.updateCoreAvailability();
        require(!window.repairVerificationPending_ && window.availabilityVerificationFailed_,
                "a stopping service reaches the bounded verification failure");
        window.updateCoreAvailability();
        require(window.availabilityVerificationFailed_ && !window.repairSnapshot_.ready,
                "redrawing a timed-out repair cannot turn the same stopping status into readiness");
        window.handleReply("events", healthy);
        window.updateCoreAvailability();
        require(window.availabilityVerificationFailed_ && !window.repairSnapshot_.ready,
                "an event cannot clear a repair timeout");
        window.handleReply("status", healthy);
        window.updateCoreAvailability();
        require(!window.availabilityVerificationFailed_ && window.repairSnapshot_.ready,
                "fresh healthy status clears a previous repair timeout");
        window.invalidateConnection();
        require(action(true), "late verified readiness clears the previous start timeout");

        QLocalServer broker;
        require(broker.listen("repair-discovery-" + QUuid::createUuid().toString()), "private inspection endpoint");
        for (const bool terminal : {false, true}) {
            window.serviceObservation_ = MainWindow::ServiceObservation::Missing;
            window.setProperty("emergencyFixtureStopped", false);
            window.updateCoreAvailability();
            window.settingsRetry_->click();
            require(window.repairSession_ && !window.cleanupBlocked_, "inspection starts without known leftovers");
            window.repairSocket_ = new QLocalSocket(&window);
            window.repairSocket_->connectToServer(broker.serverName());
            require(waitFor([&] { return broker.hasPendingConnections(); }), "inspection socket connects");
            auto *peer = broker.nextPendingConnection();
            peer->write(terminal
                ? "{\"done\":true,\"ok\":false,\"stage\":\"stop\",\"code\":\"cleanup-unconfirmed\"}\n"
                : "{\"consent\":\"network-recovery\"}\n");
            peer->flush();
            require(waitFor([&] { return window.repairSocket_->canReadLine(); }), "inspection finding arrives");
            window.readRepairSession();
            require(!window.cleanupBlocked_ && !window.repairConsentDialog_, "unverified messages have no effect");
            window.repairSocket_->setProperty("authenticated", true);
            window.readRepairSession();
            require(terminal ? window.repairSessionDone_ : bool(window.repairConsentDialog_), "broker finding accepted");
            window.finishServiceCommand(1);
            window.serviceObservation_ = MainWindow::ServiceObservation::Stopped;
            window.setProperty("emergencyFixtureStopped", true);
            const int beforeRetry = starts.size();
            require(action(false) && window.cleanupBlocked_, "broker finding leaves Restore on a valid stopped service");
            if (terminal) require(window.coreManagementTitle_->text() == MainWindow::tr("Service repair failed")
                    && window.settingsAvailability_->text().contains("Network cleanup could not be confirmed"),
                    "the broker's actual failure stays visible");
            window.settingsRetry_->click();
            require(starts.size() == beforeRetry + 1 && window.repairSession_ && !window.repairNetworkRecovery_,
                    "retry asks the broker to inspect again without preapproving cleanup");
            window.repairSessionDone_ = window.repairSessionOK_ = true;
            window.finishServiceCommand(0);
            window.core_.cancel();
            window.availabilityVerificationDeadline_ = window.pollClock_.elapsed();
            require(action(false), "an unverified repair retry cannot switch back to ordinary start");
            window.handleReply("hello", healthy);
            window.handleReply("status", healthy);
            window.updateCoreAvailability();
            window.invalidateConnection();
            require(action(true) && !window.cleanupBlocked_, "verified retry restores ordinary start on a later clean stop");
        }
        window.settingsRetry_->click();
        const int beforeMigration = starts.size();
        window.finishServiceCommand(78);
        require(starts.size() == beforeMigration && !window.repairSession_, "migration never auto-dispatches repair");
        require(action(false) && !window.cleanupBlocked_ && !window.serviceStartFailed_
                && window.serviceStartGrantRequired_ && window.settingsAvailability_->text().contains("administrator permission"),
                "owner migration offers explicit restore without implying damage or cleanup");
        window.settingsRetry_->click();
        require(starts.size() == beforeMigration + 1 && starts.last().startsWith("repair-session ") && window.repairSession_,
                "migration uses the authenticated repair session");
        window.finishServiceCommand(126);
        require(action(false) && starts.size() == beforeMigration + 1 && !window.repairSession_,
                "cancellation cannot prompt again automatically");
        for (bool timedOut : {false, true}) {
            window.coreManagement_->reject();
            window.repairFailure_.clear();
            window.startupPreparationPending_ = window.startupServiceCommand_ = true;
            require(window.runServiceCommand({"service", "start"}, "Starting service", true), "isolated ordinary startup");
            const int commands = starts.size();
            window.finishServiceCommand(0);
            window.core_.cancel();
            window.serviceObservation_ = MainWindow::ServiceObservation::Running;
            window.openCoreManagement();
            window.core_.cancel();
            const auto deadline = window.availabilityVerificationDeadline_;
            require(window.coreManagementOpenTimer_->isActive() && deadline > window.pollClock_.elapsed() + 12000,
                    "the service window can time out before ordinary startup verification");
            window.handleReply("hello", residual);
            window.handleReply("events", residual);
            require(window.availabilityVerificationDeadline_ == deadline && window.coreManagementOpenTimer_->isActive(),
                    "hello and events cannot settle ordinary startup");
            if (timedOut) {
                QMetaObject::invokeMethod(window.coreManagementOpenTimer_, "timeout");
                require(window.coreManagement_->isVisible() && window.settingsRetry_->isHidden()
                        && window.coreManagementTitle_->text() == MainWindow::tr("Service check timed out"),
                        "without a confirmed status the service check still times out");
                window.availabilityIpcCheckQueued_ = true;
                window.handleReply("status", residual);
                window.availabilityIpcCheckQueued_ = false;
                require(window.availabilityVerificationDeadline_ == deadline && window.settingsRetry_->isHidden(),
                        "a reply predating the requested check cannot replace its timeout");
                window.capabilities_ = {{"kill_switch_update_hold", true}, {"kill_switch_update_resume", true}};
                auto hold = residual;
                auto status = hold.value("status").toObject();
                status["ResidualReason"] = "update";
                status["ResidualProfile"] = QString(64, 'a');
                status["ResidualGeneration"] = QString(64, 'b');
                hold["status"] = status;
                window.handleReply("status", hold);
                require(!window.updateResidual_.isEmpty() && window.availabilityVerificationDeadline_ == deadline
                        && window.settingsRetry_->isHidden(), "an update hold takes precedence over ordinary repair");
            }
            window.handleReply("status", residual);
            window.updateCoreAvailability();
            require(!window.availabilityVerificationDeadline_ && !window.coreManagementOpenTimer_->isActive()
                    && window.coreManagement_->isVisible() && window.settingsRetry_->isVisible() && window.settingsRetry_->isEnabled()
                    && window.recoveryAction_ == MainWindow::RecoveryAction::Restore
                    && !window.settingsRetry_->property("plainServiceStart").toBool()
                    && window.coreManagementTitle_->text() == MainWindow::tr("Network recovery required"),
                    timedOut ? "confirmed residual refreshes the already timed-out service window"
                             : "confirmed residual opens repair before the service window times out");
            QMetaObject::invokeMethod(window.coreManagementOpenTimer_, "timeout");
            require(window.settingsRetry_->isEnabled() && !window.repairSnapshot_.ready && !window.connectButton_->isEnabled()
                    && !window.repairSession_ && starts.size() == commands && window.repairFailure_.isEmpty(),
                    "a retired timer cannot hide repair or dispatch a command");
            window.manualStartInspection_ = true;
            window.updateCoreAvailability();
            require(!window.settingsRetry_->isEnabled(), "the repair action stays blocked during another inspection");
            window.manualStartInspection_ = false;
            window.cleanupBlocked_ = false;
            window.handleReply("status", healthy);
            window.invalidateConnection();
            window.serviceObservation_ = MainWindow::ServiceObservation::Stopped;
            require(action(true), "new clean fixture can start normally");
        }
        window.settingsRetry_->click();
        window.finishServiceCommand(0);
        window.core_.cancel();
        window.serviceObservation_ = MainWindow::ServiceObservation::Running;
        window.availabilityVerificationDeadline_ = window.pollClock_.elapsed();
        window.updateCoreAvailability();
        const auto startTimeout = window.repairFailure_;
        require(!startTimeout.isEmpty(), "ordinary start timed out before the fresh check");
        const auto responding = [&] {
            window.updateCoreAvailability();
            return window.repairFindings_->text().contains(MainWindow::tr("Responding"));
        };
        window.handleReply("hello", residual);
        window.handleReply("events", residual);
        require(!responding(), "hello and events cannot confirm two-way status communication");
        window.handleReply("status", residual);
        window.updateCoreAvailability();
        require(window.coreManagementTitle_->text() == MainWindow::tr("Network recovery required")
                && window.settingsAvailability_->text().contains("network cleanup")
                && window.coreManagementDetails_->text().contains(startTimeout) && window.settingsRetry_->isEnabled(),
                "fresh residual status supersedes an ordinary start timeout while retaining its details and retry");
        require(responding() && !window.repairSnapshot_.ready && window.cleanupBlocked_ && !window.connectButton_->isEnabled(),
                "a service that reports residual protection is responding but cannot connect");
        require(window.settingsAvailability_->text().contains("service is running")
                && !window.settingsAvailability_->text().contains("before starting")
                && window.coreManagementDetails_->text().contains("Previous start attempt"),
                "the running service and the previous timeout are distinct findings");
        window.residualResponseUntil_ = window.pollClock_.elapsed();
        window.handleReply("events", residual);
        require(!responding(), "events cannot renew an expired status");
        window.handleReply("status", residual);
        window.coreManagementResult_ = MainWindow::ServiceWindowResult::Timeout;
        require(!responding(), "a timed-out service check cannot display an earlier response");
        window.coreManagementResult_ = MainWindow::ServiceWindowResult::Current;
        window.handleReply("events", healthy);
        window.handleReply("events", residual);
        require(!responding(), "an event cannot re-establish a superseded residual status");
        window.handleReply("status", residual);
        require(responding(), "a new residual status confirms the service is responding again");
        window.availabilityIpcCheckPending_ = true;
        window.statusNeeded_ = true;
        window.handleReply("events", residual);
        require(!responding(), "a pending recheck cannot reuse the previous response");
        window.handleReply("status", residual);
        require(responding(), "the current check completed");
        window.handleReply("status", rejected);
        require(!responding(), "a rejected status cannot confirm a response");
        window.handleReply("status", residual);
        require(responding(), "a successful status replaces a rejected one");
        auto otherInstance = residual;
        otherInstance["instance"] = "another-service";
        window.handleReply("status", otherInstance);
        require(!responding(), "a changed instance must complete its own handshake");
        window.core_.cancel();
        window.handleReply("hello", otherInstance);
        window.handleReply("status", otherInstance);
        require(responding(), "the new instance confirms its own status");
        JsonTranslator translator;
        require(translator.load(":/translations/ru.json") && QApplication::installTranslator(&translator),
                "Russian service diagnostics catalogue");
        window.availabilityVerificationDeadline_ = window.pollClock_.elapsed();
        require(!responding(), "a verification timeout expires the previous service response");
        window.handleReply("status", otherInstance);
        require(responding() && window.repairFindings_->text().contains(QStringLiteral("Служба отвечает"))
                && window.settingsAvailability_->text().contains(QStringLiteral("Служба работает"))
                && window.coreManagementDetails_->text().contains(QStringLiteral("Предыдущая попытка запуска"))
                && window.coreManagementTitle_->text() == QStringLiteral("Требуется восстановление сети")
                && !window.repairSnapshot_.ready && window.cleanupBlocked_ && window.settingsRetry_->isEnabled(),
                "Russian findings distinguish a responding service from a usable connection");
        QApplication::removeTranslator(&translator);
        window.connectionFailure("status", CoreClient::Failure::Timeout, "fixture timeout");
        require(!responding(), "a transport timeout invalidates the response");
        window.serviceObservation_ = MainWindow::ServiceObservation::Stopped;
        const int beforeRetry = starts.size();
        window.startRepairSession();
        require(starts.size() == beforeRetry && !window.repairSession_,
                "loss of a known residual owner never authorizes legacy repair");
        if (previousEndpoint.isNull()) qunsetenv("BIMERON_TEST_EMERGENCY_ENDPOINT");
        else qputenv("BIMERON_TEST_EMERGENCY_ENDPOINT", previousEndpoint);
#endif
    }

    static void serviceDialogPlacement() {
        using WindowPlacement::fittedFramePosition;
        const QRect desk(0, 0, 1280, 800);
        const QRect parent(280, 100, 720, 600);
        require(fittedFramePosition(QRect(410, 300, 460, 150), desk, parent) == QPoint(410, 300),
                "a frame inside the screen keeps its position");
        require(fittedFramePosition(QRect(410, -30, 460, 150), desk, parent) == QPoint(409, 324),
                "a frame above the screen is centered over the parent");
        require(fittedFramePosition(QRect(410, -30, 460, 150), desk, {}) == QPoint(410, 0),
                "without a parent the frame is moved down to the top edge");
        require(fittedFramePosition(QRect(410, 0, 460, 1000), desk, parent).y() == 0,
                "a frame taller than the screen keeps its title bar at the top edge");
        require(fittedFramePosition(QRect(1100, 300, 460, 150), desk.translated(-1280, 0), {}) == QPoint(-460, 300),
                "frames are clamped on screens with negative coordinates");

        MainWindow window;
        window.core_.cancel();
        window.developerMode_ = true;
        window.core_.setEndpoint("bimeron-placement-" + QUuid::createUuid().toString());
        for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
        window.resize(720, 600);
        const QRect available = window.screen()->availableGeometry();
        window.move(available.center() - QPoint(360, 300));
        window.show();
        auto *dialog = window.coreManagement_;
        const auto settled = [&] {
            return waitFor([&] {
                return dialog->isVisible() && available.contains(dialog->frameGeometry());
            }, 3000);
        };
        window.openCoreManagement();
        require(settled(), "service dialog opens inside the screen");
        dialog->move(dialog->frameGeometry().x(), available.top() - 200);
        window.helloReady_ = true;
        window.statusNeeded_ = false;
        window.serviceObservation_ = MainWindow::ServiceObservation::Running;
        window.state_ = "disconnected";
        window.updateCoreAvailability();
        require(settled(), "a resized service dialog returns its title bar to the screen");
        dialog->reject();
        dialog->move(dialog->frameGeometry().x(), available.top() - 200);
        window.openCoreManagement();
        require(settled(), "a reopened service dialog is inside the screen");
        const QPoint center = dialog->frameGeometry().center();
        require(std::abs(center.x() - window.frameGeometry().center().x()) <= 1,
                "a corrected dialog is centered over the main window");
        dialog->reject();
    }

    static int quitFixture(QApplication &app, bool stop, bool managed) {
        QLocalServer server;
        require(server.listen("bimeron-exit-" + QUuid::createUuid().toString()), "exit fixture endpoint");
        MainWindow window;
        window.core_.setEndpoint(server.serverName());
        window.helloReady_ = true;
        window.statusNeeded_ = false;
        window.instance_ = "exit";
        int requests = 0;
        QObject::connect(&server, &QLocalServer::newConnection, &server, [&] {
            auto *socket = server.nextPendingConnection();
            QObject::connect(socket, &QLocalSocket::readyRead, socket, [&, socket] {
                if (!socket->canReadLine()) return;
                const auto request = QJsonDocument::fromJson(socket->readLine()).object();
                require(request.value("command").toString() == "shutdown", "explicit exit policy command");
                ++requests;
                socket->write(QJsonDocument(QJsonObject{{"version", 1}, {"id", request.value("id")},
                    {"instance", "exit"}, {"status", QJsonObject{{"State", "disconnected"}}}}).toJson(QJsonDocument::Compact) + '\n');
            });
        });
        if (window.tray_ && window.tray_->isVisible()) {
            QCloseEvent close;
            window.closeEvent(&close);
            require(!close.isAccepted() && !window.quitRequested_ && requests == 0, "close to tray must leave Core alone");
        }
        QSettings().setValue("app/stopCoreOnExit", stop);
        QTimer::singleShot(0, &window, [&] {
            if (managed) window.exitForManagedUpdate();
            else window.requestShutdown();
        });
        QTimer::singleShot(3000, &window, [] { require(false, "explicit quit must complete"); });
        app.exec();
        require(requests == (stop && !managed ? 1 : 0), "exit must honor only the explicit stop policy");
        return 0;
    }

    static void transport() {
        QLocalServer server;
        require(server.listen("bimeron-framing-" + QUuid::createUuid().toString()), "framing fixture");
        CoreClient client;
        client.setEndpoint(server.serverName());
        int replies = 0, failures = 0, received = 0;
        int mode = 0;
        CoreClient::Failure reason = CoreClient::Failure::Transport;
        QObject::connect(&client, &CoreClient::replied, &client, [&](const QString &, const QJsonObject &) { ++replies; });
        QObject::connect(&client, &CoreClient::failed, &client, [&](const QString &, CoreClient::Failure value, const QString &) {
            reason = value; ++failures;
        });
        QObject::connect(&server, &QLocalServer::newConnection, &server, [&] {
            auto *socket = server.nextPendingConnection();
            QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            QObject::connect(socket, &QLocalSocket::readyRead, socket, [&, socket] {
                if (!socket->canReadLine()) return;
                const auto request = QJsonDocument::fromJson(socket->readLine()).object();
                ++received;
                QByteArray payload;
                if (mode == 1) payload = "not JSON\n";
                else if (mode == 2) payload = QByteArray(256 * 1024 + 1, 'x');
                else payload = QJsonDocument(QJsonObject{{"version", mode == 3 ? 2 : 1},
                    {"id", mode == 4 ? QJsonValue("wrong") : request.value("id")}}).toJson(QJsonDocument::Compact) + '\n';
                if (mode == 0) {
                    socket->write(payload.left(3));
                    QTimer::singleShot(10, socket, [socket, payload] { socket->write(payload.mid(3)); });
                } else socket->write(payload);
            });
        });
        require(client.request("hello"), "first request accepted");
        require(!client.request("status"), "busy client must reject conflicting request explicitly");
        require(waitFor([&] { return replies == 1; }) && received == 1, "fragmented response must be assembled");
        const CoreClient::Failure expected[]{CoreClient::Failure::InvalidResponse, CoreClient::Failure::TooLarge,
            CoreClient::Failure::Incompatible, CoreClient::Failure::InvalidResponse};
        for (mode = 1; mode <= 4; ++mode) {
            const int previous = failures;
            client.request("hello");
            require(waitFor([&] { return failures > previous; }), "invalid response must fail");
            require(reason == expected[mode - 1], "structured failure must identify the cause");
        }
        const int previous = received;
        require(!client.request("start", {{"config", QString(17000, 'x')}}), "oversized request must be rejected locally");
        require(reason == CoreClient::Failure::TooLarge && received == previous, "oversized request must never reach Core");
    }

    static void sshAuthentication() {
        MainWindow window;
        window.state_ = "connecting";
        window.capabilities_.insert("sshOperation", 1);
        QJsonObject initial;
        window.beginSSHOperation(initial);
        const auto challenge = [](const QString &id, const QString &kind = "keyboard_interactive") {
            return QJsonObject{{"id", id}, {"kind", kind}, {"prompts", QJsonArray{"<b>OTP</b>", "Password"}},
                {"echo", QJsonArray{true, false}}};
        };
        window.handleSSHAuthentication(challenge("one"));
        require(window.sshDialog_, "SSH dialog must be nonmodal");
        auto inputs = window.sshDialog_->findChildren<QLineEdit *>();
        auto promptViews = window.sshDialog_->findChildren<QPlainTextEdit *>();
        require(promptViews.size() == 2 && promptViews[0]->isReadOnly()
            && promptViews[0]->toPlainText() == "<b>OTP</b>", "server prompt remains literal text");
        require(inputs.size() == 2 && inputs[0]->echoMode() == QLineEdit::Normal
            && inputs[1]->echoMode() == QLineEdit::Password, "SSH echo behavior");
        for (auto *label : window.sshDialog_->findChildren<QLabel *>())
            require(label->textFormat() == Qt::PlainText, "SSH prompts are untrusted plain text");
        inputs[0]->setText("OTP_SENTINEL");
        inputs[1]->setText("PASSWORD_SENTINEL");
        auto *buttons = window.sshDialog_->findChild<QDialogButtonBox *>();
        buttons->button(QDialogButtonBox::Ok)->click();
        require(window.sshReplyReady_ && window.sshAnswers_.size() == 2, "SSH queues one reply");
        require(inputs[0]->text().isEmpty() && inputs[1]->text().isEmpty(), "SSH input cleared on submit");
        window.clearSSHAuthentication();
        require(window.sshAnswers_.isEmpty() && !window.sshReplyReady_, "SSH cancellation discards pending reply");
        window.handleSSHAuthentication(challenge("one"));
        require(!window.sshDialog_, "SSH one-use challenge cannot reopen");
        window.handleSSHAuthentication(challenge("two", "password"));
        require(window.sshDialog_->findChildren<QLineEdit *>()[0]->echoMode() == QLineEdit::Password,
            "password remains masked despite untrusted echo");
        window.sshDialog_->reject();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        window.handleSSHAuthentication(challenge("two", "password"));
        require(!window.sshDialog_, "canceled challenge cannot reopen");
        require(window.sshOperation_.isEmpty(), "dialog cancellation discards operation");
        window.beginSSHOperation(initial);
        auto bad = challenge("bad");
        bad.insert("echo", QJsonArray{false});
        window.handleSSHAuthentication(bad);
        require(!window.sshDialog_, "malformed SSH challenge rejected");
        bad = challenge("oversized");
        bad.insert("prompts", QJsonArray{QString(257, 'x'), "second"});
        window.handleSSHAuthentication(bad);
        require(!window.sshDialog_, "oversized SSH prompt rejected");
        window.handleSSHAuthentication(challenge("unicode"));
        auto unicodeInputs = window.sshDialog_->findChildren<QLineEdit *>();
        unicodeInputs[0]->setText(QString(600, QChar(0x044f)));
        window.sshDialog_->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
        require(!window.sshReplyReady_ && window.sshDialog_, "SSH answer bound counts UTF-8 bytes");
        require(!window.sshDialog_->findChild<QLabel *>("sshAnswerError")->isHidden(), "SSH explains oversized answers safely");
        int heartbeat = 0;
        QTimer::singleShot(0, &window, [&] { ++heartbeat; });
        require(waitFor([&] { return heartbeat == 1; }), "SSH prompt leaves UI responsive");
        window.clearSSHAuthentication();
        auto many = challenge("many");
        QJsonArray eightPrompts, eightEchoes;
        for (int i = 0; i < 8; ++i) { eightPrompts.append("Prompt"); eightEchoes.append(false); }
        many.insert("prompts", eightPrompts);
        many.insert("echo", eightEchoes);
        window.handleSSHAuthentication(many);
        require(window.sshDialog_ && window.sshAuthExpiry_->interval() == 120000, "eight prompts and two-minute expiry");
        require(window.sshDialog_->findChild<QScrollArea *>(), "many prompts use a bounded scroll area");
        for (auto *input : window.sshDialog_->findChildren<QLineEdit *>()) input->setText(QString(1024, QChar(1)));
        window.sshDialog_->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
        require(!window.sshReplyReady_, "serialized JSON request bound includes escaping");
        auto fields = window.sshDialog_->findChildren<QLineEdit *>();
        QJsonArray edgeAnswers;
        for (int i = 0; i < fields.size(); ++i) edgeAnswers.append("");
        QJsonObject edge{{"version", 1}, {"id", QString(32, 'x')}, {"command", "auth_reply"},
            {"challenge_id", "many"}, {"ssh_operation", window.sshOperation_}, {"answers", edgeAnswers}};
        int remaining = 16384 - 1 - QJsonDocument(edge).toJson(QJsonDocument::Compact).size();
        for (auto *field : fields) {
            const int escaped = qMin(1024, remaining / 6);
            QString value(escaped, QChar(1));
            remaining -= escaped * 6;
            const int plain = qMin(1024 - escaped, remaining);
            value += QString(plain, 'a');
            remaining -= plain;
            field->setText(value);
        }
        require(remaining == 0, "construct exact SSH frame");
        fields.last()->setText("x");
        window.sshDialog_->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
        require(!window.sshReplyReady_, "one byte over frame limit is rejected");
        fields.last()->clear();
        window.sshDialog_->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
        require(window.sshReplyReady_, "exact 16 KiB SSH frame accepted");
        many.insert("id", "expiry");
        window.handleSSHAuthentication(many);
        QMetaObject::invokeMethod(window.sshAuthExpiry_, "timeout", Qt::DirectConnection);
        require(!window.sshDialog_ && window.sshAnswers_.isEmpty(), "expiry closes and clears challenge");
        window.handleSSHAuthentication(many);
        require(!window.sshDialog_, "expired challenge cannot reopen");
        many.insert("id", "nine");
        eightPrompts.append("Ninth"); eightEchoes.append(false);
        many.insert("prompts", eightPrompts); many.insert("echo", eightEchoes);
        window.handleSSHAuthentication(many);
        require(!window.sshDialog_, "ninth SSH prompt rejected");
        window.handleSSHAuthentication(challenge("stopped"));
        window.handleStatus({{"State", "stopping"}});
        require(!window.sshDialog_ && window.sshAnswers_.isEmpty(), "stop closes SSH prompt");
        window.state_ = "connecting";
        QLocalServer server;
        require(server.listen("bimeron-ssh-" + QUuid::createUuid().toString()), "SSH private endpoint");
        window.core_.setEndpoint(server.serverName());
        window.helloReady_ = true;
        window.statusNeeded_ = false;
        window.instance_ = "ssh-fixture";
        window.sessionId_ = "ssh-session";
        window.nextStatus_ = window.nextEvents_ = window.nextSSHAuth_ = window.pollClock_.elapsed() + 60000;
        int sent = 0;
        QLocalSocket *delayedSocket = nullptr;
        QJsonObject delayedResponse;
        bool delayPoll = false;
        QString expectedCommand = "auth_reply";
        QObject::connect(&server, &QLocalServer::newConnection, &server, [&] {
            auto *socket = server.nextPendingConnection();
            QObject::connect(socket, &QLocalSocket::readyRead, socket, [&, socket] {
                if (!socket->canReadLine()) return;
                const auto request = QJsonDocument::fromJson(socket->readLine()).object();
                require(request.value("command") == expectedCommand, "SSH uses existing correlated control transport");
                require(request.value("ssh_operation") == window.sshOperation_, "poll and reply carry operation");
                if (expectedCommand == "auth_reply") {
                    require(request.value("challenge_id") == "wire", "SSH replies to current ID");
                    require(request.value("answers").toArray().size() == 2, "SSH one answer per prompt");
                }
                ++sent;
                if (delayPoll) {
                    delayedSocket = socket;
                    delayedResponse = {{"version", 1}, {"id", request.value("id")}, {"instance", window.instance_},
                        {"auth", challenge("obsolete")}, {"status", QJsonObject{{"State", "failed"}}}};
                    return;
                }
                socket->write(QJsonDocument(QJsonObject{{"version", 1}, {"id", request.value("id")},
                    {"instance", "ssh-fixture"}, {"status", QJsonObject{{"State", "connecting"},
                        {"Session", QJsonObject{{"id", "ssh-session"}, {"active", true}}}}}}).toJson(QJsonDocument::Compact) + '\n');
            });
        });
        QJsonObject start;
        window.capabilities_.remove("sshOperation");
        window.beginSSHOperation(start);
        require(start.isEmpty(), "ordinary legacy start has no extra fields");
        window.sshRequestGeneration_ = window.sshGeneration_;
        const QJsonObject pending{{"instance", window.instance_}, {"auth", challenge("wire")},
            {"status", QJsonObject{{"State", "connecting"}, {"Session", QJsonObject{{"id", window.sessionId_}}}}}};
        window.handleReply("auth_pending", pending);
        require(!window.sshDialog_ && !window.sshReplyReady_ && window.log_->toPlainText().contains("Update Bimeron Core"),
                "legacy challenge requires Core update");
        window.capabilities_.insert("sshOperation", 1);
        window.beginSSHOperation(start);
        const QString first = start.value("ssh_operation").toString();
        require(QRegularExpression("^[0-9a-f]{32}$").match(first).hasMatch(), "operation format");
        window.handleSSHAuthentication(challenge("old"));
        auto *oldButtons = window.sshDialog_->findChild<QDialogButtonBox *>();
        window.sshRequestGeneration_ = window.sshGeneration_;
        window.endSSHOperation();
        window.beginSSHOperation(start);
        require(first != window.sshOperation_, "retry generates a new operation");
        window.handleReply("auth_pending", pending);
        oldButtons->button(QDialogButtonBox::Ok)->click();
        require(!window.sshDialog_ && !window.sshReplyReady_, "late poll and old dialog ignored");
        window.nextStatus_ = window.nextEvents_ = window.nextSSHAuth_ = window.pollClock_.elapsed() + 60000;
        window.handleSSHAuthentication(challenge("wire"));
        auto *wireDialog = window.sshDialog_.data();
        for (auto *input : wireDialog->findChildren<QLineEdit *>()) input->setText("WIRE_SENTINEL");
        wireDialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
        window.poll();
        require(waitFor([&] { return sent == 1 && !window.core_.busy(); }), "SSH reply completes asynchronously");
        window.poll();
        require(sent == 1 && window.sshAnswers_.isEmpty(), "SSH reply is not retried or cached");
        require(!window.log_->toPlainText().contains("WIRE_SENTINEL"), "SSH answers absent from logs");
        expectedCommand = "auth_pending";
        window.nextSSHAuth_ = -2;
        window.nextStatus_ = window.nextEvents_ = -1;
        window.poll();
        require(waitFor([&] { return sent == 2 && !window.core_.busy(); }), "overdue status/events cannot starve auth polling");
        window.nextStatus_ = window.nextEvents_ = window.nextSSHAuth_ = window.pollClock_.elapsed() + 60000;
        delayPoll = true;
        window.nextSSHAuth_ = -2;
        window.poll();
        require(waitFor([&] { return delayedSocket != nullptr; }), "hold old operation poll");
        window.endSSHOperation();
        window.beginSSHOperation(start);
        window.handleSSHAuthentication(challenge("current"));
        auto currentDialog = window.sshDialog_;
        delayedSocket->write(QJsonDocument(delayedResponse).toJson(QJsonDocument::Compact) + '\n');
        require(waitFor([&] { return !window.core_.busy(); }), "release old operation poll");
        require(currentDialog && window.sshDialog_ == currentDialog && window.state_ == "connecting",
                "stale transport completion preserves the current prompt and status");
        window.handleStatus({{"State", "connecting"}, {"Session", QJsonObject{{"id", window.sessionId_}}}});
        window.handleSSHAuthentication(challenge("session-change"));
        window.handleStatus({{"State", "connecting"}, {"Session", QJsonObject{{"id", "different-session"}}}});
        require(!window.sshDialog_, "session change closes old prompt");
        window.beginSSHOperation(start);
        window.sshRequestGeneration_ = window.sshGeneration_;
        window.handleSSHAuthentication(challenge("failure"));
        window.handleReply("auth_reply", {{"instance", "ssh-fixture"}, {"error", "invalid_auth_challenge"},
            {"status", QJsonObject{{"State", "connecting"}, {"Session", QJsonObject{{"id", "different-session"}}}}}});
        require(!window.sshDialog_ && window.statusNeeded_ && !window.sshReplyReady_, "invalid challenge resynchronizes without replay");
        window.handleReply("auth_pending", {{"instance", "ssh-fixture"}, {"error", "unknown_command"},
            {"status", QJsonObject{{"State", "connecting"}, {"Session", QJsonObject{{"id", "ssh-session"}}}}}});
        require(!window.sshAuthSupported_, "old Core disables interactive polling");
        window.handleStatus({{"State", "failed"}, {"LastError", "ssh_client_update_required"}});
        require(window.log_->toPlainText().contains("Update Bimeron Desktop"), "new Core reports client update");
        window.state_ = "connecting";
        window.handleSSHAuthentication(challenge("three", "key_passphrase"));
        window.invalidateConnection();
        require(!window.sshDialog_ && window.sshAnswers_.isEmpty(), "backend invalidation closes SSH prompt");
    }

    static void serviceProbeSurvivesIpcFailure() {
        QTemporaryDir temporary;
        const QString path = temporary.filePath("held-probe.conf");
        QFile file(path);
        require(file.open(QIODevice::WriteOnly), "held service probe fixture");
        file.write("fixture-delay\n");
        file.close();
        MainWindow window;
        window.core_.cancel();
        for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
        window.invalidateConnection();
        const quint64 generation = window.serviceProbeGeneration_;
        auto *probe = new QProcess(&window);
        window.serviceStatusProcess_ = probe;
        bool completed = false;
        QObject::connect(probe, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), &window,
                         [&](int code, QProcess::ExitStatus status) {
            completed = code == 0 && status == QProcess::NormalExit
                && window.serviceProbeGeneration_ == generation;
            window.serviceStatusProcess_ = nullptr;
            probe->deleteLater();
        });
        probe->start(QCoreApplication::applicationFilePath(), {"validate", path});
        require(probe->waitForStarted(), "asynchronous service probe starts");
        window.connectionFailure("hello", CoreClient::Failure::Transport, "fixture IPC loss");
        require(window.serviceStatusProcess_ == probe && window.serviceProbeGeneration_ == generation,
                "IPC failure preserves independent service inspection");
        require(waitFor([&] { return completed; }), "preserved service observation reaches completion");
        auto *stale = new QProcess(&window);
        window.serviceStatusProcess_ = stale;
        stale->start(QCoreApplication::applicationFilePath(), {"validate", path});
        require(stale->waitForStarted(), "stale probe starts");
        window.invalidateConnection();
        require(!window.serviceStatusProcess_ && window.serviceProbeGeneration_ != generation,
                "backend invalidation cancels service probe and rejects its generation");
        window.core_.cancel();
    }

    static void startupPreparation() {
        MainWindow window;
        window.core_.cancel();
        for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
        int starts = 0;
        const auto reset = [&] {
            window.startupPreparationPending_ = true;
            window.startupPreparationFailed_ = false;
            window.startupStartAttempted_ = false;
            window.startupIpcChecked_ = true;
            window.startupDeadline_ = window.pollClock_.elapsed() + 30000;
            window.autoConnectAttempted_ = false;
            window.helloReady_ = false;
            window.statusNeeded_ = true;
            window.availabilityFailure_ = CoreClient::Failure::Transport;
            window.serviceObservation_ = MainWindow::ServiceObservation::Stopped;
        };
#ifdef Q_OS_WIN
        const auto previousEndpoint = qgetenv("BIMERON_TEST_EMERGENCY_ENDPOINT");
        qputenv("BIMERON_TEST_EMERGENCY_ENDPOINT", "startup-service-fixture");
        window.setProperty("emergencyFixtureStopped", false);
        window.repairCommandTest_ = [&](const QStringList &) { ++starts; };
        reset();
        window.advanceStartupPreparation([&] { ++starts; });
        require(starts == 0 && window.startupPreparationFailed_ && !window.startupPreparationPending_
                && !window.settingsRetry_->isHidden() && window.settingsRetry_->isEnabled()
                && !window.settingsRetry_->property("plainServiceStart").toBool(),
                "missing registered executable skips automatic launch and leaves explicit repair");
        window.setProperty("emergencyFixtureStopped", true);
#endif
        reset();
        window.connectionFailure("hello", CoreClient::Failure::Transport, "initial unavailable");
        require(!window.autoConnectAttempted_, "initial preparation retains configured auto-connect eligibility");
        window.advanceStartupPreparation([&] { ++starts; });
        window.advanceStartupPreparation([&] { ++starts; });
        require(starts == 1 && window.startupStartAttempted_, "stopped service gets only one startup attempt");
        window.finishStartupPreparation(false, "permission canceled");
        window.advanceStartupPreparation([&] { ++starts; });
        require(starts == 1 && window.autoConnectAttempted_, "cancellation never repeats authorization or auto-connects");
        reset();
        window.helloReady_ = true;
        window.statusNeeded_ = false;
        window.state_ = "connected";
        window.advanceStartupPreparation([&] { ++starts; });
        require(!window.startupPreparationPending_ && !window.startupPreparationFailed_ && starts == 1
            && window.state_ == "connected", "ready VPN survives normal GUI startup");
        for (const auto state : {MainWindow::ServiceObservation::Missing, MainWindow::ServiceObservation::Failed}) {
            reset(); window.serviceObservation_ = state;
            window.advanceStartupPreparation([&] { ++starts; });
            require(!window.startupPreparationPending_ && starts == 1, "missing or unknown service is not started/installed automatically");
        }
        reset(); window.developerMode_ = true;
        window.advanceStartupPreparation([&] { ++starts; });
        require(!window.startupPreparationPending_ && starts == 1, "developer session never auto-starts service");
        window.developerMode_ = false;
        reset(); window.cleanupBlocked_ = true;
        window.advanceStartupPreparation([&] { ++starts; });
        require(!window.startupPreparationPending_ && starts == 1, "cleanup gate prevents startup");
        window.cleanupBlocked_ = false;
        reset(); window.serviceObservation_ = MainWindow::ServiceObservation::Running;
        window.startupDeadline_ = 0;
        window.advanceStartupPreparation([&] { ++starts; });
        require(window.startupPreparationFailed_ && starts == 1, "unresponsive running service times out without restart");
        window.core_.cancel();
#ifdef Q_OS_WIN
        if (previousEndpoint.isNull()) qunsetenv("BIMERON_TEST_EMERGENCY_ENDPOINT");
        else qputenv("BIMERON_TEST_EMERGENCY_ENDPOINT", previousEndpoint);
#endif
    }

    static void coreAvailabilityAssessment() {
        MainWindow window;
        window.developerMode_ = true;
        // Service-state scenarios assume components are available independently
        // of whether this GUI-only test build bundles a Core executable.
        window.repairSnapshotTest_ = [](ConnectionRepair::Snapshot &snapshot) {
            snapshot.helperAvailable = true;
            snapshot.helperTrusted = true;
        };
        window.core_.cancel();
        for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
        window.startupPreparationPending_ = false;
        window.helloReady_ = false;
        window.statusNeeded_ = true;
        window.availabilityFailure_ = CoreClient::Failure::Transport;
        int mutations = 0;
        window.repairCommandTest_ = [&](const QStringList &) { ++mutations; };
        const auto assess = [&](MainWindow::ServiceObservation state, const QString &expected) {
            window.serviceObservation_ = state;
            window.updateCoreAvailability();
            require(window.settingsAvailability_->text().contains(expected), "availability explains the observed service state");
            require(window.connectionLabel_->text() == "Could not prepare connection",
                    "Profiles and Settings share an availability assessment");
            require(!window.settingsRetry_->isHidden() && !window.availabilityDetails_->isHidden(),
                    "unready Core offers retry and details");
        };
        assess(MainWindow::ServiceObservation::Missing, "Install and start");
        require(window.recoveryAction_ == MainWindow::RecoveryAction::Restore, "missing service offers installation");
        window.serviceStartBlock_ = DevelopmentCore::StartBlock::CleanupUnconfirmed;
        for (const auto observation : {MainWindow::ServiceObservation::Stopped, MainWindow::ServiceObservation::Failed}) {
            window.serviceObservation_ = observation;
            window.updateCoreAvailability();
            require(window.recoveryAction_ == MainWindow::RecoveryAction::Restore
                    && window.settingsRetry_->isEnabled(),
                    "abandoned lock requires bounded privileged diagnosis");
        }
        window.serviceStartBlock_ = DevelopmentCore::StartBlock::None;
        for (const auto block : {DevelopmentCore::StartBlock::LockOccupied, DevelopmentCore::StartBlock::LockUnknown,
                                DevelopmentCore::StartBlock::EndpointOccupied, DevelopmentCore::StartBlock::EndpointAccessDenied}) {
            window.serviceStartBlock_ = block;
            window.updateCoreAvailability();
            require(window.recoveryAction_ == MainWindow::RecoveryAction::Restore,
                    "unknown owner or inspection failure never authorizes network recovery");
            require(window.settingsRetry_->text() == "Restore",
                    "unknown observations retain the one-click repair entry point");
        }
        window.serviceStartBlock_ = DevelopmentCore::StartBlock::None;
#ifdef Q_OS_WIN
        assess(MainWindow::ServiceObservation::Running, "Service repair checks ownership");
#else
        assess(MainWindow::ServiceObservation::Stopped, "Start the service");
        assess(MainWindow::ServiceObservation::Running, "Restore verifies ownership");
#endif
        window.availabilityFailure_ = CoreClient::Failure::AccessDenied;
        window.updateCoreAvailability();
        require(window.coreManagementTitle_->text().contains("current permissions"),
                "permission failure takes precedence over service state");
        require(window.connectionLabel_->text() == "Could not prepare connection",
                "permission guidance agrees across pages");
        window.serviceInstallButton_->disconnect(&window);
        window.serviceStartButton_->disconnect(&window);
        QObject::connect(window.serviceInstallButton_, &QPushButton::clicked, &window, [&] { ++mutations; });
        QObject::connect(window.serviceStartButton_, &QPushButton::clicked, &window, [&] { ++mutations; });
        window.core_.setEndpoint("recovery-action-" + QUuid::createUuid().toString());
        const QList observations{MainWindow::ServiceObservation::Missing
#ifndef Q_OS_WIN
            , MainWindow::ServiceObservation::Stopped
#endif
        };
        for (const auto observation : observations) {
            for (const auto failure : {CoreClient::Failure::AccessDenied, CoreClient::Failure::Incompatible,
                                      CoreClient::Failure::Untrusted, CoreClient::Failure::InvalidResponse,
                                      CoreClient::Failure::ServiceNotRunning}) {
                window.availabilityVerificationDeadline_ = 0;
                window.availabilityVerificationFailed_ = failure == CoreClient::Failure::Timeout;
                window.serviceObservation_ = observation;
                window.availabilityFailure_ = failure;
                window.updateCoreAvailability();
                require(window.recoveryAction_ == MainWindow::RecoveryAction::Restore, "error remedy never implies install/start");
                if (failure == CoreClient::Failure::Untrusted)
                    require(window.coreManagementTitle_->text() == "The service needs to be updated or repaired",
                            "an unverified service routes to update or repair");
                if (failure == CoreClient::Failure::ServiceNotRunning)
                    require(window.coreManagementTitle_->text() == (observation == MainWindow::ServiceObservation::Missing
                                ? "Connection service is not installed" : "Connection service is stopped"),
                            "a pipe without a running service uses the service state guidance");
                require(window.settingsRetry_->text() == "Restore", "failure retains Restore action");
                window.core_.cancel();
                require(mutations == 0, "Check again never launches a privileged service action");
            }
            window.availabilityVerificationDeadline_ = 0;
            window.availabilityVerificationFailed_ = true;
            window.availabilityFailure_ = CoreClient::Failure::Timeout;
            window.updateCoreAvailability();
            require(window.recoveryAction_ == MainWindow::RecoveryAction::Restore,
                    "timeout does not hide a confirmed install or start remedy");
            require(window.serviceInstallButton_->isEnabled() && window.serviceStartButton_->isEnabled(), "hidden dispatch remains enabled");
            require(window.settingsRetry_->text() == "Restore" && mutations == 0, "primary repair does not dispatch legacy service buttons");
            mutations = 0;
        }
        window.manualStartInspection_ = true;
        window.helloReady_ = true; window.statusNeeded_ = false;
        require(window.controlBlocked(), "manual service inspection blocks profile activation");
        window.manualStartInspection_ = false;
        window.helloReady_ = true;
        window.statusNeeded_ = false;
        window.state_ = "disconnected";
        window.updateCoreAvailability();
        require(window.availabilityDetails_->isHidden() && window.settingsRetry_->isHidden(),
                "ready disconnected Core needs no repair banner");
        require(window.settingsAvailability_->text() == "The service is running and responding.",
                "VPN disconnection is independent of Core readiness");
        window.core_.setEndpoint("bimeron-verification-" + QUuid::createUuid().toString());
        window.beginAvailabilityVerification();
        window.core_.cancel();
        require(!window.helloReady_ && window.statusNeeded_ && window.availabilityVerificationDeadline_ > 0,
                "successful helper operation requires a new hello and status");
        require(window.settingsAvailability_->text().contains("Waiting for service response"),
                "helper completion alone is not reported ready");
        window.helloReady_ = true;
        window.updateCoreAvailability();
        require(window.availabilityVerificationDeadline_ > 0 && !window.availabilityDetails_->isHidden(),
                "hello without authoritative status does not complete verification");
        window.serviceObservation_ = MainWindow::ServiceObservation::Running;
        window.availabilityVerificationDeadline_ = window.pollClock_.elapsed() + 1;
        QThread::msleep(2);
        window.updateCoreAvailability();
        require(window.availabilityVerificationFailed_ && !window.availabilityVerificationDeadline_
                && !window.repairFailure_.isEmpty(),
                "verification deadline produces an actionable terminal failure");
        require(!window.settingsRetry_->isHidden(), "verification failure retains retry");
        window.statusNeeded_ = false;
        window.updateCoreAvailability();
        require(!window.availabilityVerificationFailed_ && window.availabilityDetails_->isHidden()
                && window.settingsAvailability_->text() == "The service is running and responding.",
                "later authoritative readiness clears obsolete verification failure");
    }

    static void repairQuitOwnership() {
        for (bool cleanup : {false, true}) {
            MainWindow window;
            window.core_.cancel();
            for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
            window.repairSession_ = true;
            window.development_->restoreService_ = cleanup;
            window.development_->interruptedRecovery_ = false;
            require(window.development_->needsCleanup() == cleanup, "quit cleanup precondition");
            int launches = 0;
            window.repairCommandTest_ = [&](const QStringList &) { ++launches; };
            const auto phase = window.development_->phase_;
            window.requestShutdown();
            QElapsedTimer elapsed;
            elapsed.start();
            waitFor([&] { return elapsed.elapsed() >= 300; });
            require(window.repairSession_ && !window.quitRequested_ && !window.developmentExit_
                && !window.development_->busy() && window.development_->phase_ == phase
                && window.development_->needsCleanup() == cleanup && launches == 0,
                "quit during pending authorization preserves repair ownership without development transition or elevation");
            window.development_->restoreService_ = false;
        }
    }
    static void ssconfConsent() {
        QTemporaryDir dir;
        const QString path = dir.filePath("profile.conf");
        const QByteArray bytes = "[Profile]\nVersion=1\nName=Demo\n[AccessKey]\nSSConf=ssconf://example.invalid\n[Interface]\nMode=proxy\n";
        require(ProfileStore::writeConfig(path, bytes), "SSConf fixture profile");
        QLocalServer server;
        require(server.listen("ssconf-" + QUuid::createUuid().toString()), "SSConf local endpoint");
        MainWindow window;
        window.core_.cancel();
        for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
        window.core_.setEndpoint(server.serverName());
        window.validationExecutable_ = QCoreApplication::applicationFilePath();
        window.startupPreparationPending_ = false;
        window.autoConnectAttempted_ = true;
        window.store_ = ProfileStore(dir.filePath("profiles"));
        window.profiles_ = {{"demo", "Demo", path}, {"other", "Other", dir.filePath("other.conf")}};
        window.profileList_->clear();
        window.profileList_->addItems({"Demo", "Other"});
        window.profileList_->setCurrentRow(0, QItemSelectionModel::ClearAndSelect);
        QList<QJsonObject> starts;
        QString owner;
        bool supported = true;
        QJsonObject failed{{"State", "failed"}, {"LastError", "ssconf_redirect_consent_required"},
            {"SSConfConsent", QJsonObject{{"id", "first"}, {"from", "https://a.invalid"}, {"to", "https://b.invalid"}}}};
        QObject::connect(&server, &QLocalServer::newConnection, &server, [&] {
            auto *socket = server.nextPendingConnection();
            QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            QObject::connect(socket, &QLocalSocket::readyRead, socket, [&, socket] {
                if (!socket->canReadLine()) return;
                const auto req = QJsonDocument::fromJson(socket->readLine()).object();
                const auto cmd = req.value("command").toString();
                QJsonObject reply{{"version", 1}, {"id", req.value("id")}, {"instance", "fixture"},
                    {"status", QJsonObject{{"State", "disconnected"}}}};
                if (cmd == "hello") {
                    QJsonObject caps{{"proxy", true}, {"ipv6", true}};
                    if (supported) caps.insert("ssconfRedirectConsent", 1);
                    reply.insert("capabilities", caps);
                } else if (cmd == "start") {
                    starts.append(req);
                    owner = req.value("ssconf_operation").toString();
                } else if (cmd == "status") {
                    require(!req.contains("instance"), "status has no instance field");
                    if (!owner.isEmpty()) {
                        require(req.value("ssconf_operation") == owner, "owner status carries operation");
                        reply.insert("status", failed);
                    }
                }
                socket->write(QJsonDocument(reply).toJson(QJsonDocument::Compact) + '\n');
                socket->flush();
            });
        });
        for (const QString action : {"accept", "decline", "close", "switch", "background", "legacy"}) {
            owner.clear();
            starts.clear();
            supported = action != "legacy";
            window.invalidateConnection();
            window.autoConnectAttempted_ = true;
            window.profileList_->setCurrentRow(0, QItemSelectionModel::ClearAndSelect);
            require(window.core_.request("hello") && waitFor([&] { return window.helloReady_ && !window.statusNeeded_ && !window.core_.busy(); }),
                    "SSConf hello synchronized");
            if (action == "background") require(window.startProfile(0), "background validation");
            else window.toggleConnection();
            require(waitFor([&] { return starts.size() == 1 && !window.statusNeeded_ && !window.core_.busy() && window.operation_.isEmpty(); }),
                    "initial start and status");
            const auto first = starts.first();
            require(first.value("config") == path && !first.contains("ssconf_consent_id"), "initial config");
            if (!supported || action == "background") {
                require(!first.contains("ssconf_operation") && !first.contains("instance") && !window.ssconfDialog_, "ordinary start");
                continue;
            }
            require(QRegularExpression("^[0-9a-f]{64}$").match(owner).hasMatch() && first.value("instance") == "fixture", "manual operation");
            auto *box = window.ssconfDialog_.data();
            require(box && box->text().contains("https://b.invalid"), "origin confirmation");
            window.requestStatus();
            require(waitFor([&] { return !window.core_.busy(); }) && window.ssconfDialog_ == box, "duplicate status reuses prompt");
            if (action == "accept") {
                box->button(QMessageBox::Yes)->click();
                require(waitFor([&] { return starts.size() == 2 && !window.core_.busy() && !window.statusNeeded_ && window.operation_.isEmpty(); }), "retry");
                const auto retry = starts.last();
                require(retry.value("config") == path && retry.value("ssconf_operation") == first.value("ssconf_operation")
                    && retry.value("ssconf_consent_id") == "first" && retry.value("instance") == "fixture" && !window.ssconfDialog_, "guarded single retry");
                failed.insert("SSConfConsent", QJsonObject{{"id", "second"}, {"from", "https://b.invalid"}, {"to", "https://c.invalid"}});
                window.requestStatus();
                require(waitFor([&] { return window.ssconfDialog_ && !window.core_.busy(); })
                    && window.ssconfDialog_->text().contains("https://c.invalid"), "next transition prompts separately");
                window.ssconfDialog_->reject();
                failed.insert("SSConfConsent", QJsonObject{{"id", "first"}, {"from", "https://a.invalid"}, {"to", "https://b.invalid"}});
            } else {
                if (action == "switch") window.profileList_->setCurrentRow(1);
                else if (action == "close") box->close();
                else box->button(QMessageBox::No)->click();
                require(window.ssconfOperation_.isEmpty() && !window.ssconfDialog_ && !window.validationProcess_
                    && starts.size() == 1, "dismissed attempt cannot restart");
            }
        }
        QFile profile(path);
        require(profile.open(QIODevice::ReadOnly) && profile.readAll() == bytes && window.profileList_->currentRow() == 0,
                "profile and selected row survive the consent flow");
    }

    static void wireGuardReservedRuntime() {
        QTemporaryDir directory;
        require(directory.isValid(), "Reserved test directory");
        QLocalServer server;
        require(server.listen("wg-reserved-" + QUuid::createUuid().toString()), "Reserved fixture endpoint");
        MainWindow window;
        window.core_.cancel();
        window.core_.setEndpoint(server.serverName());
        for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
        window.validationExecutable_ = QCoreApplication::applicationFilePath();
        window.store_ = ProfileStore(directory.filePath("profiles"));
        window.profiles_.clear();
        window.startupPreparationPending_ = false;
        window.autoConnectAttempted_ = true;
        window.nextServiceInspection_ = window.pollClock_.elapsed() + 30000;
        WireGuardCore::setRunner([](const QString &, const QByteArray &input, QString *) {
            const auto request = QJsonDocument::fromJson(input).object();
            const QString op = request.value("op").toString();
            QJsonObject reply{{"version", 1}};
            if (op == "capabilities") reply.insert("capabilities", QJsonObject{{"supported", true}, {"document_api", 1}, {"reserved", true}});
            else if (op == "detect" || op == "inspect") {
                reply.insert("format", "wireguard");
                QJsonObject fields;
                if (request.value("text").toString().contains("Reserved = "))
                    fields.insert("Peer/Reserved", "0, 2, 255");
                reply.insert("fields", fields);
            }
            return reply;
        });
        QString error;
        const QByteArray wrapper = window.wireGuardTemplate("Reserved runtime").toUtf8();
        const QByteArray key = "[Interface]\nPrivateKey = TEST\n[Peer]\nEndpoint = 203.0.113.1:51820\n";
        const QString plain = window.store_.createPair(wrapper, key, &error);
        const QString reserved = window.store_.createPair(wrapper, key + "Reserved = 0, 2, 255\n", &error);
        require(!plain.isEmpty() && !reserved.isEmpty(), "create both WireGuard pairs");
        window.profiles_ = {Profile{"reserved", "Reserved", reserved}, Profile{"plain", "Plain", plain}};
        QJsonObject wireGuard{{"supported", true}};
        QString instance;
        int starts = 0;
        bool holdStatus = false;
        QPointer<QLocalSocket> heldSocket;
        QJsonValue heldId;
        QObject::connect(&server, &QLocalServer::newConnection, &server, [&] {
            auto *socket = server.nextPendingConnection();
            QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            QObject::connect(socket, &QLocalSocket::readyRead, socket, [&, socket] {
                if (!socket->canReadLine()) return;
                const auto request = QJsonDocument::fromJson(socket->readLine()).object();
                const QString command = request.value("command").toString();
                if (command == "status" && holdStatus) {
                    heldSocket = socket;
                    heldId = request.value("id");
                    return;
                }
                QJsonObject reply{{"version", 1}, {"id", request.value("id")}, {"instance", instance},
                    {"status", QJsonObject{{"State", "disconnected"}}}};
                if (command == "hello") {
                    reply.insert("capabilities", QJsonObject{{"vpn", true}, {"ipv6", true}, {"wireguard", wireGuard}});
                    reply.insert("daemon_session_guards", true);
                } else if (command == "start") {
                    require(request.value("instance").toString() == instance, "WireGuard start is bound to the hello instance");
                    ++starts;
                }
                socket->write(QJsonDocument(reply).toJson(QJsonDocument::Compact) + '\n');
                socket->flush();
            });
        });
        const auto attempt = [&](bool expected, int row) {
            const int before = starts;
            QString notice;
            QTimer dismiss;
            QObject::connect(&dismiss, &QTimer::timeout, [&] {
                if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                    notice = box->objectName();
                    box->reject();
                }
            });
            dismiss.start(1);
            const bool started = window.startProfile(row);
            require(started == expected && bool(window.validationProcess_) == expected, "selected pair and responding service gate Start");
            require(expected || notice == "wireGuardReservedUpdate", "unsupported runtime offers Core management");
            if (expected)
                require(waitFor([&] { return starts == before + 1 && window.operation_.isEmpty() && !window.statusNeeded_ && !window.core_.busy(); }),
                    "supported selected pair sends one guarded Start");
            else
                require(starts == before, "unsupported selected pair sends no Start");
        };
        for (const auto &advertisement : {QJsonValue(QJsonValue::Undefined), QJsonValue(false), QJsonValue(true)}) {
            window.invalidateConnection();
            instance = QUuid::createUuid().toString();
            if (advertisement.isUndefined()) wireGuard.remove("reserved");
            else wireGuard.insert("reserved", advertisement);
            require(window.core_.request("hello") && waitFor([&] { return window.helloReady_ && !window.statusNeeded_ && !window.core_.busy(); }),
                "synchronize to the responding service");
            attempt(advertisement.toBool(), 0);
            attempt(true, 1);
        }
        QFile wrapperFile(plain);
        require(wrapperFile.open(QIODevice::ReadOnly), "read the managed WireGuard wrapper");
        const QString keyPath = ProfileStore::keyFilePath(plain,
            ProfileStore::keyFileReference(QString::fromUtf8(wrapperFile.readAll())));
        wrapperFile.close();
        require(QFile::remove(keyPath), "remove only the managed WireGuard fixture");
        const int startsBeforeUnreadableKey = starts;
        const auto unavailable = [&](const QString &expected) {
            QString notice;
            QTimer dismiss;
            QObject::connect(&dismiss, &QTimer::timeout, [&] {
                if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                    notice = box->text();
                    box->reject();
                }
            });
            dismiss.start(1);
            require(!window.startProfile(1) && notice == expected && starts == startsBeforeUnreadableKey,
                "unavailable WireGuard configuration reports its reason and never sends Start");
        };
        unavailable(MainWindow::tr("The WireGuard configuration file was not found. Add the profile again or restore the file."));
        require(ProfileStore::writeConfig(keyPath, QByteArray(64 * 1024 + 1, 'x'), &error), "write oversized WireGuard fixture");
        unavailable(MainWindow::tr("The selected Core cannot open this WireGuard configuration. Check the profile file or update Core."));
        require(ProfileStore::writeConfig(keyPath, key, &error), "restore the WireGuard fixture");
        for (const bool replaceInstance : {true, false}) {
            const int before = starts;
            holdStatus = true;
            require(window.startProfile(0) && window.core_.request("status"), "validate while a status reply is pending");
            require(waitFor([&] { return heldSocket && window.startReadyPath_ == reserved; }), "validation queues Start behind the status reply");
            holdStatus = false;
            if (replaceInstance) instance = QUuid::createUuid().toString();
            const QJsonObject status = replaceInstance ? QJsonObject{{"State", "disconnected"}}
                : QJsonObject{{"State", "connected"}, {"Session", QJsonObject{{"active", true}, {"id", "new-session"}, {"mode", "vpn"}}}};
            const QJsonObject reply{{"version", 1}, {"id", heldId}, {"instance", instance}, {"status", status}};
            heldSocket->write(QJsonDocument(reply).toJson(QJsonDocument::Compact) + '\n');
            heldSocket->flush();
            heldSocket.clear();
            require(waitFor([&] { return window.startReadyPath_.isEmpty() && window.operation_.isEmpty()
                && !window.core_.busy() && window.helloReady_ && !window.statusNeeded_; }), "discard queued Start after the service state changes");
            require(starts == before && (replaceInstance ? window.instance_ == instance : window.sessionActive_),
                "replacement instance or a newly active session prevents Start");
        }
        QThreadPool::globalInstance()->waitForDone();
        WireGuardCore::setRunner({});
        std::fprintf(stdout, "Reserved: hello missing/false blocks Reserved, true allows it; plain WireGuard and instance guards passed.\n");
    }

    static void wireGuardReservedReal(const QString &core, const QString &legacy) {
        QTemporaryDir directory;
        bool reserved = false;
        require(directory.isValid() && WireGuardCore::cliSupported(core, nullptr, nullptr, &reserved) && reserved,
            "real Reserved CLI fixture");
        MainWindow window;
        window.core_.cancel();
        window.core_.setEndpoint("wg-reserved-real-" + QUuid::createUuid().toString());
        for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
        window.validationExecutable_ = core;
        window.store_ = ProfileStore(directory.filePath("profiles"));
        window.profiles_.clear();
        window.capabilities_ = {{"vpn", true}, {"ipv6", true}, {"wireguard", QJsonObject{{"supported", true}}}};
        const QString authority = "yAnz5TF%2BlXXJte14tji3zlMNq%2Bhd2rYUIgJBgB3fBmk%3D@203.0.113.1:51820"
            "?publickey=xTIBA5rboUvnH4htodjb6e697QjLERt1NAB4mZqp8Dg%3D&address=10.0.0.2%2F32&allowedips=0.0.0.0%2F0";
        const auto readPair = [](const QString &path) {
            QFile profile(path);
            require(profile.open(QIODevice::ReadOnly), "read saved wrapper");
            QByteArray data;
            require(ProfileStore::readKeyFile(path, ProfileStore::keyFileReference(QString::fromUtf8(profile.readAll())), &data),
                "read saved WireGuard file");
            return data;
        };
        QString error;
        const QString source = directory.filePath("provider.conf");
        const auto conf = WireGuardCore::importUri(core, "wg://" + authority + "&reserved=0-2-255");
        require(conf.answered() && !conf.text().isEmpty() && ProfileStore::writeConfig(source, conf.text().toUtf8(), &error), "write provider .conf");
        QString unexpected;
        std::function<void(ProfileEditorDialog *)> edit;
        QTimer modal;
        QObject::connect(&modal, &QTimer::timeout, [&] {
            if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                unexpected = box->objectName().isEmpty() ? box->windowTitle() : box->objectName();
                box->reject();
            } else if (auto *editor = qobject_cast<ProfileEditorDialog *>(QApplication::activeModalWidget())) {
                if (edit) edit(editor);
                else editor->reject();
            }
        });
        modal.start(10);
        require(window.importWireGuardLink("wg://" + authority + "&reserved=0%2C2%2C255", "WG", &window), "real wg:// import");
        require(window.importWireGuardLink("wireguard://" + authority + "&reserved=0-2-255", "WireGuard", &window), "real wireguard:// import");
        require(window.importProfile(source) && window.profiles_.size() == 3, "real .conf import");
        const auto lastByte = [](ProfileEditorDialog *editor) { return editor->findChild<QLineEdit *>("wireGuardReservedByte3"); };
        for (int row = 0; row < window.profiles_.size(); ++row) {
            const QString path = window.profiles_.at(row).path;
            bool visited = false;
            edit = [&](ProfileEditorDialog *editor) {
                require(lastByte(editor)->text() == "255", "real import populates Reserved");
                visited = true;
                lastByte(editor)->setText("42");
                editor->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
                if (editor->result() != QDialog::Accepted) editor->reject();
            };
            window.editProfile(row);
            const QByteArray saved = readPair(path);
            require(visited && unexpected.isEmpty() && saved.contains("Reserved = 0, 2, 42"),
                "save Reserved through real CLI with old-service capabilities");
            visited = false;
            edit = [&](ProfileEditorDialog *editor) {
                require(lastByte(editor)->text() == "42", "reopen saved real profile");
                visited = true;
                editor->reject();
            };
            window.editProfile(row);
            require(visited && unexpected.isEmpty(), "real profile reopens");
            if (!legacy.isEmpty()) {
                bool legacyReserved = true;
                require(WireGuardCore::cliSupported(legacy, nullptr, nullptr, &legacyReserved) && !legacyReserved, "legacy CLI lacks Reserved");
                window.validationExecutable_ = legacy;
                visited = false;
                edit = [&](ProfileEditorDialog *editor) {
                    require(editor->findChild<QPlainTextEdit *>("wireGuardRawConfig")->isReadOnly(), "legacy CLI keeps the Reserved document read-only");
                    visited = true;
                    editor->reject();
                };
                window.editProfile(row);
                require(visited && unexpected.isEmpty() && readPair(path) == saved, "legacy CLI preserves saved bytes");
                window.validationExecutable_ = core;
            }
        }
        const QString explicitPath = directory.filePath("explicit-wireguard.conf");
        const QByteArray explicitConfig = "[Profile]\nVersion = 1\n[AccessKey]\nType = wireguard\n"
            "PrivateKey = yAnz5TF+lXXJte14tji3zlMNq+hd2rYUIgJBgB3fBmk=\n"
            "Address = 10.0.0.2/32\nPublicKey = xTIBA5rboUvnH4htodjb6e697QjLERt1NAB4mZqp8Dg=\n"
            "Endpoint = 203.0.113.1:51820\nAllowedIPs = 0.0.0.0/0\nReserved = 0, 2, 255\n";
        edit = {};
        require(ProfileStore::writeConfig(explicitPath, explicitConfig, &error) && window.importProfile(explicitPath)
            && window.profiles_.size() == 4 && unexpected.isEmpty(), "Core accepts import of standalone explicit WireGuard");
        const int explicitRow = window.profiles_.size() - 1;
        require(!window.packetProfile(explicitRow), "Desktop does not offer packet Start for standalone Type=wireguard");
        window.startupPreparationPending_ = false;
        window.helloReady_ = true;
        window.statusNeeded_ = false;
        window.state_ = "disconnected";
        require(!window.startProfile(explicitRow) && !window.validationProcess_, "standalone Type=wireguard cannot bypass the Start gate");
        std::fprintf(stdout, "Reserved: standalone Type=wireguard imports with real Core but has no Desktop Start path.\n");
        std::fprintf(stdout, "Reserved: real wg://, wireguard:// and .conf import, Save and reopen passed; legacy CLI check %s.\n",
            legacy.isEmpty() ? "skipped" : "passed");
    }

    // Exercises import/validation and the local Start gates with a real document CLI.
    // The control client has a private, unserved endpoint throughout the test.
    static void wireGuardRouting(const QString &core) {
        QTemporaryDir directory;
        require(directory.isValid() && QFileInfo(core).isExecutable(), "real Core routing fixture");
        const QString database = directory.filePath("geoip.dat");
        QString error;
        // One protobuf country group, "zz", with the network 203.0.113.0/24.
        require(ProfileStore::writeConfig(database, QByteArray::fromHex("0a0e0a027a7a12080a04cb0071001018"), &error), "synthetic country database");
        MainWindow window;
        window.core_.cancel();
        window.core_.setEndpoint("wg-routing-" + QUuid::createUuid().toString());
        for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
        window.validationExecutable_ = core;
        window.store_ = ProfileStore(directory.filePath("profiles"));
        window.profiles_.clear();
        window.capabilities_ = {{"vpn", true}, {"ipv6", true}, {"geoip_split", true},
            {"geodata_schema", "v2ray-protobuf"}, {"wireguard", QJsonObject{{"supported", true}}}};
        const auto selection = GeoDataSelection::instance();
        const auto previous = selection->selection();
        require(selection->apply(GeoDataSelection::Paths{{"geoip", database}}, core, {}, &error), "select country database");
        const QString key = QStringLiteral("[Interface]\nPrivateKey = %1\nAddress = 10.0.0.2/32\n"
            "[Peer]\nPublicKey = %2\nEndpoint = 192.0.2.1:51820\nAllowedIPs = 0.0.0.0/0\n")
            .arg(QString::fromLatin1(QByteArray(32, 'a').toBase64()), QString::fromLatin1(QByteArray(32, 'b').toBase64()));
        const QString wrapper = window.wireGuardTemplate("Routing") + "[ Rule ]\nGeoIP = zz\nAction = direct\n";
        const QString source = directory.filePath("source.conf");
        require(ProfileStore::writeConfig(source, wrapper.toUtf8(), &error)
            && ProfileStore::writeConfig(directory.filePath("wireguard.conf"), key.toUtf8(), &error), "transferred pair");
        QTimer dismiss;
        QObject::connect(&dismiss, &QTimer::timeout, [] {
            if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) dialog->reject();
        });
        dismiss.start(10);
        require(window.importProfile(source) && window.profiles_.size() == 1, "import pair with active country rule");
        const QString relocated = directory.filePath("relocated.conf");
        require(ProfileStore::writeConfig(relocated, (wrapper + "[GeoData]\nGeoSiteFile = groups.dat\n").toUtf8(), &error),
            "write pair with another relative dependency");
        require(!window.importProfile(relocated) && window.profiles_.size() == 1,
            "managed sibling does not exempt an unrelated relative database reference");
        const QString savedPath = window.profiles_.first().path;
        QFile file(savedPath);
        require(file.open(QIODevice::ReadOnly), "read imported pair");
        const QString saved = QString::fromUtf8(file.readAll());
        file.close();
        require(saved.contains("GeoIPFile") && saved.contains("GeoIP = zz"), "materialize the selected database");
        const QString only = QString(saved).replace("[Routing]", "[Routing]\nAllowedIPsMode = \"\\x6fnly\"")
            + "[Rule]\nDomain = example.invalid\nAction = direct\n";
        require(ProfileStore::writeConfig(savedPath, only.toUtf8(), &error), "save retained routing rules");
        require(selection->apply(GeoDataSelection::Paths{}, core, {}, &error), "clear shared database selection");
        require(QFile::remove(database), "remove inactive rule database");
        // Dismissing the negative import can process a failed mock-endpoint poll.
        // Establish the service capabilities for this independent Start scenario.
        window.capabilities_ = {{"vpn", true}, {"ipv6", true}, {"wireguard", QJsonObject{{"supported", true}}}};
        require(GeoDataSelection::requiredKinds(wrapper) == QStringList{"geoip"}
            && GeoDataSelection::withoutRules(wrapper, {"geoip"}).contains("# GeoIP = zz")
            && GeoDataSelection::requiredKinds(only).isEmpty(), "spaced rule header respects routing mode");
        CoreFailure refusal;
        require(!window.validatePair(wrapper, key, directory.path(), source, directory.path(), &refusal)
            && refusal.text.contains("GeoIP"), "missing database does not bypass the service capability for an active rule");
        require(window.validateConfig(savedPath, &error), "inactive rules need no service capability or database");
        require(window.geoDataBlocker(0).isEmpty(), "inactive country rule needs no shared database check");
        window.state_ = "disconnected";
        window.helloReady_ = true;
        window.statusNeeded_ = false;
        window.startupPreparationPending_ = false;
        require(window.startProfile(0) && window.validationProcess_, "AllowedIPs only passes local Start gates");
        // Drop the validation before the event loop can submit a Start request.
        window.invalidateConnection();
        require(selection->apply(previous, core, {}, &error), "restore test database selection");
    }

    static void bomImport() {
        QTemporaryDir directory;
        require(directory.isValid(), "BOM import fixture");
        MainWindow window;
        window.core_.cancel();
        window.core_.setEndpoint("bom-import-" + QUuid::createUuid().toString());
        for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
        window.validationExecutable_ = QCoreApplication::applicationFilePath();
        window.store_ = ProfileStore(directory.filePath("store"));
        window.profiles_.clear();
        const QByteArray config("[Profile]\nName = BOM fixture\n[AccessKey]\nSOCKS5 = socks5://localhost:1080\n[Interface]\nMode = proxy\n");
        const QString source = directory.filePath("BOM fixture.conf");
        int dialogs = 0;
        QTimer dismiss;
        QObject::connect(&dismiss, &QTimer::timeout, [&] {
            if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                ++dialogs; dialog->reject();
            }
        });
        dismiss.start(10);
        QString error;
        require(ProfileStore::writeConfig(source, QByteArray::fromHex("efbbbf") + config, &error), "write BOM import");
        require(window.importProfile(source) && dialogs == 0, "GUI accepts BOM profile without correction");
        require(window.profiles_.size() == 1, "BOM profile added once");
        QFile stored(window.profiles_[0].path);
        require(stored.open(QIODevice::ReadOnly) && stored.readAll() == config, "GUI stores without BOM");
        QFile original(source);
        require(original.open(QIODevice::ReadOnly) && original.readAll() == QByteArray::fromHex("efbbbf") + config,
            "BOM source retained");
        original.close();
        require(ProfileStore::writeConfig(source, config + QByteArray::fromHex("c328"), &error), "write invalid UTF-8 import");
        require(!window.importProfile(source) && dialogs == 1 && window.profiles_.size() == 1,
            "GUI rejects invalid UTF-8 before validation/storage");
    }
#ifdef Q_OS_WIN
    static void managedUpdateMenu() {
        MainWindow window;
        if (!window.trayMenu_) window.trayMenu_ = new QMenu(&window);
        window.helloReady_ = true;
        window.statusNeeded_ = true;
        window.msiCoordinator_ = {{"fixture", true}};
        window.rebuildTrayMenu();
        auto *menu = window.updatesMenu_;
        const bool review = QCoreApplication::arguments().contains("--msi-core-operation");
        const int count = review ? 2 : 1;
        require(menu && menu->menuAction()->isVisible() && menu->actions().size() == count,
                "eligible main-window menu exposes the operation-specific actions");
        for (auto *action : menu->actions())
            require(window.trayMenu_->actions().contains(action), "both menus use the same action");
        if (review)
            require(menu->actions().first()->text() == window.tr("Review pending Core update"),
                    "pending operation exposes the standard review action");
        if (review) {
            window.instance_ = QString(32, 'b');
            window.startupPreparationPending_ = false;
            void exerciseReviewMenu(QMenu *, QAction *);
            exerciseReviewMenu(menu, menu->actions().first());
        }
        QPointer<QAction> update = menu->actions().last();
        require(update->text() == window.tr("Update Desktop from MSI..."), "standard update action");
        int triggers = 0;
        QObject::connect(update, &QAction::triggered, &window, [&] { ++triggers; });
        menu->setActiveAction(update);
        QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QApplication::sendEvent(menu, &enter);
        require(triggers == 1, "Enter triggers the shared action once");
        window.rebuildTrayMenu();
        require(update.isNull() && menu->actions().size() == count, "rebuild releases the previous action");
        window.msiCoordinator_ = {};
        window.rebuildTrayMenu();
        require(menu->actions().isEmpty() && !menu->menuAction()->isVisible(), "capability loss removes the entry");
    }
#endif
#ifdef BIMERON_RESTORE_TARGET_SHA256
    static void guardedRepairTerminal() {
        const QString id(32, 'a');
        const QString newer(32, 'b');
        const QString path = QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
                                 .filePath("restore-operation.ini");
        const QJsonObject refusal{{"version", 2}, {"operation_id", id}, {"done", true}, {"stage", "inspect"},
                                 {"outcome", "unknown"}, {"current_state", "unavailable"}, {"code", "proof_unavailable"}};
        const auto exercise = [&](QJsonObject event, bool peerVerified, bool published, bool superseded, bool clear) {
            MainWindow window;
            for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
            window.core_.cancel();
            QSettings journal(path, QSettings::IniFormat);
            const QString expected = superseded ? newer : id;
            journal.setValue("operation", expected);
            journal.sync();
            QLocalServer server;
            const QString endpoint = "repair-terminal-" + QUuid::createUuid().toString(QUuid::Id128);
            require(server.listen(endpoint), "private guarded repair fixture");
            window.repairSocket_ = new QLocalSocket(&window);
            window.repairSocket_->connectToServer(endpoint);
            require(waitFor([&] { return server.hasPendingConnections(); }), "guarded repair socket connected");
            auto *writer = server.nextPendingConnection();
            window.guardedRestoreRequest_ = {{"operation_id", id}};
            window.repairSocket_->setProperty("authenticated", peerVerified);
            window.repairSocket_->setProperty("dispatchedId", id);
            const auto deliver = [&](const QJsonObject &message) {
                const auto bytes = QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n';
                writer->write(bytes);
                writer->flush();
                require(waitFor([&] { return window.repairSocket_->bytesAvailable() >= bytes.size(); }),
                        "guarded repair event delivered");
                window.readRepairSession();
            };
            if (published) deliver({{"version", 2}, {"operation_id", id}, {"done", false}, {"stage", "replace"}});
            if (!event.isEmpty()) deliver(event);
            writer->disconnectFromServer();
            window.readRepairSession();
            journal.sync();
            require(journal.value("operation").toString() == (clear ? QString{} : expected),
                    "only a fresh authenticated pre-intent refusal releases the matching disk record");
            journal.remove("operation");
            journal.sync();
        };
        exercise(refusal, true, false, false, true);
        exercise(refusal, false, false, false, false);
        exercise({}, true, false, false, false);
        exercise({}, true, true, false, false);
        exercise(refusal, true, true, false, false);
        exercise(refusal, true, false, true, false);
        auto wrong = refusal;
        wrong["operation_id"] = newer;
        exercise(wrong, true, false, false, false);
        wrong = refusal;
        wrong["stage"] = "replace";
        exercise(wrong, true, false, false, false);
    }
    static void contendedRepairRefusal() {
        const QString id(32, 'd'), newer(32, 'e');
        const auto path = QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
                              .filePath("restore-operation.ini");
        const QJsonObject refusal{{"version", 2}, {"operation_id", id}, {"stage", "inspect"}, {"done", true},
                                 {"outcome", "unknown"}, {"current_state", "unavailable"}, {"code", "proof_unavailable"}};
        QSettings journal(path, QSettings::IniFormat);
        for (bool supersede : {false, true}) {
            MainWindow first;
            journal.setValue("operation", id);
            journal.sync();
            QLockFile busy(path + ".claim");
            require(busy.tryLock(), "hold repair journal lock");
            require(GuardedRestore::saveRefusal(path, refusal, id, true) && first.reconcileSavedRefusal(id),
                    "refusal survives contended cleanup");
            require(journal.value("operation") == id, "contended pending stays on disk");
            MainWindow restarted;
            if (supersede) { journal.setValue("operation", newer); journal.sync(); }
            busy.unlock();
            require(waitFor([&] {
                journal.sync();
                return !GuardedRestore::hasRefusal(path, id)
                    && journal.value("operation").toString() == (supersede ? newer : QString{});
            }) && !restarted.repairMutationWrites_ && !first.repairMutationWrites_,
                    "cleanup after restart is conditional and never dispatches");
            journal.remove("operation");
            journal.sync();
        }
    }
    static void conditionalRepairAvailability() {
        MainWindow window;
        for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
        QLocalServer core, adapter;
        const auto name = "restore-busy-" + QUuid::createUuid().toString(QUuid::Id128);
        require(core.listen(name) && adapter.listen(name + "-adapter"), "private restore poll endpoints");
        window.core_.setEndpoint(core.serverName());
        window.wintunResetClient_.setEndpoint(adapter.serverName());
        window.startupPreparationPending_ = false;
        window.helloReady_ = true;
        window.statusNeeded_ = false;
        window.instance_ = QString(32, 'a');
        window.cleanupBlocked_ = window.reconnect_.residualProtection = true;
        window.serviceObservation_ = MainWindow::ServiceObservation::Running;
        window.nextWintunModeRead_ = -1;
        window.nextStatus_ = window.nextEvents_ = 0;
        int reads = 0;
        window.repairHelloTest_ = [&](QDeadlineTimer &) { ++reads; return QJsonObject{}; };
        window.repairCommandTest_ = [](const QStringList &) { require(false, "no repair may be dispatched"); };
        window.coreManagement_->show();
        window.updateCoreAvailability();
        auto *restore = window.settingsRetry_;
        require(restore->isVisible() && restore->isEnabled(), "idle Restore is available");
        window.poll();
        require(window.core_.busy() && restore->isEnabled(), "ordinary Restore ignores background polling");
        window.repairProofTest_ = [](const QByteArray &) { return QByteArray{}; };
        window.updateCoreAvailability();
        require(!restore->isEnabled() && restore->isVisible(), "active control read disables only proof Restore");
        restore->click();
        require(window.wintunResetClient_.request("get_wintun_adapter_status"), "overlapping adapter read");
        window.core_.cancel();
        window.updateCoreAvailability();
        require(!restore->isEnabled(), "one busy client still blocks Restore");
        require(waitFor([&] { return adapter.hasPendingConnections(); }), "adapter client reached private server");
        auto *peer = adapter.nextPendingConnection();
        const QJsonObject answer{{"version", 1}, {"id", window.wintunResetClient_.lastRequestId()},
            {"instance", window.instance_}};
        peer->write(QJsonDocument(answer).toJson(QJsonDocument::Compact) + '\n');
        peer->flush();
        require(waitFor([&] { return restore->isEnabled(); }) && !window.proofClientsBusy() && !reads,
            "last reply restores availability without replaying the click");
        const auto resume = window.proofPollResumeAt_;
        window.nextStatus_ = 0;
        window.poll();
        require(!window.proofClientsBusy() && restore->isEnabled() && window.proofPollResumeAt_ == resume,
            "redraw neither consumes nor extends the idle window");
        window.statusNeeded_ = true;
        window.poll();
        require(window.core_.busy() && !restore->isEnabled(), "mandatory status starts immediately and disables Restore");
        window.statusNeeded_ = false;
        window.core_.setEndpoint(name + "-replacement");
        require(waitFor([&] { return restore->isEnabled(); }), "endpoint replacement releases the button");
        require(waitFor([&] { return window.pollClock_.elapsed() >= window.proofPollResumeAt_; }),
            "availability window ends without another click");
        window.core_.setEndpoint(core.serverName());
        window.poll();
        require(window.core_.busy() && !restore->isEnabled(), "optional polls resume without starving Restore");
        window.core_.cancel();
        require(waitFor([&] { return restore->isEnabled(); }) && !reads, "cancel releases Restore without consent");
    }

    static void conditionalRepairPipe() {
        const QString instance(32, 'a');
        const QString generation(64, 'b');
        const QJsonObject identity{{"owner", "system"}, {"instance", instance}, {"generation", generation}};
        const auto image = QCoreApplication::applicationFilePath();
        QFile self(image);
        require(self.open(QIODevice::ReadOnly), "read broker fixture executable");
        QCryptographicHash sha(QCryptographicHash::Sha256);
        require(sha.addData(&self), "hash broker fixture");
        self.close();
        QTemporaryDir directory;
        const auto copy = directory.filePath("same-bytes.exe");
        require(QFile::copy(image, copy), "copy fixture image");
        const auto digest = sha.result().toHex();
        for (const QString mode : {"verified", "changed", "stale", "dns", "active", "foreign", "extra", "malformed", "ambiguous", "pending", "different-file", "late-running", "late-disruption", "expired-hello", "lost", "dns-journal",
                                   "proof-ok", "proof-unready", "proof-silent", "proof-lost", "proof-changed", "proof-dns", "proof-file", "proof-empty",
                                   "proof-pending", "proof-owner", "proof-session", "proof-short", "proof-invalid"}) {
            MainWindow window;
            window.core_.cancel();
            for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
            window.repairNonce_ = QUuid::createUuid().toString(QUuid::Id128);
            QLocalServer pipe;
            require(pipe.listen("Bimeron.Repair." + window.repairNonce_), "private broker pipe");
            window.repairSession_ = true;
            window.approvedRepairIdentity_ = {{"instance", instance}, {"recovery_identity", identity}};
            if (mode == "late-running" || mode == "late-disruption") {
                window.approvedRepairIdentity_ = {};
                window.repairDisruption_ = mode == "late-disruption";
                window.serviceObservation_ = MainWindow::ServiceObservation::Running;
            }
            window.pinnedRepairImage_ = PinnedRepairImage::open(mode == "different-file" ? copy : image, digest);
            require(bool(window.pinnedRepairImage_), "retain exact file handle");
            QFile replacement(mode == "different-file" ? copy : image);
            require(!replacement.open(QIODevice::ReadWrite), "held broker excludes writable replacement");
            window.serviceCommandProcess_ = reinterpret_cast<quintptr>(GetCurrentProcess());
            window.repairHelloTest_ = [&](QDeadlineTimer &deadline) {
                if (mode == "expired-hello") deadline.setRemainingTime(0);
                auto observed = identity;
                if (mode == "changed") observed["generation"] = QString(64, 'c');
                if (mode == "foreign") observed["owner"] = "developer";
                if (mode == "extra") observed["unrecognized"] = true;
                if (mode == "malformed") observed["generation"] = "short";
                QJsonObject status{{"KillSwitch", "residual"}};
                if (mode == "active") status["Session"] = QJsonObject{{"active", true}};
                if (mode == "dns") status["LastError"] = "dns_restore_unconfirmed";
                if (mode == "dns-journal") status["LastError"] = "dns_journal_pending_run_recover";
                QJsonObject hello{{"instance", mode == "stale" ? QString(32, 'f') : instance}, {"status", status},
                                  {"capabilities", QJsonObject{{"conditional_recovery_contract", 1}}}};
                if (mode != "ambiguous") hello["recovery_identity"] = observed;
                return hello;
            };
            int proofs = 0;
            if (mode.startsWith("proof-")) {
                require(BrokerProof::recoveryPairPin().isEmpty(), "no working recovery pin in the fixture");
                window.proofRequired_ = true;
                window.instance_ = instance;
                window.helloReady_ = true;
                window.statusNeeded_ = false;
                window.invalidateConnection();
                window.proofConnectionGeneration_ = window.connectionGeneration_;
                if (mode == "proof-short") window.proofWriteTest_ = [](const QByteArray &line) { return line.size() - 1; };
                window.proofService_ = {ControlServerIdentity::serviceOwner, 501, true, 4, 501};
                window.pinnedServiceImage_ = PinnedRepairImage::open(image, digest);
                const QJsonObject status{{"KillSwitch", "residual"}, {"State", "failed"}, {"Attempt", 0},
                    {"Since", "2026-01-01T00:00:00Z"}, {"LastError", "cleanup_failed_run_recover"}};
                window.beforeConsent_ = {{"version", 1}, {"id", QString(32, '1')}, {"instance", instance},
                    {"capabilities", QJsonObject{{"conditional_recovery_contract", 1}, {"broker_image_proof", 1}}},
                    {"recovery_identity", identity}, {"status", status}};
                window.afterConsent_ = window.beforeConsent_;
                window.afterConsent_["id"] = QString(32, '2');
                window.repairProofTest_ = [&](const QByteArray &request) {
                    const auto args = BrokerProof::frame(request, 1024);
                    require(++proofs == 1 && args.size() == 6 && args.value("command") == "verify_recovery_broker"
                        && args.value("recovery_identity") == identity && args.value("nonce") == window.repairNonce_,
                        "one exact service proof request");
                    if (mode == "proof-empty") return QByteArray{};
                    auto result = window.afterConsent_;
                    const auto file = BrokerProof::identify(window.pinnedRepairImage_.get());
                    result["id"] = args.value("id");
                    result["nonce"] = args.value("nonce");
                    result["verified"] = true;
                    result["broker_pid"] = qint64(GetCurrentProcessId());
                    result["volume_serial"] = file.volume;
                    result["file_id"] = mode == "proof-file" ? QString(32, '0') : file.file;
                    if (mode == "proof-dns") {
                        auto pending = result.value("status").toObject();
                        pending["LastError"] = "dns_journal_pending_run_recover";
                        pending["LastErrorPermanent"] = true;
                        result["status"] = pending;
                    }
                    if (mode == "proof-changed") window.instance_ = QString(32, 'c');
                    if (mode == "proof-owner") window.approvedRepairIdentity_ = {};
                    if (mode == "proof-session") window.invalidateConnection();
                    return QJsonDocument(result).toJson(QJsonDocument::Compact) + '\n';
                };
            }
            QSettings journal(QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
                .filePath("restore-operation.ini"), QSettings::IniFormat);
            if (mode == "pending" || mode == "proof-pending") { journal.setValue("operation", QString(32, 'c')); journal.sync(); }
            if (mode == "proof-ok") {
                const auto first = window.beforeConsent_, second = window.afterConsent_;
                int reads = 0, launches = 0;
                window.serviceCommandProcess_ = 0;
                window.repairSession_ = false;
                window.startupPreparationPending_ = false;
                window.cleanupBlocked_ = true;
                window.instance_ = instance;
                window.helloReady_ = true;
                window.statusNeeded_ = false;
                window.repairHelloTest_ = [&](QDeadlineTimer &) {
                    window.proofService_ = {ControlServerIdentity::serviceOwner, 501, true, 4, 501};
                    return ++reads == 1 ? first : second;
                };
                window.repairCommandTest_ = [&](const QStringList &args) {
                    require(++launches == 1 && reads == 2 && window.instance_.isEmpty() && !window.helloReady_
                        && args == QStringList{"repair-session-v3", window.repairNonce_,
                            QString::number(QCoreApplication::applicationPid()), instance}, "launch after consent and reset");
                    pipe.close();
                    require(pipe.listen("Bimeron.Repair." + window.repairNonce_), "private launched broker");
                    window.serviceCommandProcess_ = reinterpret_cast<quintptr>(GetCurrentProcess());
                };
                QTimer::singleShot(0, &window, [] {
                    if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                        box->button(QMessageBox::Yes)->click();
                });
                window.startRepairSession();
                require(launches == 1, "approved pair reaches inert launch");
            }
            window.connectRepairSession();
            require(waitFor([&] { return pipe.hasPendingConnections(); }), "real pipe peer connected");
            auto *peer = pipe.nextPendingConnection();
            const bool recovered = mode == "proof-ok" || mode == "proof-unready" || mode == "proof-silent";
            if (mode == "verified" || mode == "lost" || recovered || mode == "proof-lost" || mode == "proof-invalid") {
                require(waitFor([&] { return peer->canReadLine(); }), "broker received the approved request");
                const auto wire = QJsonDocument::fromJson(peer->readLine()).object();
                require(wire == QJsonObject{{"version", 3}, {"command", "conditional_recovery"}, {"recovery_identity", identity}}
                    && window.repairMutationWrites_ == 1, "one exact conditional recovery send");
                if (mode == "verified" || recovered) {
                    peer->write("{\"version\":3,\"done\":true,\"ok\":true,\"disposition\":\"recovered\"}\n");
                    peer->flush();
                    require(waitFor([&] { return window.repairSessionDone_ && window.repairSessionOK_; }), "verified terminal");
                    if (recovered) {
                        window.serviceCommandProcess_ = 0;
                        window.finishServiceCommand(0);
                        window.core_.cancel();
                        const auto deadline = window.availabilityVerificationDeadline_;
                        require(window.repairVerificationPending_ && window.awaitingRepairStatus_ && window.cleanupBlocked_
                            && deadline > window.pollClock_.elapsed() && !window.helloReady_,
                            "recovered starts a separate fresh readiness check");
                        const QJsonObject inactive{{"active", false}, {"id", "previous"}};
                        const QJsonObject clean{{"State", "disconnected"}, {"LastError", ""}, {"Session", inactive}};
                        const QJsonObject failed{{"State", "failed"}, {"LastError", "cleanup_failed_run_recover"},
                            {"Session", inactive}};
                        const auto reply = [&](const QString &cmd, const QJsonObject &status) {
                            window.handleReply(cmd, {{"instance", instance}, {"status", status}});
                            window.updateCoreAvailability();
                        };
                        if (mode != "proof-silent") {
                            reply("hello", failed);
                            reply("status", failed);
                            require(window.cleanupBlocked_ && window.repairVerificationPending_
                                && window.availabilityVerificationDeadline_ == deadline && !window.repairSnapshot_.ready,
                                "a stale cleanup failure without filters cannot verify repair");
                        }
                        if (mode == "proof-ok") {
                            auto residual = failed;
                            residual["KillSwitch"] = "residual";
                            reply("status", residual);
                            for (const auto &bad : QList<QJsonObject>{
                                    {{"State", "disconnected"}},
                                    {{"State", "disconnected"}, {"LastError", "dns_restore_unconfirmed"}},
                                    {{"State", "disconnected"}, {"LastError", "dns_journal_pending_run_recover"}},
                                    {{"State", "disconnected"}, {"LastError", ""}, {"KillSwitch", "holding"}},
                                    {{"State", "disconnected"}, {"LastError", ""}, {"Session", QJsonObject{{"active", true}}}}}) {
                                reply("status", bad);
                                require(window.repairVerificationPending_ && window.cleanupBlocked_,
                                    "pending DNS, incomplete or protected status cannot clear cleanup");
                            }
                            reply("events", clean);
                            require(window.awaitingRepairStatus_ && window.cleanupBlocked_, "events cannot verify recovery");
                            reply("status", clean);
                            require(!window.cleanupBlocked_ && !window.awaitingRepairStatus_
                                && !window.repairVerificationPending_ && window.repairSnapshot_.ready
                                && window.log_->toPlainText().contains("Recovery check readiness clean"),
                                "fresh clean status from the same instance alone verifies recovery");
                        } else {
                            window.availabilityVerificationDeadline_ = window.pollClock_.elapsed();
                            window.updateCoreAvailability();
                            const auto expected = mode == "proof-silent"
                                ? MainWindow::tr("Failed step: waiting for service response (timeout)")
                                : MainWindow::tr("The service responded, but readiness could not be verified.");
                            require(window.repairFailure_ == expected && !window.repairSnapshot_.ready
                                && window.availabilityVerificationFailed_, "distinguish unready from absent status");
                        }
                        require(window.repairMutationWrites_ == 1 && !peer->bytesAvailable(), "verification never repeats recovery");
                    }
                } else {
                    if (mode == "proof-invalid") {
                        peer->write("{}\n");
                        peer->flush();
                        require(waitFor([&] { return window.repairSessionDone_; }) && !window.repairSessionOK_,
                                "invalid terminal rejected");
                    }
                    peer->abort();
                    window.finishServiceCommand(1);
                    require(window.repairFailure_.contains("unknown"), "lost terminal stays unknown");
                }
            } else {
                require(waitFor([&] { return !window.repairFailure_.isEmpty(); }) && !peer->bytesAvailable()
                        && !window.repairMutationWrites_, "unproven peer or changed identity sends nothing");
            }
            if (mode == "pending" || mode == "proof-pending") { journal.remove("operation"); journal.sync(); }
            if (mode == "proof-short") {
                require(window.proofWriteAttempted_ && !window.repairMutationWrites_
                    && window.repairFailure_.contains("unknown"), "short write stays unknown");
                window.finishServiceCommand(1);
                require(window.repairFailure_.contains("unknown"), "closing cannot resolve a short write");
            }
            if (mode.startsWith("proof-")) require(proofs == 1, "service proof is never replayed");
            window.serviceCommandProcess_ = 0;
        }
    }
    static void pendingRepairTransport() {
        QLocalServer server;
        const auto endpoint = "restore-query-" + QUuid::createUuid().toString(QUuid::Id128);
        const QString id(32, 'b');
        const QString path = QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
                                 .filePath("restore-operation.ini");
        QSettings journal(path, QSettings::IniFormat);
        journal.setValue("operation", id);
        journal.sync();
        qputenv("BIMERON_TEST_RESTORE_ENDPOINT", endpoint.toUtf8());
        const auto checkStartup = [&](MainWindow &window) {
            if (!window.developmentApply_) window.pages_->addWidget(window.developmentPage());
            window.developmentBackend_->setCurrentIndex(1);
            window.developmentPath_->setText("pending-selection");
            window.developmentApply_->click();
            require(window.development_->requestedPath_.isEmpty() && !window.development_->busy(),
                    "Development Apply preserves query-only after unknown");
            int starts = 0;
            window.startupPreparationPending_ = true;
            window.startupIpcChecked_ = true;
            window.serviceObservation_ = MainWindow::ServiceObservation::Stopped;
            window.availabilityFailure_ = CoreClient::Failure::Transport;
            window.advanceStartupPreparation([&] { ++starts; });
            window.poll();
            window.startupPreparationPending_ = false;
            window.helloReady_ = true;
            window.statusNeeded_ = false;
            window.autoConnectAttempted_ = false;
            window.handleReply("status", {{"instance", "fixture"}, {"status", QJsonObject{{"State", "disconnected"}}}});
            require(!window.autoConnectAttempted_ && !starts && !window.startupStartAttempted_ && window.controlBlocked()
                && !window.startProfile(0) && window.pendingRestoreId_ == id,
                "pending outcome fences normal service and profile startup after reconciliation");
        };
        {
            MainWindow offline;
            checkStartup(offline);
            require(offline.guardedRestoreRequest_.isEmpty() && journal.value("operation").toString() == id,
                    "synchronous missing endpoint preserves pending");
        }
        require(server.listen(endpoint), "restore query private transport");
        QStringList commands;
        QObject::connect(&server, &QLocalServer::newConnection, &server, [&] {
            auto *socket = server.nextPendingConnection();
            QObject::connect(socket, &QLocalSocket::readyRead, socket, [&, socket] {
                if (!socket->canReadLine()) return;
                const auto request = QJsonDocument::fromJson(socket->readLine()).object();
                const auto command = request.value("command").toString();
                commands.append(command);
                QJsonObject reply{{"version", 1}, {"id", request.value("id")}, {"instance", "fixture"}};
                if (command == "hello") reply["capabilities"] = QJsonObject{{"guarded_restore_contract", 1}};
                else {
                    require(command == "query_restore" && request.value("operation_id") == id, "only query exact pending ID");
                    reply["error"] = "unknown";
                }
                socket->write(QJsonDocument(reply).toJson(QJsonDocument::Compact) + '\n');
            });
        });
        {
            MainWindow restarted;
            require(waitFor([&] { return commands.size() == 2 && restarted.guardedRestoreRequest_.isEmpty(); }),
                    "asynchronous unknown finished");
            checkStartup(restarted);
            journal.sync();
            require(commands == QStringList{"hello", "query_restore"} && journal.value("operation").toString() == id,
                    "restart reconciles without mutation");
        }
        journal.remove("operation");
        journal.sync();
        {
            MainWindow window;
            if (!window.developmentApply_) window.pages_->addWidget(window.developmentPage());
            window.developmentBackend_->setCurrentIndex(1);
            window.developmentPath_->setText("after-consent");
            QTimer::singleShot(0, &window, [&] {
                auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                require(box != nullptr, "Development Apply opened confirmation");
                journal.setValue("operation", id);
                journal.sync();
                box->button(QMessageBox::Yes)->click();
            });
            window.developmentApply_->click();
            require(window.development_->requestedPath_.isEmpty() && window.pendingRestoreId_ == id
                    && window.development_->status().contains("pending Restore"),
                    "pending recorded during consent blocks actual selection");
            journal.remove("operation");
            journal.sync();
        }
        {
            const QByteArray record = R"({"version":1,"transition":"fc012213-cbd7-484c-9677-593967bce143","stage":"cleanup-confirmed","originalServiceState":"running"})";
            QFile file(DevelopmentCore::recoveryJournalPath());
            require(file.open(QIODevice::WriteOnly | QIODevice::NewOnly) && file.write(record) == record.size(),
                    "create interrupted developer fixture");
            file.close();
            MainWindow window;
            if (!window.developmentApply_) window.pages_->addWidget(window.developmentPage());
            window.developmentBackend_->setCurrentIndex(0);
            window.developmentApply_->click();
            require(window.development_->interruptedRecovery() && !window.development_->busy()
                    && !window.development_->restoreService_ && window.development_->status().contains("no verified clean exit")
                    && file.open(QIODevice::ReadOnly) && file.readAll() == record,
                    "System service Apply preserves untrusted cleanup record and cannot start service");
            file.close();
            require(file.remove(), "remove test recovery record");
        }
        qunsetenv("BIMERON_TEST_RESTORE_ENDPOINT");
    }
    static void unsuitableDisruptiveRepair() {
        for (bool interrupted : {false, true}) {
            MainWindow window;
            window.core_.cancel();
            for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
            window.startupPreparationPending_ = false;
            window.serviceObservation_ = MainWindow::ServiceObservation::Running;
            window.development_->interruptedRecovery_ = interrupted;
            window.development_->interruptedCleanupNeeded_ = interrupted;
            int launches = 0;
            window.repairCommandTest_ = [&](const QStringList &) { ++launches; };
            window.updateCoreAvailability();
            window.settingsRetry_->click();
            require(!launches && !window.repairSession_ && !window.repairFailure_.isEmpty(),
                    "visible Restore refuses unguarded disruption");
            if (interrupted) require(window.development_->interruptedRecovery()
                && window.repairFindings_->text().contains("no verified clean exit"),
                "developer diagnostic preserves unknown ownership");
        }
    }
    static void guardedRepairRouting() {
        const QString digest(64, 'a');
        const QJsonObject ordinary{{"State", "failed"}, {"Session", QJsonObject{{"active", false}}},
            {"LastError", "cleanup_failed_run_recover"}, {"KillSwitch", "residual"}};
        auto update = ordinary;
        update["ResidualReason"] = "update";
        update["ResidualProfile"] = digest;
        update["ResidualGeneration"] = digest;
        auto changed = update;
        changed["ResidualGeneration"] = QString(64, 'b');
        auto incomplete = update;
        incomplete.remove("ResidualProfile");
        const QJsonObject caps{{"kill_switch_update_hold", true}, {"kill_switch_update_resume", true}};
        const auto exercise = [&](QJsonObject before, QJsonObject after, int version, bool legacy = false,
                                  int expireRead = 0, bool proof = false, QString failure = {}) {
            MainWindow window;
            window.core_.cancel();
            for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
            window.startupPreparationPending_ = false;
            window.helloReady_ = true;
            window.statusNeeded_ = false;
            window.instance_ = QString(32, 'a');
            window.cleanupBlocked_ = true;
            int reads = 0;
            if (proof) window.repairProofTest_ = [](const QByteArray &) { return QByteArray{}; };
            window.repairHelloTest_ = [&](QDeadlineTimer &deadline) {
                require(deadline.remainingTime() > 5000 && deadline.remainingTime() <= 6000, "fresh repair hello has an independent six-second budget");
                const auto status = ++reads == 1 ? before : after;
                if (reads == expireRead) deadline.setRemainingTime(0);
                if (proof && reads == 2 && failure == "invalidated") window.statusNeeded_ = true;
                if (status.isEmpty()) return QJsonObject{};
                auto capabilities = caps;
                if (!legacy) {
                    capabilities["guarded_restore_contract"] = 1;
                    capabilities["conditional_recovery_contract"] = 1;
                }
                QJsonObject reply{{"instance", window.instance_}, {"capabilities", capabilities}, {"status", status}};
                if (proof) {
                    if (!legacy) capabilities["broker_image_proof"] = 1;
                    reply["version"] = 1;
                    reply["id"] = QString(32, reads == 1 ? '1' : '2');
                    reply["capabilities"] = capabilities;
                }
                if (!legacy && !status.contains("ResidualReason") && !(reads == 2 && failure == "identity_missing"))
                    reply["recovery_identity"] = QJsonObject{{"owner", "system"}, {"instance", window.instance_},
                        {"generation", reads == 2 && failure == "identity_changed" ? QString(64, 'c') : digest}};
                return reply;
            };
            QJsonObject sent;
            window.repairCommandTest_ = [&](const QStringList &) { sent = window.repairRequest(); };
            QTimer::singleShot(0, &window, [&] {
                if (proof) {
                    window.nextStatus_ = window.nextEvents_ = 0;
                    window.poll();
                    require(!window.core_.busy() && !window.nextStatus_ && !window.nextEvents_,
                        "modal consent defers optional reads");
                    if (failure == "status_needed") window.statusNeeded_ = true;
                }
                if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                    box->button(QMessageBox::Yes)->click();
            });
            window.startRepairSession();
            if (!failure.isEmpty()) {
                const auto log = window.log_->toPlainText();
                require(reads == (failure == "status_needed" ? 1 : 2) && !window.repairConsentPending_
                    && log.contains("Recovery check after " + failure + " ") && log.contains(" ms")
                    && !log.contains(digest) && !log.contains(window.instance_) && !window.proofWriteAttempted_,
                    "consent failure logs only a bounded reason and duration without retry");
            }
            require(sent.value("version").toInt() == version, "Restore selects the expected wire request");
            if (version == 2) require(sent.value("filter_generation") == digest, "guard binds accepted generation");
            if (version == 3) require(sent.size() == 3 && sent.value("command") == QJsonValue("conditional_recovery")
                && sent.value("recovery_identity").toObject().value("generation") == digest, "conditional recovery token");

        };
        exercise(ordinary, ordinary, 3);
        auto journal = ordinary;
        journal["LastError"] = "dns_journal_pending_run_recover";
        journal["LastErrorPermanent"] = true;
        exercise(journal, journal, 0);
        exercise(ordinary, journal, 0);
        auto compatible = ordinary;
        compatible["Attempt"] = 0;
        compatible["Since"] = "2026-01-01T00:00:00Z";
        exercise(compatible, compatible, 0, false, 0, true); // no approved recovery pair pin
        exercise(compatible, compatible, 0, true, 0, true);
        for (const QString reason : {"identity_missing", "identity_changed", "status_needed", "invalidated", "deadline"})
            exercise(compatible, compatible, 0, false, reason == "deadline" ? 2 : 0, true, reason);
        exercise(ordinary, ordinary, 0, false, 1);
        exercise(ordinary, ordinary, 0, false, 2);
        exercise(ordinary, ordinary, 0, true);
        exercise(update, update, 2);
        exercise(update, update, 0, true);
        auto withoutSession = update;
        withoutSession.remove("Session");
        exercise(withoutSession, withoutSession, 2);
        for (const QJsonValue bad : {QJsonValue(QJsonObject{}), QJsonValue(QJsonObject{{"active", "false"}}),
                                     QJsonValue(QJsonObject{{"active", true}}), QJsonValue("invalid")}) {
            auto malformed = update;
            malformed["Session"] = bad;
            exercise(malformed, malformed, 0);
        }
        exercise(update, changed, 0);
        exercise(ordinary, update, 0);
        exercise(update, ordinary, 0);
        exercise(incomplete, incomplete, 0);
        auto orphan = update;
        orphan.remove("ResidualReason");
        exercise(orphan, orphan, 0);
        exercise({}, ordinary, 0);
        exercise(update, {}, 0);

    }
#endif
    static void run() {
#ifdef BIMERON_RESTORE_TARGET_SHA256
        contendedRepairRefusal();
        pendingRepairTransport();
        unsuitableDisruptiveRepair();
        guardedRepairTerminal();
#endif
        const QString wireGuardCore = qEnvironmentVariable("BIMERON_WIREGUARD_CORE");
        if (!wireGuardCore.isEmpty()) wireGuardRouting(wireGuardCore);
        bomImport();
        repairQuitOwnership();
        {
            MainWindow window;
            window.core_.cancel();
            window.core_.setEndpoint("repair-terminal-probe-" + QUuid::createUuid().toString());
            for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
            window.startupPreparationPending_ = false;
            window.serviceObservation_ = MainWindow::ServiceObservation::Stopped;
            window.probeTestMode_ = "valid";
            window.repairSession_ = true;
            window.repairSessionDone_ = true;
            window.repairSessionOK_ = true;
            window.finishServiceCommand(0);
            require(window.serviceStatusProcess_, "terminal repair starts fresh service inspection");
            require(!window.helloReady_ && window.availabilityVerificationDeadline_ > 0,
                "terminal repair requires independent IPC readiness");
            window.core_.cancel(); // This fixture exercises service observation, not IPC.
            require(waitFor([&] { return !window.serviceStatusProcess_; }), "terminal repair service probe completes");
            require(window.serviceObservation_ == MainWindow::ServiceObservation::Running,
                "terminal repair replaces stale stopped observation");
            require(window.serviceStatusLabel_->text() == "Running", "running service header is capitalized");
            require(!window.helloReady_,
                "observed running service still requires independent IPC readiness");
            window.core_.cancel();
            require(window.log_->toPlainText().contains("Repair steps completed; verifying service readiness.")
                && !window.log_->toPlainText().contains("Service repair completed: ready to connect."),
                "helper completion is logged without claiming readiness");
            const QJsonObject healthy{{"instance", "repair-terminal"}, {"status", QJsonObject{{"State", "disconnected"}}}};
            window.handleReply("hello", healthy);
            window.handleReply("status", healthy);
            window.updateCoreAvailability();
            require(window.log_->toPlainText().contains("Service repair completed: ready to connect."),
                "verified repair success reaches Journal");
            const QString previousLog = window.log_->toPlainText();
            window.updateCoreAvailability();
            require(window.log_->toPlainText() == previousLog, "identical service observations do not duplicate Journal entries");
            window.serviceObservation_ = MainWindow::ServiceObservation::Stopped;
            window.lastCoreError_ = "password=visible-diagnostic";
            window.updateCoreAvailability();
            require(window.log_->toPlainText().contains("Service status: Stopped"), "service changes reach Journal");
            require(window.coreManagementDetails_->text().contains("password=visible-diagnostic"),
                "credential-bearing diagnostic details remain visible");
            require(window.repairReport().value("coreDetails").toString() == "password=visible-diagnostic",
                "repair report retains displayed diagnostics");
        }
        {
            MainWindow window;
            window.core_.cancel();
            window.core_.setEndpoint("single-repair-" + QUuid::createUuid().toString());
            for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
            window.startupPreparationPending_ = false;
            window.helloReady_ = false;
            window.statusNeeded_ = true;
            window.probeTestMode_ = "valid";
            window.repairSnapshotTest_ = [](auto &snapshot) {
                snapshot.helperAvailable = true;
                snapshot.helperTrusted = true;
            };
            int launches = 0;
            window.repairCommandTest_ = [&](const QStringList &command) {
                require(command.size() == 3 && command[0] == "repair-session"
                    && command[1].size() == 32
                    && command[2] == QString::number(QCoreApplication::applicationPid()),
                    "one bounded repair request binds nonce and caller PID");
                ++launches;
            };
            for (auto state : {MainWindow::ServiceObservation::Missing, MainWindow::ServiceObservation::Unknown}) {
                window.availabilityVerificationDeadline_ = 0;
                window.serviceObservation_ = state;
                const int before = launches;
                window.startRepairSession();
                require(launches == before + 1 && window.repairSession_, "first Restore requests elevation once");
                window.startRepairSession();
                require(launches == before + 1 && window.repairSession_, "repeated Restore adds no elevation request");
                window.coreManagement_->hide();
                window.openCoreManagement();
                require(window.repairSession_ && !window.settingsRetry_->isEnabled(), "close and reopen retains session");
                window.coreManagement_->hide();
                window.repairSessionDone_ = true;
                window.repairSessionOK_ = true;
                window.finishServiceCommand(0);
                require(launches == before + 1 && window.availabilityVerificationDeadline_ > 0
                    && !window.helloReady_, "session completion verifies readiness without second elevation");
                window.core_.cancel();
                require(waitFor([&] { return !window.serviceStatusProcess_; }), "fixture SCM inspection completes before retry");
                window.core_.cancel();
            }
            window.probeTestMode_.clear();
            window.availabilityVerificationDeadline_ = 0;
            window.serviceObservation_ = MainWindow::ServiceObservation::Unknown;
            window.startRepairSession();
            const int before = launches;
            window.repairSessionDone_ = true;
            window.repairSessionOK_ = false;
            window.finishServiceCommand(1);
            require(launches == before && !window.repairSession_ && !window.repairFailure_.isEmpty(),
                "failed repair or rollback never relaunches elevation");
            require(window.log_->toPlainText().contains("Service repair failed:"), "terminal repair failure reaches Journal");
            window.startRepairSession();
            window.finishServiceCommand(127, "Error creating textual authentication agent: no controlling terminal");
            require(!window.repairSession_ && !window.helloReady_
                && window.repairFailure_.contains("127")
                && window.repairHistory_.join('\n').contains("no controlling terminal"),
                "elevation failure retains diagnostics without claiming broker success");
            window.startRepairSession();
            window.finishServiceCommand(126);
            require(window.servicePermissionCanceled_ && !window.repairSession_ && !window.helloReady_ && !window.cleanupBlocked_,
                "canceled authorization is terminal and retryable");
            window.startRepairSession();
            const int consentLaunches = launches;
            QLocalServer consentServer;
            const QString consentEndpoint = "repair-consent-" + QUuid::createUuid().toString(QUuid::Id128);
            require(consentServer.listen(consentEndpoint), "private consent endpoint");
            window.repairSocket_ = new QLocalSocket(&window);
            window.repairSocket_->connectToServer(consentEndpoint);
            require(waitFor([&] { return consentServer.hasPendingConnections()
                && window.repairSocket_->state() == QLocalSocket::ConnectedState; }), "consent fixture connects");
            auto *consentPeer = consentServer.nextPendingConnection();
            // Authentication is explicitly injected only at this private fixture boundary.
            window.repairSocket_->setProperty("authenticated", true);
            consentPeer->write("{\"stage\":\"replace\"}\n");
            consentPeer->flush();
            require(waitFor([&] { return window.repairSocket_->bytesAvailable() > 0; }), "repair stage arrives");
            window.readRepairSession();
            require(window.log_->toPlainText().contains("Service repair: Replacing service component")
                && !window.repairSessionDone_, "replacement stage is accepted and logged");
            for (const QString kind : {QString("disruption"), QString("network-recovery")}) {
                consentPeer->write(QJsonDocument(QJsonObject{{"consent", kind}}).toJson(QJsonDocument::Compact) + '\n');
                consentPeer->flush();
                require(waitFor([&] { return window.repairSocket_->bytesAvailable() > 0; }), "consent event arrives");
                window.readRepairSession();
#ifdef Q_OS_WIN
                if (kind == "network-recovery" || kind == "disruption") {
                    require(!window.repairConsentDialog_ && waitFor([&] { return consentPeer->canReadLine(); }),
                            "legacy Windows cleanup challenge denied without consent prompt");
                    const auto denial = QJsonDocument::fromJson(consentPeer->readLine()).object();
                    require(denial == QJsonObject{{"consent", kind}, {"approved", false}}, "no v1 fallback");
                    continue;
                }
#endif
                require(window.repairConsentDialog_ && window.repairSession_ && launches == consentLaunches,
                    "fresh consent stays inside the original elevated session");
                require(!window.requestRepairConsent(kind), "duplicate or overlapping challenge rejected");
                const bool approve = kind == "disruption";
#ifdef Q_OS_WIN
                require(window.cleanupBlocked_ == (kind == "network-recovery"),
                        "only authenticated network consent signals unconfirmed cleanup");
#endif
                window.repairConsentDialog_->button(approve ? QMessageBox::Yes : QMessageBox::No)->click();
                require(waitFor([&] { return consentPeer->canReadLine(); }), "consent reply arrives");
                const auto reply = QJsonDocument::fromJson(consentPeer->readLine()).object();
                require(reply.size() == 2 && reply.value("consent") == kind
                    && reply.value("approved") == approve && launches == consentLaunches,
                    "exact consent response preserves approval or denial without elevation");
            }
            window.repairSessionDone_ = true;
            window.repairSessionOK_ = false;
            window.finishServiceCommand(1);
            window.coreManagement_->hide();
            require(launches == consentLaunches && !window.repairSession_, "denial terminates without relaunch");
#ifdef Q_OS_WIN
            require(window.cleanupBlocked_, "denial preserves the broker's cleanup finding");
            window.serviceObservation_ = MainWindow::ServiceObservation::Stopped;
            window.startRepairSession();
            QLocalServer impostor;
            require(impostor.listen("Bimeron.Repair." + window.repairNonce_), "private impostor endpoint");
            window.connectRepairSession();
            require(waitFor([&] { return window.repairFailure_.contains("identity could not be verified"); }),
                "GUI rejects a server unrelated to the elevated process");
            QCoreApplication::processEvents();
            auto *peer = impostor.nextPendingConnection();
            // Authentication can abort before Qt delivers the server's accept.
            require(!peer || peer->bytesAvailable() == 0, "unauthenticated server receives no repair request");
            window.finishServiceCommand(1);
#endif
        }
        {
            MainWindow window;
            window.core_.cancel();
            for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
            window.startupPreparationPending_ = false;
            window.invalidateConnection();
            for (const QString mode : {QString("failed"), QString("malformed"), QString("valid")}) {
                window.probeTestMode_ = mode;
                window.refreshServiceStatus();
                require(waitFor([&] { return !window.serviceStatusProcess_; }), "fixture probe completes");
                const auto report = window.repairReport();
                const QString category = mode == "failed" ? "command-failure" : mode == "malformed" ? "malformed-response" : "observed";
                require(report.value("probeCategory").toString() == category, "actual probe outcome exported");
                const QString description = mode == "failed" ? "Service check command failed"
                    : mode == "malformed" ? "Invalid service check response" : "Service state received";
                require(window.coreManagementDetails_->text().contains(description), "readable probe outcome rendered");
                if (mode == "failed") require(QJsonDocument(report).toJson().contains("secret-probe-fixture")
                    && window.coreManagementDetails_->text().contains("secret-probe-fixture")
                    && window.log_->toPlainText().contains("secret-probe-fixture"), "actual probe diagnostics retained in details, report and Journal");
                if (mode == "valid") require(report.value("failedProbe").toObject().value("category").toString() == "malformed-response", "failed probe retained after successful refresh");
            }
            for (int code = 1; code <= 7; ++code) {
                window.probeTestMode_ = QString("named-%1").arg(code);
                window.refreshServiceStatus();
                require(waitFor([&] { return !window.serviceStatusProcess_; }), "named SCM fixture completes");
                require(window.serviceStateCode_ == QString::number(code) && window.probeCategory_ == "observed",
                    "frozen Core named state accepted");
                require(window.serviceObservation_ == (code == 1 ? MainWindow::ServiceObservation::Stopped
                    : code == 4 ? MainWindow::ServiceObservation::Running : code == 7 ? MainWindow::ServiceObservation::Paused
                    : MainWindow::ServiceObservation::Transitional), "named state observation");
                if (code == 4) require(window.repairFindings_->text().contains("System service: Running"),
                    "named running state rendered in service diagnostics");
            }
            for (const QString mode : {QString("mismatched"), QString("extra"), QString("unknown-state")}) {
                window.probeTestMode_ = mode;
                window.refreshServiceStatus();
                require(waitFor([&] { return !window.serviceStatusProcess_; }), "invalid named SCM fixture completes");
                require(window.probeCategory_ == "malformed-response" && window.serviceStateCode_.isEmpty(),
                    "invalid named states rejected");
            }
            for (const QString mode : {QString("starting"), QString("stopping")}) {
                window.probeTestMode_ = mode;
                window.refreshServiceStatus();
                require(waitFor([&] { return !window.serviceStatusProcess_; }), "transitional service probe completes");
                require(window.log_->toPlainText().contains("Service status: " + mode),
                    "different pending service states each reach Journal");
            }
            for (const QString mode : {QString("missing"), QString("malformed"), QString("stopped"), QString("valid"), QString("missing")}) {
                window.probeTestMode_ = mode;
                window.refreshServiceStatus();
                require(waitFor([&] { return !window.serviceStatusProcess_; }), "advanced probe completes");
                window.updateCoreAvailability();
                require(window.serviceStopButton_->isEnabled() && window.serviceUpdateButton_->isEnabled() && window.serviceUninstallButton_->isEnabled(), "idle advanced controls enabled");
                window.repairCommandPending_ = true;
                window.updateCoreAvailability();
                require(!window.serviceStopButton_->isEnabled() && !window.serviceUpdateButton_->isEnabled() && !window.serviceUninstallButton_->isEnabled(), "pending command disables advanced controls");
                window.repairCommandPending_ = false;
                window.updateCoreAvailability();
                require(window.serviceStopButton_->isHidden() == (mode != "valid"), "stop follows observed state");
                require(window.serviceUpdateButton_->isHidden() == (mode != "valid" && mode != "stopped"), "update follows observed state");
                require(window.serviceUninstallButton_->isHidden() == (mode != "stopped"), "uninstall follows observed state");
                require(window.serviceInstallButton_->isHidden() && window.serviceStartButton_->isHidden(), "primary dispatch controls remain hidden");
                require(window.coreManagement_->findChildren<QDialog *>().isEmpty(), "no nested dialog after state change");
            }
            window.core_.cancel();
        }
        {
            MainWindow window;
            window.core_.cancel();
            window.core_.setEndpoint("repair-workflow-" + QUuid::createUuid().toString());
            for (auto *timer : window.findChildren<QTimer *>()) timer->stop();
            window.startupPreparationPending_ = false;
            window.helloReady_ = false;
            window.statusNeeded_ = true;
            QStringList commands;
            window.repairCommandTest_ = [&](const QStringList &command) { commands.append(command.join(' ')); };
            window.repairInspectionTest_ = [](auto done) { done({DevelopmentCore::StartBlock::None, {}}); };
            window.startServiceAfterInstall_ = true;
            require(window.runServiceCommand({"service", "install"}, "Installing service"), "fake install begins");
            require(!window.runServiceCommand({"service", "start"}, "Starting service"), "duplicate command blocked");
            window.repairWatchdogMs_ = 0;
            window.updateCoreAvailability();
            require(window.repairWatchdogExpired_ && window.repairCommandPending_, "never-exiting helper stays tracked after watchdog");
            window.coreManagement_->hide();
            window.openCoreManagement();
            window.updateCoreAvailability();
            require(window.coreManagementTitle_->text().contains("still running") && !window.settingsRetry_->isEnabled(), "reopened helper retains watchdog and exclusion");
            require(!window.runServiceCommand({"service", "start"}, "Starting service"), "watchdog never permits overlapping mutation");
            window.coreManagement_->hide();
            window.repairWatchdogMs_ = 120000;
            window.probeCategory_ = "malformed-response";
            window.probeExitCode_ = 7;
            window.probeDurationMs_ = 23;
            window.probeObservedAt_ = 123456;
            window.updateCoreAvailability();
            require(window.coreManagementDetails_->text().contains("Invalid service check response"), "readable failed probe category rendered");
            const auto report = window.repairReport();
            require(report.value("probeCategory").toString() == "malformed-response" && report.value("probeExitCode").toInt() == 7
                && report.value("probeObservedAt").toDouble() == 123456, "report preserves structured probe evidence");

            window.finishServiceCommand(0);
            require(commands == QStringList{"service install", "service start"}, "install performs guarded start");
            window.finishServiceCommand(0);
            require(window.availabilityVerificationDeadline_ > 0 && !window.helloReady_ && window.autoConnectAttempted_,
                    "start success verifies readiness without profile auto-connect");
            window.core_.cancel();
            window.helloReady_ = true;
            window.statusNeeded_ = false;
            window.updateCoreAvailability();
            require(!window.availabilityVerificationDeadline_ && !window.manualServiceStartPending_,
                    "verified readiness completes the first start before the separate recovery scenario");
            window.invalidateConnection();
            commands.clear();
            window.startAfterRecovery_ = true;
            require(window.runServiceCommand({"recover"}, "Restoring network"), "authorized fake recovery begins");
            window.finishServiceCommand(0);
            require(commands == QStringList{"recover", "service start"}, "recovery performs fresh guarded start");
            window.finishServiceCommand(5);
            require(!window.repairFailure_.isEmpty() && !window.repairHistory_.isEmpty(), "failed start keeps step and history");
            const QString failure = window.repairFailure_;
            window.updateCoreAvailability();
            require(window.repairFailure_ == failure, "diagnostic refresh preserves failure");
            commands.clear();
            window.startServiceAfterInstall_ = true;
            window.runServiceCommand({"service", "install"}, "Installing service");
            window.finishServiceCommand(5);
            require(commands == QStringList{"service install"}, "failed install never starts service");
            commands.clear();
            window.runServiceCommand({"service", "stop"}, "Stopping service");
            window.finishServiceCommand(5);
            window.requestServiceStart();
            require(commands == QStringList{"service stop"}, "failed stop blocks replacement start");
            window.core_.cancel();
        }
        {
            using namespace ConnectionRepair;
            Snapshot facts;
            require(diagnose(facts).action == Action::Restore, "missing helper requires application repair");
            facts.helperAvailable = true;
            facts.helperTrusted = false;
            require(diagnose(facts).cause == Cause::ComponentsUntrusted && diagnose(facts).action == Action::Restore, "present untrusted helper is not missing and does not demand reinstall");
            facts.helperTrusted = true;
            for (const auto state : {Service::Unknown, Service::Failed, Service::Paused, Service::Running, Service::Transitional}) {
                facts.service = state;
                require(diagnose(facts).action == Action::Restore, "uncertain state retains bounded repair entry point");
            }
            facts.service = Service::Missing;
            require(diagnose(facts).action == Action::Restore, "confirmed missing service selects install workflow");
            facts.service = Service::Stopped;
            require(diagnose(facts).action == Action::Restore, "confirmed stopped service selects start workflow");
            facts.conflict = DevelopmentCore::StartBlock::LockOccupied;
            require(diagnose(facts).action == Action::Restore, "unknown lock never selects recover");
            facts.conflict = DevelopmentCore::StartBlock::None;
            facts.ipcFailure = CoreClient::Failure::Incompatible;
            require(diagnose(facts).action == Action::Restore, "incompatible IPC selects bounded repair");
            facts.ipcFailure = CoreClient::Failure::AccessDenied;
            require(diagnose(facts).action == Action::Restore, "access failure cannot authorize service mutation");
            facts.ipcFailure = CoreClient::Failure::Transport;
            facts.interrupted = true;
            require(diagnose(facts).action == Action::Restore, "interrupted journal selects reconciliation");
            facts.interrupted = false; facts.cleanup = true;
            require(diagnose(facts).action == Action::Restore, "confirmed cleanup failure retains repair with explicit consent");
            facts.cleanup = false; facts.verifying = true;
            require(diagnose(facts).phase == Phase::Verifying, "verification is distinct from helper completion");
            facts.verifying = false; facts.ready = true;
            require(diagnose(facts).cause == Cause::Ready, "authoritative readiness succeeds");
        }
        startupPreparation();
        coreAvailabilityAssessment();
        serviceProbeSurvivesIpcFailure();
        {
            MainWindow window;
            NativeIKEv2SessionTest::Fixture fixture;
            fixture.discover();
            window.bindNativeController(&fixture.controller);
            for (const auto &state : {QString("connecting"), QString("connected"), QString("stopping"), QString("failed")}) {
                fixture.observe(fixture.sessionReply(state));
                const QString expected = state == "connecting" ? MainWindow::tr("Connecting…")
                    : state == "connected" ? MainWindow::tr("Connected")
                    : state == "stopping" ? MainWindow::tr("Disconnecting…") : MainWindow::tr("Native connection failed.");
                require(window.connectionLabel_->text().startsWith(expected), "controller outcome reaches GUI");
                const auto before = fixture.calls.size();
                window.connectButton_->click();
                window.toggleConnection();
                require(!window.connectButton_->isEnabled() && !window.core_.busy()
                    && fixture.calls.size() == before && fixture.launches == 0,
                    "native outcome prevents repeated GUI Connect and packet dispatch");
            }
            const auto calls = fixture.calls.size();
            NativeIKEv2Session::Snapshot snapshot;
            snapshot.authoritative = true;
            snapshot.state = "failed";
            snapshot.safeError = "775"; // Private hypothetical fixture, not a transport contract.
            JsonTranslator translator;
            require(translator.load(QFileInfo(QString::fromUtf8(__FILE__)).dir().filePath("../assets/translations/ru.json")), "775 Russian catalog");
            for (bool russian : {false, true}) {
                if (russian) QCoreApplication::installTranslator(&translator);
                window.showNativeSnapshot(snapshot);
                const QString expected = russian
                    ? QString::fromUtf8("Соединение завершилось с ошибкой Windows 775. Локальная причина неизвестна.")
                    : QString("Connection failed with Windows error 775. The local cause is unknown.");
                const QString text = window.nativeStatusLabel_->text();
                require(text.contains(expected), "775 explicitly localized with unknown local cause");
                for (const auto &unsupported : {QString("EAP"), QString("password"), QString("server rejection"),
                        QString::fromUtf8("парол"), QString::fromUtf8("отказ сервер")})
                    require(!text.contains(unsupported, Qt::CaseInsensitive), "775 makes no authentication diagnosis");
                if (russian) QCoreApplication::removeTranslator(&translator);
            }
            snapshot.authoritative = false;
            window.showNativeSnapshot(snapshot);
            require(!window.nativeStatusLabel_->text().contains("775")
                && window.connectionLabel_->text().startsWith("Connection state is unknown."),
                "stale 775 never becomes an authoritative outcome");
            snapshot.authoritative = true;
            snapshot.safeError = "raw diagnostic EAP password server rejection";
            window.showNativeSnapshot(snapshot);
            require(!window.nativeStatusLabel_->text().contains(snapshot.safeError)
                && window.nativeStatusLabel_->text().contains("The native operation could not be completed."),
                "unknown diagnostic uses generic fallback");
            require(fixture.calls.size() == calls && fixture.launches == 0 && window.nativeOwnerBlocked_
                && !window.connectButton_->isEnabled(), "rendering never dispatches or readmits");
        }
        for (int scenario = 0; scenario < 3; ++scenario) {
            MainWindow reviewWindow;
            require(reviewWindow.nativeUnavailableReason().contains("Core/Desktop"), "concrete approval reason");
            NativeIKEv2SessionTest::Fixture provision;
            reviewWindow.bindNativeController(&provision.controller);
            reviewWindow.nativeActions_.select("fixture", "vpn.example", "remove");
            provision.controller.setLaunchGates({true,true,true,true});
            require(reviewWindow.nativeActions_.preview(), "modal fixture preview");
            NativeIKEv2SessionTest::startProvision(provision);
            QTimer::singleShot(0, [&] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                require(dialog, "actual consent modal");
                const auto plan = NativeIKEv2SessionTest::publicPlan();
                for (const auto *key : {"authentication", "ipsec", "credentials", "trust"}) {
                    bool found = false;
                    for (auto *label : dialog->findChildren<QLabel *>())
                        if (label->text() == plan.value(key).toString()) {
                            require(label->textFormat() == Qt::PlainText, "plan plain text"); found = true;
                        }
                    require(found, "public plan field displayed");
                }
                if (scenario == 0) { dialog->reject(); return; }
                if (scenario == 1) reviewWindow.nativeActions_.select("other", "vpn.example", "remove");
                else {
                    auto reply = provision.reply(); auto changed = plan; changed.insert("trust", "changed");
                    reply.insert("operation", "previewed"); reply.insert("profile", changed); provision.observe(reply);
                }
                dialog->accept();
            });
            reviewWindow.confirmNativePreview();
            for (const auto &call : provision.calls)
                require(call.command != "remove" && call.command != "apply", "cancel or changed modal cannot mutate");
        }
        {
            MainWindow reviewWindow;
            NativeIKEv2SessionTest::Fixture provision;
            reviewWindow.bindNativeController(&provision.controller);
            reviewWindow.nativeActions_.select("fixture", "vpn.example", "remove");
            provision.controller.setLaunchGates({true,true,true,true});
            require(reviewWindow.nativeActions_.preview(), "UI adapter starts fixture preview");
            NativeIKEv2SessionTest::startProvision(provision);
            QTimer::singleShot(0, [&] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                require(dialog, "adapter opens actual confirmation");
                auto *buttons = dialog->findChild<QDialogButtonBox *>();
                for (auto *button : buttons->buttons())
                    if (buttons->buttonRole(button) == QDialogButtonBox::AcceptRole) button->click();
            });
            reviewWindow.confirmNativePreview();
            require(provision.calls.back().command == "remove", "Qt consent reaches adapter once");
        }

        {
            QTemporaryDir directory;
            require(directory.isValid(), "native creation fixture directory");
            MainWindow window;
            window.store_ = ProfileStore(directory.filePath("profiles"));
            window.profiles_.clear();
            window.validationExecutable_ = QCoreApplication::applicationFilePath();
            window.developerMode_ = true;
#ifndef Q_OS_WIN
            QTimer::singleShot(0, [&] {
                auto *add = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                require(add, "native creation Add dialog");
                require(!add->findChild<QPushButton *>("createNativeProfile"), "IKEv2 creation is Windows-only");
                add->reject();
            });
            window.addProfile();
            require(window.profiles_.isEmpty(), "non-Windows Add dialog creates no profile");
#else
            QTimer::singleShot(0, [&] {
                auto *add = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                require(add, "native creation Add dialog");
                auto *action = add->findChild<QPushButton *>("createNativeProfile");
                require(action && !action->autoDefault(), "distinct native creation action");
                QTimer::singleShot(0, [&] {
                    auto *editor = qobject_cast<ProfileEditorDialog *>(QApplication::activeModalWidget());
                    require(editor, "creation opens existing editor");
                    require(editor->findChild<QTabWidget *>()->isTabEnabled(0), "empty native draft opens visual form");
                    require(editor->findChild<QLineEdit *>("windowsProfile")->text().isEmpty()
                        && editor->findChild<QLineEdit *>("nativeServerName")->text().isEmpty(), "no lab defaults");
                    editor->reject();
                });
                action->click();
            });
            window.addProfile();
            require(window.profiles_.isEmpty() && QDir(directory.path()).entryList(QDir::Files).isEmpty(), "cancel creates no profile");
#endif
            for (int scenario = 0; scenario < 5; ++scenario) {
                const bool available = scenario != 0;
                const bool successful = scenario >= 3;
                const int before = window.profiles_.size();
                if (scenario == 2) require(QDir().mkdir(directory.filePath("profiles.json")), "index write failure fixture");
                window.validationExecutable_ = available ? QCoreApplication::applicationFilePath() : directory.filePath("missing-core");
                bool submitted = false;
                bool submitPending = false;
                bool errorShown = false;
                bool cancelling = false;
                QTimer timer;
                QObject::connect(&timer, &QTimer::timeout, [&] {
                    if (auto *message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                        require(!successful, "successful native creation has no error");
                        errorShown = true;
                        bool discarded = false;
                        for (auto *button : message->buttons()) {
                            if (message->buttonRole(button) == QMessageBox::DestructiveRole) {
                                button->click(); discarded = true; break;
                            }
                        }
                        if (!discarded) message->accept();
                    } else if (auto *editor = qobject_cast<ProfileEditorDialog *>(QApplication::activeModalWidget())) {
                        // Ticks that piled up while the editor opened may run before the
                        // queued Save click; wait until that click has actually happened.
                        if (cancelling || submitPending) return;
                        if (submitted) {
                            require(errorShown && editor->findChild<QLineEdit *>("windowsProfile")->text() == "Fixture", "failed save preserves draft");
                            cancelling = true;
                            QTimer::singleShot(0, editor, [editor] { editor->reject(); });
                        } else {
                            editor->findChild<ProfileNameEdit *>("profileName")->setText(scenario == 1 ? "fixture-reject" : "Native fixture");
                            editor->findChild<QLineEdit *>("windowsProfile")->setText("Fixture");
                            editor->findChild<QLineEdit *>("nativeServerName")->setText("vpn.invalid");
                            submitted = true;
                            submitPending = true;
                            auto *save = editor->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save);
                            QTimer::singleShot(0, save, [&submitPending, save] {
                                submitPending = false;
                                save->click();
                            });
                        }
                    }
                });
                timer.start(20);
                window.createNativeProfile();
                timer.stop();
                require(window.profiles_.size() == before + (successful ? 1 : 0), "only validated profile registered");
                require(QDir(directory.filePath("profiles")).entryList({"*.conf"}, QDir::Files).size() == window.profiles_.size(), "failed save leaves no orphan profile");
                if (scenario == 2) require(QDir().rmdir(directory.filePath("profiles.json")), "remove index failure fixture");
            }
            require(window.profiles_[0].path != window.profiles_[1].path, "duplicate display names cannot overwrite another profile");
            QFile saved(window.profiles_.first().path);
            require(saved.open(QIODevice::ReadOnly), "created native profile persisted");
            const QByteArray bytes = saved.readAll();
            saved.close();
            require(bytes.contains("WindowsProfile = Fixture") && bytes.contains("ServerName = vpn.invalid"), "native creation round trip");
            QTimer::singleShot(0, [&] {
                auto *editor = qobject_cast<ProfileEditorDialog *>(QApplication::activeModalWidget());
                require(editor && editor->findChild<QLineEdit *>("windowsProfile")->text() == "Fixture", "reopen native profile");
                editor->findChild<ProfileNameEdit *>("profileName")->setText("Renamed native fixture");
                editor->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
            });
            window.editProfile(0);
            require(window.profiles_[0].name == "Renamed native fixture", "native local rename");
            const QString removedPath = window.profiles_[0].path;
            for (const bool confirmed : {false, true}) {
                window.profileList_->setCurrentRow(0, QItemSelectionModel::ClearAndSelect);
                QTimer::singleShot(0, [&] {
                    auto *message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                    require(message && message->text().contains("Windows VPN profile"), "local deletion scope is explicit");
                    for (auto *button : message->buttons()) {
                        if (message->buttonRole(button) == (confirmed ? QMessageBox::DestructiveRole : QMessageBox::RejectRole)) {
                            button->click(); break;
                        }
                    }
                });
                window.removeProfile();
                require(QFileInfo::exists(removedPath) != confirmed, "local deletion honors confirmation");
            }
            require(window.profiles_.size() == 1 && QFileInfo::exists(window.profiles_[0].path), "other same-name profile retained");
        }
        {
            for (const bool reviewable : {false, true}) {
                for (const QString action : {"create", "remove", "unchanged", "invalid"}) {
                    auto *dialog = ProfileEditorDialog::nativeConfirmation(nullptr, "Fixture", "vpn.invalid", action, reviewable);
                    auto *buttons = dialog->findChild<QDialogButtonBox *>();
                    QPushButton *accept = nullptr;
                    for (auto *button : buttons->buttons())
                        if (buttons->buttonRole(button) == QDialogButtonBox::AcceptRole) accept = qobject_cast<QPushButton *>(button);
                    require(bool(accept) == (reviewable && (action == "create" || action == "remove")), "confirmation requires reviewed mutation");
                    if (accept) { accept->click(); require(dialog->result() == QDialog::Accepted && !accept->isEnabled(), "one local confirmation"); }
                    else { dialog->reject(); require(dialog->result() == QDialog::Rejected, "no mutation confirmation"); }
                    delete dialog;
                }
            }
        }
        {
            MainWindow window;
            QTimer::singleShot(0, [&] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                require(dialog, "Add dialog opened");
                const QList<QLineEdit *> fields{dialog->findChild<QLineEdit *>("profileUri"), dialog->findChild<QLineEdit *>("profileName")};
                require(fields.size() == 2, "URI and name fields");
                QPushButton *paste = nullptr;
                for (auto *button : dialog->findChildren<QPushButton *>()) {
                    if (button->text().startsWith("Paste")) paste = button;
                }
                require(paste, "Paste control");
                require(fields[1]->isHidden() && fields[0]->echoMode() == QLineEdit::Normal, "Name initially hidden and URI visible");
                // The native clipboard is shared with every process in the session. Snapshot the
                // user's content and restore it before any failure, because require() aborts.
                QMimeData *previous = new QMimeData;
                if (const QMimeData *current = QApplication::clipboard()->mimeData()) {
                    if (current->hasImage()) previous->setImageData(current->imageData());
                    for (const QString &format : current->formats())
                        if (format != "application/x-qt-image") previous->setData(format, current->data(format));
                }
                const auto restoreClipboard = [&] {
                    if (previous) QApplication::clipboard()->setMimeData(previous);
                    previous = nullptr;
                };
                const auto check = [&](bool condition, const char *message) {
                    if (!condition) restoreClipboard();
                    require(condition, message);
                };
                // Another process can hold the clipboard open, so the OS may reject a write.
                // Retry within a deadline and report that apart from the dialog's reaction,
                // which arrives asynchronously through QClipboard::dataChanged.
                const auto setClipboard = [&](const QString &text) {
                    QElapsedTimer timer;
                    timer.start();
                    qint64 lastWrite = -1000;
                    const bool written = waitFor([&] {
                        if (QApplication::clipboard()->text() == text) return true;
                        if (timer.elapsed() - lastWrite >= 250) {
#ifdef Q_OS_WIN
                            if (QApplication::platformName() == "windows") {
                                // Another native application would publish CF_UNICODETEXT.
                                // Avoid using Qt's OLE delayed-rendering write path as the fixture.
                                const auto owner = reinterpret_cast<HWND>(dialog->winId());
                                if (OpenClipboard(owner)) {
                                    const auto bytes = (text.size() + 1) * sizeof(char16_t);
                                    const auto buffer = GlobalAlloc(GMEM_MOVEABLE, bytes);
                                    if (buffer) {
                                        auto *data = GlobalLock(buffer);
                                        if (data) {
                                            std::memcpy(data, text.utf16(), bytes);
                                            GlobalUnlock(buffer);
                                        }
                                        if (!data || !EmptyClipboard() || !SetClipboardData(CF_UNICODETEXT, buffer))
                                            GlobalFree(buffer);
                                    }
                                    CloseClipboard();
                                }
                            } else
#endif
                                QApplication::clipboard()->setText(text);
                            lastWrite = timer.elapsed();
                        }
                        return false;
                    }, 5000);
                    check(written, "Fixture could not write the system clipboard; another process may hold it open");
                };
                setClipboard("unsupported clipboard");
                check(waitFor([&] { return !paste->isVisible() && !paste->isEnabled(); }, 5000), "Unsupported clipboard hides Paste");
                const QSize original = dialog->size();
                fields[0]->setText("typed text");
                QCoreApplication::processEvents();
                check(dialog->size() == original, "Typing retains geometry");
                setClipboard("https://example.invalid:443");
                check(waitFor([&] { return paste->isEnabled() && paste->isVisible(); }, 5000), "Supported clipboard shows Paste");
                paste->click();
                QCoreApplication::processEvents();
                check(fields[0]->text() == "https://example.invalid:443", "Paste fills the URI field");
                check(dialog->width() == original.width() && dialog->height() > original.height(), "Valid URI reveals name without width change");
                auto *purpose = dialog->findChild<QComboBox *>("httpsPurpose");
                auto *save = dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save);
                check(purpose && purpose->isVisible() && purpose->currentIndex() == 0 && !save->isEnabled(),
                    "Ambiguous HTTPS requires a choice");
                check(paste->text() == "Paste HTTPS link", "Clipboard does not guess the HTTPS purpose");
                purpose->setCurrentIndex(1);
                check(save->isEnabled(), "Subscription accepts an optional name");
                purpose->setCurrentIndex(2);
                check(!save->isEnabled(), "HTTPS proxy still requires a profile name");
                fields[0]->setText("https://alice:fixture@example.invalid:443");
                check(purpose->isHidden() && fields[1]->isVisible(), "Credentials accepted only by the proxy validator");
                fields[0]->setText("https://example.invalid/list");
                check(purpose->isHidden() && save->isEnabled(), "URL rejected by the proxy validator can be a subscription");
                for (auto *button : dialog->findChildren<QPushButton *>())
                    check(button->text() != "Add subscription…", "Common Add profile is the only import action");
                fields[0]->setText("https://alice:fixture@example.invalid:443");
                check(fields[1]->isVisible() && fields[1]->y() < fields[0]->y(), "Name appears above URI");
                fields[0]->setText("ssh://alice@example.invalid");
                QCoreApplication::processEvents();
                check(fields[1]->isVisible() && dialog->width() == original.width(), "SSH retains name and dialog width");
                check(dialog->findChildren<QLineEdit *>().size() == 4, "SSH identity and known hosts retained");
                check(dialog->findChild<QPushButton *>("browseProfileFile"), "File browse shares the add form");
                check(dialog->findChild<QPushButton *>("createProfileInEditor"), "Create editor action is available");
                check(!dialog->findChild<QPushButton *>("createNativeProfile"), "IKEv2 creation is limited to developer mode");
                QToolButton *uriHelp = nullptr;
                for (auto *button : dialog->findChildren<QToolButton *>())
                    if (button->text() == "?") uriHelp = button;
                check(uriHelp, "Add profile offers protocol help");
                uriHelp->click();
                QCoreApplication::processEvents();
                check(QToolTip::text().contains(".conf") && !QToolTip::text().contains(".ssconf"),
                    "Protocol help lists only supported configuration files");
                QToolTip::hideText();
                fields[0]->setText(QDir::homePath() + "/profile.conf");
                check(fields[1]->isHidden(), "Typed absolute path hides profile name");
                check(dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->isEnabled(), "File import does not require a name");
                fields[0]->setText("relative.conf");
                check(!dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->isEnabled(), "Relative path is not accepted");
                for (const QString &path : {QDir::homePath() + "/profile.ssconf", QDir::homePath() + "/profile.SSCONF",
                         QUrl::fromLocalFile(QDir::homePath() + "/profile.ssconf").toString()}) {
                    fields[0]->setText(path);
                    check(!dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->isEnabled()
                            && fields[0]->toolTip().contains("ssconf://"), "SSConf file is rejected with link guidance");
                }
                fields[0]->setText("ssconf://example.invalid/key");
                check(fields[1]->isVisible(), "ssconf:// link remains a supported key");
                for (const QString &path : {QUrl::fromLocalFile(QDir::homePath() + "/profile.conf").toString(), QString("~/profile.conf"), "\"" + QDir::homePath() + "/profile.conf\""}) {
                    fields[0]->setText(path);
                    check(fields[1]->isHidden() && dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->isEnabled(), "File URL, home path and quoted path accepted without name");
                }
                const QString retainedInput = fields[0]->text();
                const QString capture = qEnvironmentVariable("BIMERON_CREATION_CAPTURE");
                if (!capture.isEmpty()) {
                    QCoreApplication::processEvents();
                    check(dialog->grab().save(capture + ".add.png"), "capture actual add dialog");
                }
                QTimer::singleShot(0, [&] {
                    auto *editor = qobject_cast<ProfileEditorDialog *>(QApplication::activeModalWidget());
                    check(editor, "Create action opens profile editor");
                    auto *sources = editor->findChild<QComboBox *>("keySource");
                    check(sources && sources->isEnabled() && sources->findData("SS") < 0, "New editor has no URI source choices");
                    check(editor->findChild<QLineEdit *>("windowsProfile")->isHidden()
                        && editor->findChild<QLineEdit *>("nativeServerName")->isHidden()
                        && editor->findChild<QWidget *>("nativeProfileActions")->isHidden(), "New editor hides IKEv2 rows");
                    if (!capture.isEmpty()) {
                        QCoreApplication::processEvents();
                        check(editor->grab().save(capture + ".editor.png"), "capture actual creation editor");
                    }
                    editor->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Cancel)->click();
                });
                dialog->findChild<QPushButton *>("createProfileInEditor")->click();
                check(fields[0]->text() == retainedInput, "Cancel editor retains add-dialog input");
                restoreClipboard();
                dialog->reject();
            });
            window.addProfile();
        }

        transport();
        sshAuthentication();
        for (const QString policy : {QStringLiteral("keep"), QStringLiteral("stop"), QStringLiteral("managed")}) {
            QProcess process;
            QStringList args{"--visual-check", "--connection-quit", policy == "managed" ? QStringLiteral("stop") : policy};
            if (policy == "managed") args.append("--managed-update-exit");
            process.start(QCoreApplication::applicationFilePath(), args);
            require(process.waitForFinished(5000) && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0,
                    "isolated exit-policy fixture");
        }
        QTemporaryDir directory;
        require(directory.isValid(), "connection fixture directory");
        QLocalServer server;
        require(server.listen("bimeron-connection-" + QUuid::createUuid().toString()), "connection fixture endpoint");
        MainWindow window;
        window.core_.setEndpoint(server.serverName());
        window.validationExecutable_ = QCoreApplication::applicationFilePath();
        const QByteArray config("[Profile]\nName = Test\n[AccessKey]\nSOCKS5 = socks5://localhost:1080\n[Interface]\nMode = proxy\n");
        const auto write = [](const QString &path, const QByteArray &bytes) {
            QFile file(path);
            require(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "write connection fixture");
            require(file.write(bytes) == bytes.size(), "complete connection fixture");
        };
        for (const QString name : {QStringLiteral("A"), QStringLiteral("B")}) {
            const QString path = directory.filePath(name + ".conf");
            write(path, config);
            window.profiles_.append({ProfileStore::identity(path), name, path});
            window.profileList_->addItem(name);
        }
        window.profileList_->setCurrentRow(0);
        QSettings().setValue("app/autoConnect", true);
        QSettings().setValue("app/autoConnectProfile", window.profiles_[1].id);
        QString instance = "first";
        QString version = "0.2.0";
        QJsonObject status{{"State", "connected"}, {"Session", QJsonObject{
            {"id", "existing"}, {"active", true}, {"profile_id", window.profiles_[0].id}, {"mode", "proxy"}}}};
        int starts = 0, stops = 0, requests = 0;
        qint64 bytes = 100;
        bool holdStart = false, holdStop = false, dropped = false, invalidCursor = false, failStop = false, failStart = false;
        bool checkStartRefresh = false, checkedStartRefresh = false;
        QPointer<QLocalSocket> stopSocket;
        QJsonObject stopRequest;
        const auto respond = [&](QLocalSocket *socket, const QJsonObject &request, QJsonObject extra = {}) {
            QJsonObject reply{{"version", 1}, {"id", request.value("id")}, {"instance", instance},
                              {"status", status}, {"core", QJsonObject{{"version", version}}},
                              {"capabilities", QJsonObject{{"vpn", true}, {"proxy", true}, {"ipv6", true}}}};
            for (auto it = extra.begin(); it != extra.end(); ++it) reply.insert(it.key(), it.value());
            socket->write(QJsonDocument(reply).toJson(QJsonDocument::Compact) + '\n');
            socket->flush();
        };
        QObject::connect(&server, &QLocalServer::newConnection, &server, [&] {
            auto *socket = server.nextPendingConnection();
            QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            QObject::connect(socket, &QLocalSocket::readyRead, socket, [&, socket] {
                if (!socket->canReadLine()) return;
                const auto request = QJsonDocument::fromJson(socket->readLine()).object();
                ++requests;
                const QString command = request.value("command").toString();
                QJsonObject extra;
                if (command == "start") {
                    ++starts;
                    if (failStart) {
                        status = {{"State", "disconnected"}};
                        respond(socket, request, {{"error", "invalid_configuration"}, {"detail", "/private/OUTER_SENTINEL"},
                            {"problems", QJsonArray{QJsonObject{{"code", "private_identifier"}, {"line", 7},
                                {"message", "https://OUTER_SENTINEL@example.invalid/"}}}}});
                        return;
                    }
                    status = {{"State", "connecting"}, {"Session", QJsonObject{
                        {"id", QString::number(starts)}, {"active", true}, {"mode", "proxy"},
                        {"profile_id", ProfileStore::identity(request.value("config").toString())}}}};
                    if (holdStart) return;
                } else if (command == "stop") {
                    ++stops;
                    if (failStop) {
                        status = {{"State", "failed"}, {"LastError", "cleanup_failed_run_recover"}};
                        respond(socket, request, {{"error", "session_stop_failed"}});
                        return;
                    }
                    if (holdStop) {
                        status.insert("State", "stopping");
                        stopSocket = socket;
                        stopRequest = request;
                        return;
                    }
                    auto session = status.value("Session").toObject();
                    session.insert("active", false);
                    status = {{"State", "disconnected"}, {"Session", session}};
                } else if (command == "status" && checkStartRefresh) {
                    checkStartRefresh = false;
                    require(window.statusNeeded_, "accepted start requires fresh status");
                    const QString color = window.connectionLabel_->styleSheet();
                    window.poll();
                    require(window.connectionLabel_->text() == "Connecting…"
                            && window.connectionLabel_->styleSheet() == color,
                            "status refresh must preserve accepted start presentation");
                    require(!window.connectButton_->isEnabled(), "refresh still blocks controls");
                    checkedStartRefresh = true;
                    QTimer::singleShot(150, socket, [&, socket, request] { respond(socket, request); });
                    return;
                } else if (command == "events") {
                    extra = {{"cursor", 12}, {"dropped", dropped}};
                    if (invalidCursor) extra.insert("error", "invalid_cursor");
                } else if (command == "stats_snapshot") {
                    extra.insert("stats_snapshot", QJsonObject{{"status", status}, {"counters",
                        QJsonObject{{"bytes_up", bytes}, {"bytes_down", bytes}, {"dns_queries", 17}}}});
                } else if (command == "stats") {
                    extra.insert("stats", QJsonObject{{"bytes_up", bytes}, {"bytes_down", bytes}});
                }
                require(command != "shutdown" && command != "recover", "ordinary controls must not shutdown or recover");
                respond(socket, request, extra);
            });
        });
        const auto synchronized = [&] { return window.helloReady_ && !window.statusNeeded_ && !window.core_.busy(); };
        const auto request = [&](const QString &command) {
            require(!window.core_.busy(), "fixture request serialization");
            require(window.core_.request(command), "fixture request accepted");
            require(waitFor([&] { return !window.core_.busy(); }), "fixture response");
        };
        window.poll();
        require(waitFor(synchronized), "initial hello and status");
        require(window.state_ == "connected" && window.activeProfileId_ == window.profiles_[0].id,
                "startup must adopt authoritative session");
        require(starts == 0 && window.autoConnectAttempted_, "startup adoption must not start again");
        require(window.activeProxyMode(), "runtime session mode must be authoritative");
        require(window.connectButton_->isEnabled(), "active profile must allow disconnect");

        holdStop = true;
        window.profileList_->setCurrentRow(1);
        window.toggleConnection();
        window.toggleConnection();
        require(waitFor([&] { return stops == 1; }), "switch must send one stop");
        require(starts == 0 && window.operation_ == "stop", "switch must wait for cleanup");
        int heartbeats = 0;
        QTimer heartbeat;
        heartbeat.setInterval(5);
        QObject::connect(&heartbeat, &QTimer::timeout, &heartbeat, [&] { ++heartbeats; });
        heartbeat.start();
        QElapsedTimer delay;
        delay.start();
        require(waitFor([&] { return delay.elapsed() > 70; }), "delayed stop UI interval");
        require(heartbeats > 3 && starts == 0, "pending stop must leave UI responsive without starting");
        auto session = status.value("Session").toObject();
        session.insert("active", false);
        status = {{"State", "disconnected"}, {"Session", session}};
        checkStartRefresh = true;
        respond(stopSocket, stopRequest);
        require(waitFor([&] { return starts == 1 && window.operation_.isEmpty() && !window.statusNeeded_ && !window.core_.busy(); }),
                "successful cleanup must start target exactly once");
        require(window.state_ == "connecting" && window.activeProfileId_ == window.profiles_[1].id,
                "start acceptance is connecting, not connected");
        require(checkedStartRefresh, "delayed post-start refresh was exercised");

        status.insert("State", "connected");
        request("status");
        const int requestBaseline = requests;
        QTimer polling;
        polling.setInterval(10);
        QObject::connect(&polling, &QTimer::timeout, &polling, [&] { window.poll(); });
        polling.start();
        delay.restart();
        require(waitFor([&] { return delay.elapsed() > 1100; }), "polling observation interval");
        polling.stop();
        require(waitFor([&] { return !window.core_.busy(); }), "polling drain");
        require(requests - requestBaseline <= 8, "frequent ticks must coalesce background work without a request storm");
        request("stats");
        require(window.statsClock_.isValid(), "stats must establish monotonic baseline");
        request("stats_snapshot");
        require(window.sessionStatsLabel_->text().contains("17") && window.sessionStatsLabel_->text().contains("Unavailable"),
                "snapshot must preserve available and missing counters independently");
        require(window.trayTraffic_.contains("↑"), "closed statistics dialog must still update tray traffic");
        const auto originalSession = status.value("Session").toObject();
        auto proxySession = originalSession;
        proxySession.insert("mode", "proxy");
        status.insert("Session", proxySession);
        request("stats_snapshot");
        require(window.sessionStatsLabel_->text().contains("Routes: proxy")
                && window.sessionStatsLabel_->text().contains("direct")
                && window.sessionStatsLabel_->text().contains("blocked"), "proxy route labels survive migration");
        const auto originalAttempt = status.value("Attempt");
        status.insert("Attempt", originalAttempt.toInt() + 1);
        request("stats_snapshot");
        require(!window.trayTraffic_.contains("/s"), "a new attempt must start a fresh speed baseline");
        auto nativeStatsSession = originalSession;
        nativeStatsSession.insert("backend", "ikev2");
        nativeStatsSession.insert("stats_unavailable", true);
        status.insert("Session", nativeStatsSession);
        request("stats_snapshot");
        require(!window.statsClock_.isValid() && window.sessionStatsLabel_->text() == "Unavailable"
                && window.trayTraffic_ == "Traffic: —", "native backend must clear previous counters and tray");
        status.insert("Session", originalSession);
        status.insert("Attempt", originalAttempt);
        request("stats");
        bytes = 10;
        request("stats");
        require(!window.trafficLabel_->text().contains("/s"), "counter decrease must reset rate");
        auto changed = status.value("Session").toObject();
        changed.insert("id", "replacement");
        status.insert("Session", changed);
        request("stats");
        require(!window.trafficLabel_->text().contains("/s"), "session change in stats must reset rate");
        dropped = true;
        request("events");
        require(window.statusNeeded_, "dropped history must request authoritative status");
        require(waitFor(synchronized), "dropped history resync");
        dropped = false;
        invalidCursor = true;
        request("events");
        require(window.eventCursor_ == 0 && window.statusNeeded_, "invalid cursor must reset and resync");
        require(waitFor(synchronized), "cursor resync");
        invalidCursor = false;

        // Restart can be observed in stats, not only events.
        window.pendingStartPath_ = window.profiles_[0].path;
        const quint64 generation = window.connectionGeneration_;
        instance = "second";
        request("stats");
        require(window.pendingStartPath_.isEmpty() && window.connectionGeneration_ > generation, "instance change cancels old intentions");
        require(waitFor(synchronized), "restart handshake");
        require(starts == 1, "restart must not restore a profile automatically");

        // Accepted start with a lost reply must be adopted, never retried.
        holdStop = false;
        window.toggleConnection();
        require(waitFor([&] { return window.cleanDisconnected() && window.operation_.isEmpty() && !window.core_.busy(); }), "ordinary stop");
        holdStart = true;
        window.operation_ = "start";
        require(window.core_.request("start", {{"config", window.profiles_[0].path}}, 30), "ambiguous start request");
        require(waitFor([&] { return starts == 2 && !window.helloReady_; }), "ambiguous start timeout");
        require(window.connectionLabel_->text() == "Core did not respond in time", "lost start reply reports the timeout");
        window.retryAt_ = 0;
        window.poll();
        require(waitFor(synchronized), "ambiguous start status reconciliation");
        require(starts == 2 && window.state_ == "connecting", "accepted timed-out start must not be repeated");
        holdStart = false;

        // A stop timeout must discard switching, including after later cleanup.
        window.profileList_->setCurrentRow(1);
        window.pendingStartPath_ = window.profiles_[1].path;
        window.operation_ = "stop";
        holdStop = true;
        require(window.core_.request("stop", {}, 30), "stop timeout request");
        require(waitFor([&] { return !window.helloReady_; }), "stop timeout");
        require(window.pendingStartPath_.isEmpty(), "stop timeout must cancel target");
        status = {{"State", "disconnected"}};
        window.retryAt_ = 0;
        window.poll();
        require(waitFor(synchronized) && starts == 2, "later cleanup must not resurrect canceled start");

        // Cleanup failure cancels switching and never starts/recover automatically.
        bool cleanupDialog = false;
        QTimer dialogCloser;
        dialogCloser.setInterval(10);
        QObject::connect(&dialogCloser, &QTimer::timeout, &dialogCloser, [&] {
            if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                cleanupDialog = true;
                box->accept();
            }
        });
        dialogCloser.start();
        failStop = true;
        window.pendingStartPath_ = window.profiles_[1].path;
        window.operation_ = "stop";
        request("stop");
        require(cleanupDialog && window.pendingStartPath_.isEmpty() && window.cleanupBlocked_ && starts == 2,
                "failed stop must report cleanup and cancel switching");
        dialogCloser.stop();
        failStop = false;
        require(waitFor(synchronized), "failed stop status resync");
        // Cleanup failure remains visible even when the GUI did not initiate it.
        window.developerMode_ = true; // Isolated helper fixture is not a protected package.
        status = {{"State", "failed"}, {"LastError", "cleanup_failed_run_recover"}};
        request("status");
        window.toggleConnection();
        require(window.cleanupBlocked_ && window.operation_.isEmpty() && starts == 2,
                "cleanup failure must block a new session");
        require(window.connectionLabel_->text() == "Could not prepare connection"
                && window.recoveryAction_ == MainWindow::RecoveryAction::Restore,
                "cleanup failure offers recovery instead of disconnected state");
        status = {{"State", "connected"}, {"Session", QJsonObject{{"id", "native"}, {"active", true}, {"backend", "ikev2"}}}};
        request("status");
        require(!window.connectButton_->isEnabled(), "native IKEv2 must not expose packet control");

        // Independent idle fixture for asynchronous validation and startup policies.
        status = {{"State", "disconnected"}};
        window.cleanupBlocked_ = false;
        request("status");
        window.profileList_->setCurrentRow(0);
        write(window.profiles_[0].path, config + "# fixture-reject\n");
        window.toggleConnection();
        require(waitFor([&] { return window.operation_.isEmpty(); }), "rejected validation must complete");
        require(starts == 2, "rejected profile must not reach start");
        write(window.profiles_[0].path, config + "# fixture-delay\n");
        window.toggleConnection();
        require(window.operation_ == "validate", "validation must be asynchronous");
        window.toggleConnection();
        const int heartbeatBefore = heartbeats;
        write(window.profiles_[0].path, config);
        require(waitFor([&] { return window.operation_.isEmpty(); }), "changed profile validation must complete");
        require(starts == 2 && heartbeats > heartbeatBefore, "changed profile must cancel start without blocking UI");
        write(window.profiles_[0].path, config + "# fixture-delay\n");
        window.toggleConnection();
        window.invalidateConnection();
        write(window.profiles_[0].path, config);
        window.poll();
        require(waitFor(synchronized), "backend invalidation must resynchronize");
        require(starts == 2 && !window.validationProcess_, "stale CLI must not start after invalidation");
        // Core failures invalidate from event callbacks; the discarded CLI must
        // be deleted only after its exit is reported, never while still running.
        write(window.profiles_[0].path, config + "# fixture-delay\n");
        window.toggleConnection();
        const QPointer<QProcess> discarded = window.validationProcess_;
        require(discarded, "delayed validation must be running before callback invalidation");
        static QtMessageHandler previousHandler = nullptr;
        static int destroyedRunning = 0;
        destroyedRunning = 0;
        previousHandler = qInstallMessageHandler([](QtMsgType type, const QMessageLogContext &context, const QString &message) {
            if (message.startsWith("QProcess: Destroyed while process")) ++destroyedRunning;
            if (previousHandler) previousHandler(type, context, message);
        });
        QTimer::singleShot(0, &window, [&window] { window.invalidateConnection(); });
        const bool reaped = waitFor([&] { return !discarded; });
        qInstallMessageHandler(previousHandler);
        require(reaped && destroyedRunning == 0, "callback invalidation must reap the discarded CLI before deleting it");
        write(window.profiles_[0].path, config);
        window.poll();
        require(waitFor(synchronized) && starts == 2 && !window.validationProcess_, "callback invalidation must resynchronize");

        QSettings().setValue("app/autoConnectProfile", "removed-profile");
        window.autoConnectAttempted_ = false;
        request("status");
        require(starts == 2 && window.autoConnectAttempted_, "missing startup profile must not choose a replacement");
        QSettings().setValue("app/autoConnectProfile", window.profiles_[1].id);
        window.autoConnectAttempted_ = false;
        request("status");
        require(waitFor([&] { return starts == 3 && window.operation_.isEmpty() && !window.statusNeeded_ && !window.core_.busy(); }),
                "opt-in auto-connect must start once after synchronized idle status");
        request("hello");
        require(waitFor(synchronized) && starts == 3, "repeated handshake must not auto-connect again");

        status = {{"State", "disconnected"}};
        version = "0.3.0";
        instance = "updated";
        window.coreUpdateAwaitingResult_ = true;
        window.expectedCoreVersionAfterUpdate_ = version;
        window.reconnectProfileAfterUpdate_ = window.profiles_[0].id;
        window.invalidateConnection();
        window.poll();
        require(waitFor([&] { return starts == 4 && window.operation_.isEmpty() && !window.statusNeeded_ && !window.core_.busy(); }),
                "verified update must restore prior profile once");
        require(!window.coreUpdateAwaitingResult_, "update verification must finish");
        status = {{"State", "disconnected"}};
        window.coreUpdateAwaitingResult_ = true;
        window.expectedCoreVersionAfterUpdate_ = "9.9.9";
        window.reconnectProfileAfterUpdate_ = window.profiles_[0].id;
        window.invalidateConnection();
        window.poll();
        require(waitFor(synchronized) && starts == 4, "mismatched update must not reconnect");

        write(window.profiles_[0].path, "[Profile]\nName = Unsupported\n[AccessKey]\nType = future\n");
        window.coreUpdateAwaitingResult_ = true;
        window.expectedCoreVersionAfterUpdate_ = version;
        window.reconnectProfileAfterUpdate_ = window.profiles_[0].id;
        window.invalidateConnection();
        window.poll();
        require(waitFor(synchronized) && starts == 4 && window.reconnectResultProfileId_.isEmpty(),
                "unconnectable update target must finish with cancellation, not hang reconnecting");

        const QByteArray wrapped("[Profile]\nName = Wrapped\n[AccessKey]\nType = shadowsocks\nServer = example.invalid\nPort = 443\nMethod = aes-256-gcm\nPassword = INNER_SENTINEL\n[ShadowTLS]\nServerName = outer.invalid\nPassword = OUTER_SENTINEL\n");
        write(window.profiles_[0].path, wrapped);
        window.profileList_->setCurrentRow(0);
        failStart = true;
        bool rejectionShown = false;
        QTimer dismiss;
        QObject::connect(&dismiss, &QTimer::timeout, [&] {
            if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                rejectionShown = box->text().contains("configuration is invalid") && box->detailedText().contains("invalid_configuration")
                    && box->detailedText().contains("line 7")
                    && !(box->text() + box->detailedText()).contains("OUTER_SENTINEL")
                    && !(box->text() + box->detailedText()).contains("private_identifier");
                box->accept();
            }
        });
        dismiss.start(10);
        window.toggleConnection();
        require(waitFor([&] { return rejectionShown && window.operation_.isEmpty(); }), "service rejection after CLI acceptance is displayed");
        dismiss.stop();
        QFile retainedProfile(window.profiles_[0].path);
        require(retainedProfile.open(QIODevice::ReadOnly) && retainedProfile.readAll() == wrapped, "service rejection preserves profile bytes");
        const QString output = window.log_->toPlainText() + window.diagnostics_.report;
        require(!output.contains("OUTER_SENTINEL") && !output.contains("private_identifier"), "service rejection keeps supplied detail private");

        // The selection checks below need row 0 to stay an unsupported packet profile.
        write(window.profiles_[0].path, "[Profile]\nName = Unsupported\n[AccessKey]\nType = future\n");
        const int nativeStarts = starts;
        // Native profiles remain displayable but can never use packet lifecycle paths.
        const QString nativePath = directory.filePath("native.conf");
        write(nativePath, "[Profile]\nName = Native\n[IKEv2]\nWindowsProfile = Fixture\nServerName = vpn.invalid\n[Interface]\nMode = vpn\n");
        const Profile native{ProfileStore::identity(nativePath), "Native", nativePath};
        window.profiles_.append(native);
        window.store_ = ProfileStore(directory.filePath("profiles"));
        require(window.store_.save(window.profiles_), "save isolated native selector fixture");
        window.refreshProfiles();
        const int nativeRow = window.profiles_.size() - 1;
        require(window.profileInfo(nativeRow).backend == ProfileConnectionInfo::Backend::NativeIKEv2,
                "native backend discriminator");
        require(window.autoConnectProfile_->findData(native.id) < 0, "native excluded from startup selector");
        require(!window.profileList_->item(nativeRow)->data(Qt::UserRole + 1).toBool(),
                "native unavailable label is not replaced by unknown protocol");
        window.profileList_->setCurrentRow(nativeRow);
        window.updateConnectionButton();
        require(!window.connectButton_->isEnabled() && window.nativeStatusLabel_->text().contains("approved Core/Desktop artifact pair and fresh admission"),
                "native action disabled with unavailable explanation");
        const auto settingsKeys = QSettings().allKeys();
        const auto startupProfile = QSettings().value("app/autoConnectProfile");
        window.toggleConnection();
        require(!window.startProfile(nativeRow) && window.operation_.isEmpty(), "native never starts packet validation");
        require(QSettings().allKeys() == settingsKeys && QSettings().value("app/autoConnectProfile") == startupProfile,
                "blocked native route does not mutate settings");
        require(waitFor(synchronized), "native dispatch fixture synchronized");
        window.startReadyPath_ = nativePath;
        window.operation_ = "start";
        window.poll();
        require(window.operation_.isEmpty() && starts == nativeStarts, "stale dispatch cannot send native daemon start");
        QSettings().setValue("app/autoConnectProfile", native.id);
        QSettings().setValue("app/autoConnect", true);
        window.autoConnectAttempted_ = false;
        window.completeSynchronization();
        require(window.autoConnectAttempted_ && starts == nativeStarts && window.operation_.isEmpty(), "stale native autostart is ignored");
        window.coreUpdateAwaitingResult_ = true;
        window.expectedCoreVersionAfterUpdate_ = version;
        window.reconnectProfileAfterUpdate_ = native.id;
        window.completeSynchronization();
        require(!window.coreUpdateAwaitingResult_ && window.reconnectResultProfileId_.isEmpty() && starts == nativeStarts,
                "native never restored by packet updater");
        // Selection must not strand the authoritative packet session. Neither an
        // unsupported packet profile nor native selection is a switch target.
        holdStop = false;
        for (const int selectedRow : {0, nativeRow}) {
            for (const QString activeState : {QStringLiteral("connected"), QStringLiteral("connecting"), QStringLiteral("reconnecting")}) {
                status = {{"State", activeState}, {"Session", QJsonObject{
                    {"id", "packet-selection"}, {"active", true}, {"profile_id", window.profiles_[1].id}, {"mode", "proxy"}}}};
                request("status");
                window.profileList_->setCurrentRow(selectedRow);
                window.updateConnectionButton();
                require(window.connectButton_->isEnabled() && window.connectButton_->text() == "Disconnect",
                        "unavailable selection must allow authoritative packet disconnect");
                const int previousStops = stops;
                window.connectButton_->click();
                require(!window.connectButton_->isEnabled(), "pending packet stop disables duplicate action");
                window.toggleConnection();
                require(waitFor([&] { return stops == previousStops + 1 && synchronized() && window.operation_.isEmpty(); }),
                        "unavailable selection sends exactly one packet stop");
                require(starts == nativeStarts && window.pendingStartPath_.isEmpty() && !window.nativeSession_,
                        "disconnect never starts native or switches backend");
            }
        }
        for (const QString blockedState : {QStringLiteral("stopping"), QStringLiteral("unknown")}) {
            status = {{"State", blockedState}, {"Session", QJsonObject{{"id", "packet-selection"}, {"active", true}}}};
            request("status");
            const int previousStops = stops;
            require(!window.connectButton_->isEnabled(), "ambiguous or stopping state disables disconnect");
            window.toggleConnection();
            require(stops == previousStops && window.operation_.isEmpty(), "blocked state cannot duplicate stop");
        }
        status = {{"State", "disconnected"}};
        window.retryAt_ = 0;
        window.poll();
        require(waitFor(synchronized), "unknown state resynchronizes before polling test");

        // Prove the update guard independently, before the permanent native block.
        require(!window.nativeOwnerBlocked_ && synchronized(), "polling fixture has no native owner block");
        window.nextStatus_ = 0;
        const int liveBefore = requests;
        window.poll();
        require(waitFor([&] { return requests > liveBefore && synchronized(); }), "regular polling is live before update");
        window.nextStatus_ = 0;
        const int suspendedBefore = requests;
        window.coreUpdateCommand_ = true;
        window.poll();
        require(requests == suspendedBefore && !window.core_.busy(), "service update alone suspends polling");
        window.coreUpdateCommand_ = false;
        window.poll();
        require(waitFor([&] { return requests > suspendedBefore && synchronized(); }), "regular polling resumes after update");

        const int beforeUpdateRefresh = requests;
        window.refreshCoreAfterUpdate();
        require(waitFor([&] { return requests > beforeUpdateRefresh && synchronized(); }),
                "unbound update refresh still synchronizes the packet backend");
        if (!window.developmentStatus_) window.developmentPage()->setParent(&window);
        const quint64 beforeDevelopmentChange = window.connectionGeneration_;
        window.development_->select("relative-invalid-core");
        require(window.connectionGeneration_ > beforeDevelopmentChange
                && window.connectionLabel_->text() == "Could not prepare connection"
                && window.developmentStatus_->text() == window.development_->status()
                && !window.development_->busy() && window.development_->failed(),
                "unbound Development failure still resets packet state and updates controls");
        // Return to the system backend so the failed selection does not mask IPC diagnostics.
        window.development_->select({});
        require(!window.development_->busy() && !window.development_->failed(), "Development failure clears on system backend");
        window.core_.setEndpoint(server.serverName());

        window.repairSnapshotTest_ = [](ConnectionRepair::Snapshot &snapshot) {
            snapshot.helperAvailable = true;
            snapshot.helperTrusted = true;
        };
        window.connectionFailure("hello", CoreClient::Failure::AccessDenied, "Access to Core was denied");
        require(window.coreManagementTitle_->text() == "Cannot inspect the service with current permissions", "access denial must be distinct");
        window.connectionFailure("hello", CoreClient::Failure::Incompatible, "incompatible");
        require(window.coreManagementTitle_->text() == "Application and service versions differ", "incompatible IPC must be distinct");
        require(!window.nativeController_, "ordinary packet window never constructs a native controller");
        auto nativeFixture = std::make_unique<NativeIKEv2SessionTest::Fixture>();
        nativeFixture->discover();
        nativeFixture->observe(nativeFixture->sessionReply("connected", true));
        bool queuedRefreshDelivered = false, queuedDevelopmentDelivered = false;
        const auto queueLegacyCallbacks = [&] {
            queuedRefreshDelivered = queuedDevelopmentDelivered = false;
            QTimer::singleShot(0, &window, [&] {
                window.refreshCoreAfterUpdate();
                queuedRefreshDelivered = true;
            });
            QTimer::singleShot(0, &window, [&] {
                emit window.development_->changed();
                queuedDevelopmentDelivered = true;
            });
        };
        const auto checkLegacyCallbacks = [&] {
            const QString presentation = window.connectionLabel_->text();
            const quint64 generation = window.connectionGeneration_;
            const int previousRequests = requests;
            const auto previousCalls = nativeFixture ? nativeFixture->calls.size() : 0;
            if (!window.trayMenu_) window.trayMenu_ = new QMenu(&window);
            window.rebuildTrayMenu();
            const QString trayStatus = window.trayStatusAction_->text();
            window.developmentStatus_->setText("stale development status");
            require(waitFor([&] { return queuedRefreshDelivered && queuedDevelopmentDelivered; }),
                    "queued legacy callbacks delivered after native authority transition");
            require(window.nativeOwnerBlocked_ && window.connectionLabel_->text() == presentation
                    && window.nativeStatusLabel_->text() == presentation
                    && window.trayStatusAction_->text() == trayStatus
                    && window.connectionGeneration_ == generation,
                    "queued legacy callbacks preserve native presentation tray and authority");
            require(!window.core_.busy() && requests == previousRequests
                    && (!nativeFixture || nativeFixture->calls.size() == previousCalls),
                    "queued legacy callbacks send no daemon hello or native activation");
            require(window.developmentStatus_->text() == window.development_->status()
                    && window.developmentStopOrphan_->isHidden() == !window.development_->orphanAvailable(),
                    "native authority preserves Development status and cleanup controls");
        };
        queueLegacyCallbacks();
        window.bindNativeController(&nativeFixture->controller);
        checkLegacyCallbacks();
        require(window.nativeOwnerBlocked_ && !window.nativeSession_
                && window.nativeStatusLabel_->text().contains("Active"),
                "initial real controller snapshot binds independently of daemon flag");
        nativeFixture->observe(nativeFixture->sessionReply("stopping", true));
        require(window.nativeStatusLabel_->text().contains("Inactive"), "changed signal propagates stopping snapshot");
        auto retained = nativeFixture->sessionReply("stopping", true);
        auto ns = retained["status"].toObject();
        auto protection = ns["native"].toObject();
        protection["wfp"] = "retained"; protection["dns"] = "modified";
        ns["native"] = protection; retained["status"] = ns;
        nativeFixture->observe(retained);
        require(window.nativeStatusLabel_->text().contains("Retained")
                && window.nativeStatusLabel_->text().contains("Modified"), "retained signal reaches native UI");
        JsonTranslator applicationTranslator;
        require(applicationTranslator.load(QFileInfo(QString::fromUtf8(__FILE__)).dir().filePath("../assets/translations/ru.json")),
                "load actual Russian translator");
        QCoreApplication::installTranslator(&applicationTranslator);
        nativeFixture->observe(retained);
        require(!window.nativeStatusLabel_->text().contains("WFP: Retained"), "controller signal uses Russian translation");
        QCoreApplication::removeTranslator(&applicationTranslator);
        nativeFixture->observe(retained);
        const QString retainedText = window.nativeStatusLabel_->text();
        window.handleStatus({{"State", "disconnected"}});
        window.refreshProfiles();
        window.trayMenu_ = new QMenu(&window);
        window.rebuildTrayMenu();
        require(window.nativeStatusLabel_->text() == retainedText
                && window.connectionLabel_->text() == retainedText
                && window.trayStatusAction_->text().contains(retainedText),
                "packet replies profile refresh and tray rebuild preserve native uncertainty");
        const auto nativeCalls = nativeFixture->calls.size();
        QCloseEvent close;
        window.closeEvent(&close);
        window.trayMenu_->actions().last()->trigger();
        require(!window.quitRequested_ && nativeFixture->calls.size() == nativeCalls,
                "close and tray quit never stop or close native owner");
        queueLegacyCallbacks();
        nativeFixture.reset();
        checkLegacyCallbacks();
        require(!window.nativeController_ && window.nativeOwnerBlocked_
                && window.nativeStatusLabel_->text().contains("Unknown"),
                "controller destruction leaves guarded sticky unknown");
        require(!window.runServiceCommand({"service", "update"}, "fixture") && !window.coreUpdatePrerequisite(),
                "native unknown ownership blocks service mutation");
        const int nativeRequests = requests;
        QSettings().setValue("app/autoConnect", true);
        QSettings().setValue("app/autoConnectProfile", window.profiles_.first().id);
        window.autoConnectAttempted_ = false;
        window.completeSynchronization();
        window.restartApplication();
        require(!window.quitRequested_ && !window.canActivateProfile(0), "settings and restart cannot bypass native block");
        window.poll();
        window.toggleConnection();
        require(requests == nativeRequests && starts == nativeStarts && !window.connectButton_->isEnabled(),
                "native ownership blocks polling and packet activation");

        window.core_.cancel();
        QSettings().clear();
    }
};
