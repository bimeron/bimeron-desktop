#include "ProfileEditorDialog.h"
#include <QPushButton>
#include <QCryptographicHash>
#include "InstallerCore.h"
#include "MainWindow.h"
#include "RepairBootstrap.h"
#ifdef BIMERON_MSI_HANDOFF_LAB_EXECUTION
#include "../packaging/windows/msi-handoff-lab-ack.h"
#include <QTimer>
#endif
#include <cstring>
#include "WindowsTheme.h"

#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QIcon>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProxyStyle>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLibraryInfo>
#include <QLocale>
#include <QLockFile>
#include <QSettings>
#include <QStandardPaths>
#include <QStyleOptionViewItem>
#include <QSystemTrayIcon>
#include <QThread>
#include <QTranslator>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

class AppStyle final : public QProxyStyle {
public:
    using QProxyStyle::QProxyStyle;
    void drawPrimitive(PrimitiveElement element, const QStyleOption *option,
                       QPainter *painter, const QWidget *widget = nullptr) const override {
        if (element != PE_FrameFocusRect)
            QProxyStyle::drawPrimitive(element, option, painter, widget);
    }
    void drawControl(ControlElement element, const QStyleOption *option,
                     QPainter *painter, const QWidget *widget = nullptr) const override {
        if (element == CE_ItemViewItem) {
            if (const auto *item = qstyleoption_cast<const QStyleOptionViewItem *>(option)) {
                QStyleOptionViewItem clean(*item);
                clean.state &= ~State_HasFocus;
                QProxyStyle::drawControl(element, &clean, painter, widget);
                return;
            }
        }
        QProxyStyle::drawControl(element, option, painter, widget);
    }
    QRect subElementRect(SubElement element, const QStyleOption *option,
                         const QWidget *widget = nullptr) const override {
        QRect rect = QProxyStyle::subElementRect(element, option, widget);
        if (element != SE_ItemViewItemText || !widget)
            return rect;
        for (const QObject *owner = widget; owner; owner = owner->parent()) {
            if (qobject_cast<const QComboBox *>(owner)) {
                rect.adjust(10, 0, -10, 0);
                break;
            }
        }
        return rect;
    }
};

class JsonTranslator final : public QTranslator {
public:
    bool load(const QString &path) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return false;
        const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
        for (auto it = json.begin(); it != json.end(); ++it)
            translations_.insert(it.key(), it.value().toString());
        return !translations_.isEmpty();
    }

    // A disambiguated entry is stored as "<disambiguation>|<source>"; it lets a short
    // word such as "On" have a different translation in one place.
    QString translate(const char *, const char *sourceText, const char *disambiguation, int) const override {
        if (disambiguation && *disambiguation) {
            const QString key = QString::fromUtf8(disambiguation) + QLatin1Char('|') + QString::fromUtf8(sourceText);
            if (translations_.contains(key)) return translations_.value(key);
        }
        return translations_.value(QString::fromUtf8(sourceText));
    }

    bool isEmpty() const override { return translations_.isEmpty(); }

private:
    QHash<QString, QString> translations_;
};

int main(int argc, char *argv[]) {
    if (argc == 2 && std::strcmp(argv[1], "--installer-update-core") == 0) {
        QCoreApplication app(argc, argv);
        return InstallerCore::update();
    }
    if (argc > 1 && std::strcmp(argv[1], "repair-session") == 0)
        return RepairBootstrap::run(argc, argv);
    QApplication app(argc, argv);
#ifdef Q_OS_WIN
    if (app.arguments().contains(QStringLiteral("--development"))) {
        HANDLE token = nullptr;
        TOKEN_ELEVATION elevation{};
        DWORD size = 0;
        const bool elevated = OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)
            && GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size)
            && elevation.TokenIsElevated;
        if (token) CloseHandle(token);
        if (!elevated) return 1;
    }
#endif
    app.setStyle(new AppStyle(app.style()));
    QCoreApplication::setOrganizationName(QStringLiteral("Bimeron"));
    QCoreApplication::setApplicationName(QStringLiteral("Bimeron Desktop"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Bimeron"));
    const bool dnsPreviewDark = app.arguments().contains("--visual-check")
        && (app.arguments().contains("--dns-preview") || app.arguments().contains("--dns-preview-profile"))
        && app.arguments().contains("--dns-preview-dark");
    applyThemePalette(app, dnsPreviewDark ? QStringLiteral("dark") : QString());
    QCoreApplication::setApplicationVersion(QStringLiteral(BIMERON_GUI_VERSION));
    const QString configuredLanguage = QSettings().value("app/language").toString();
    const QString language = configuredLanguage.isEmpty()
        ? (QLocale::system().language() == QLocale(QStringLiteral("ru")).language() ? QStringLiteral("ru") : QStringLiteral("en"))
        : configuredLanguage;
    QTranslator qtTranslator;
    if (language == "ru") {
        const QString translationsPath = QLibraryInfo::path(QLibraryInfo::TranslationsPath);
        if (qtTranslator.load(QStringLiteral("qt_ru"), translationsPath)
            || qtTranslator.load(QStringLiteral("qtbase_ru"), translationsPath))
            app.installTranslator(&qtTranslator);
    }
    JsonTranslator localeTranslator;
    if (language == "ru" && localeTranslator.load(QStringLiteral(":/translations/ru.json")))
        app.installTranslator(&localeTranslator);
#ifdef Q_OS_LINUX
    QApplication::setDesktopFileName(QStringLiteral("bimeron"));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/tray/png/light-disconnected-64.png")));
#else
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/bimeron.ico")));
#endif
    QApplication::setQuitOnLastWindowClosed(false);
    const bool restarting = app.arguments().contains(QStringLiteral("--restart"));
#ifdef Q_OS_LINUX
    const bool autostarting = app.arguments().contains(QStringLiteral("--autostart"));
#else
    const bool autostarting = false;
#endif
    const bool visualCheck = app.arguments().contains(QStringLiteral("--visual-check"));
    QString instanceName = visualCheck ? QStringLiteral("BimeronDesktopGuiVisualCheck") : QStringLiteral("BimeronDesktopGui");
    QString lockName = visualCheck ? QStringLiteral("bimeron-desktop-visual-check") : QStringLiteral("bimeron-desktop");
    const QString previewRoot = visualCheck ? qEnvironmentVariable("BIMERON_VISUAL_CHECK_PROFILE_ROOT") : QString();
    if (!previewRoot.isEmpty()) {
        const QString id = QString::fromLatin1(QCryptographicHash::hash(previewRoot.toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
        instanceName += id;
        lockName += '-' + id;
    }
    QLockFile instanceLock(QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation)).filePath(lockName + ".lock"));
    instanceLock.setStaleLockTime(0);
    if (!instanceLock.tryLock()) {
        if (restarting) {
            for (int attempt = 0; attempt < 100 && !instanceLock.tryLock(); ++attempt)
                QThread::msleep(50);
            if (!instanceLock.isLocked()) return 0;
        } else {
        for (int attempt = 0; attempt < 10; ++attempt) {
            QLocalSocket socket;
            socket.connectToServer(instanceName);
            if (socket.waitForConnected(200)) {
                socket.write(autostarting ? "autostart\n" : "show\n");
                socket.waitForBytesWritten(200);
                return 0;
            }
            QThread::msleep(100);
        }
        return 0;
        }
    }
    QLocalServer::removeServer(instanceName);
    QLocalServer instanceServer;
    if (!instanceServer.listen(instanceName))
        return 0;
    if (visualCheck && app.arguments().contains(QStringLiteral("--dns-preview"))) {
        ProfileEditorDialog editor({}, QJsonObject{{"vpn", true}, {"doh", true}}, nullptr, {}, {}, {}, true);
        editor.findChild<QPushButton *>("configureDoh")->click();
        return 0;
    }
    MainWindow window;
    QObject::connect(&instanceServer, &QLocalServer::newConnection, &window, [&] {
        while (auto *socket = instanceServer.nextPendingConnection()) {
            QObject::connect(socket, &QLocalSocket::readyRead, &window, [&window, socket] {
                if (socket->readAll().startsWith("show"))
                    window.showWindow();
                socket->deleteLater();
            });
        }
    });
#ifdef BIMERON_MSI_HANDOFF_LAB_EXECUTION
    const auto arguments = app.arguments();
    if (arguments.size() == 4 && arguments[1] == "--restart"
        && (arguments[2] == "--msi-handoff-lab-window" || arguments[2] == "--msi-handoff-lab-tray")) {
        const bool tray = arguments[2] == "--msi-handoff-lab-tray";
        if (tray && !QSystemTrayIcon::isSystemTrayAvailable()) return 1;
        if (!tray) window.show();
        QTimer::singleShot(0, &window, [&app, &window, tray, acknowledgement = arguments[3]] {
            if (window.isVisible() == tray || MsiHandoff::signalLabReady(acknowledgement))
                app.exit(1);
        });
        return app.exec();
    }
#endif
    if (!autostarting || !QSystemTrayIcon::isSystemTrayAvailable()) window.show();
    return app.exec();
}

