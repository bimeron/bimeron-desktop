#include <QRandomGenerator>
#include <algorithm>
#include <filesystem>
#include "XraySubscription.h"
#include "ProfileFlag.h"
#include <QCryptographicHash>
#include "DiagnosticDns.h"
#include "RepairBootstrap.h"
#include <QDesktopServices>
#include "MainWindow.h"
#include "CoreUpdatePrompt.h"
#include "CoreUpdateResume.h"
#include "GuardedRestore.h"
#include <QEventLoop>
#include <optional>
#include <QScopedValueRollback>
#include "CoreUpdateStaging.h"
#include "ElevationOwner.h"
#include "WindowsTheme.h"
#include "HiDpiCheckBox.h"
#include "HiDpiComboBox.h"
#include "ProfileEditorDialog.h"
#include "LocalSocksAuthStart.h"
#ifdef Q_OS_WIN
#include "WindowsLocalSocksAuthBackend.h"
using DesktopSocksAuthBackend = WindowsLocalSocksAuthBackend;
#elif defined(Q_OS_LINUX)
#include "LinuxLocalSocksAuthBackend.h"
using DesktopSocksAuthBackend = LinuxLocalSocksAuthBackend;
#endif
#include "ProfileTextEdit.h"
#include "WireGuardCore.h"
#include "GeoDataSelection.h"
#include "GeoDataDialog.h"
#include "GeoDataSelection.h"
#include "GeoDataUpdater.h"
#include "CoreDiagnostic.h"
#include "CoreIdentity.h"
#include "RoutingCompatibility.h"
#include "ExternalProbe.h"
#include <QTemporaryDir>
#include "TrustedCore.h"
#ifdef Q_OS_WIN
#include "RecoveryPair.h"
#include "RecoveryProof.h"
#endif
#include "WindowPlacement.h"

#include <QColor>
#include <QApplication>
#include <QClipboard>
#include <QCheckBox>
#include <QComboBox>
#include <QStandardItemModel>
#include <QCoreApplication>
#include <QDateTime>
#include <QPointer>
#include <QThreadPool>
#include <utility>
#include <QCloseEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QIconEngine>
#include <QStylePainter>
#include <QTabWidget>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QHelpEvent>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QScopedValueRollback>
#include <QScopeGuard>
#include <QScrollBar>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QScreen>
#include <vector>
#include <QInputDialog>
#include <QIcon>
#include <QImage>
#include <QItemSelectionModel>
#include <QJsonArray>
#include <QJsonDocument>
#include <limits>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProcess>
#include <QLocalSocket>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollArea>
#include <QSet>
#include <QSettings>
#include <QSignalBlocker>
#include <QShortcut>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QToolTip>
#include <QStyleHints>
#include <QStyle>
#include <QSystemTrayIcon>
#include <QSysInfo>
#include <QStackedWidget>
#include <QTextEdit>
#include <QTimer>
#include <QTime>
#include <QTimeZone>
#include <QToolButton>
#include <QRandomGenerator>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>
#include <QVBoxLayout>
#ifdef Q_OS_WIN
#include <QButtonGroup>
#include <QGroupBox>
#include <QRadioButton>
#include <qt_windows.h>
#include <shellapi.h>
#include <sddl.h>
#include "MsiCoordinatorLaunch.h"
#include "MsiGuiConsent.h"
#elif defined(Q_OS_LINUX)
#include <unistd.h>
#include <sys/socket.h>
#endif

namespace {
QJsonObject coreIdentity(const QJsonObject &identity) {
    QJsonObject result;
    const QString version = identity.value("version").toString();
    const QString revision = identity.value("revision").toString();
    if (QRegularExpression(QStringLiteral("^v?[0-9]{1,3}\\.[0-9]{1,3}\\.[0-9]{1,3}(?:-(?:dev|(?:alpha|beta|rc)\\.[0-9]{1,4})(?:-dev)?)?$")).match(version).hasMatch())
        result.insert("version", version);
    if (QRegularExpression(QStringLiteral("^[0-9a-f]{40}$")).match(revision).hasMatch()) result.insert("revision", revision);
    if (identity.value("modified").isBool()) result.insert("modified", identity.value("modified"));
    if (QStringList{"windows", "linux", "darwin"}.contains(identity.value("platform").toString()))
        result.insert("platform", identity.value("platform"));
    if (QStringList{"amd64", "arm64"}.contains(identity.value("architecture").toString()))
        result.insert("architecture", identity.value("architecture"));
    return result;
}

#ifdef Q_OS_WIN
QString processUserSid(HANDLE process) {
    HANDLE token = nullptr;
    if (!OpenProcessToken(process, TOKEN_QUERY, &token)) return {};
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    QByteArray data(static_cast<qsizetype>(size), '\0');
    QString sid;
    if (GetTokenInformation(token, TokenUser, data.data(), size, &size)) {
        LPWSTR value = nullptr;
        if (ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER *>(data.data())->User.Sid, &value)) {
            sid = QString::fromWCharArray(value);
            LocalFree(value);
        }
    }
    CloseHandle(token);
    return sid;
}

bool startUnelevated(const QStringList &arguments) {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_LINKED_TOKEN linked{};
    DWORD size = 0;
    const bool available = GetTokenInformation(token, TokenLinkedToken, &linked, sizeof(linked), &size);
    CloseHandle(token);
    if (!available) return false;
    const std::wstring executable = QDir::toNativeSeparators(QCoreApplication::applicationFilePath()).toStdWString();
    std::wstring commandLine = TrustedCore::windowsCommandLine(QStringList{QCoreApplication::applicationFilePath()} + arguments).toStdWString();
    const std::wstring directory = QDir::toNativeSeparators(QCoreApplication::applicationDirPath()).toStdWString();
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    const bool started = CreateProcessWithTokenW(linked.LinkedToken, LOGON_WITH_PROFILE, executable.c_str(),
        commandLine.data(), 0, nullptr, directory.c_str(), &startup, &process);
    CloseHandle(linked.LinkedToken);
    if (started) { CloseHandle(process.hThread); CloseHandle(process.hProcess); }
    return started;
}
#endif
constexpr int SubscriptionRole = Qt::UserRole + 2;
constexpr int ProfileFlagRole = Qt::UserRole + 3;
constexpr int SelectedProfileFlagRole = Qt::UserRole + 4;

void setProfileRowText(QListWidgetItem *item, const QString &name, const QString &detail, bool configName = false) {
    const auto flag = ProfileFlag::fromName(name, true, configName);
    item->setText(flag.name + '\n' + detail);
    item->setData(ProfileFlagRole, flag.icon);
}


QPoint profileActionPosition(const QRect &row, const QToolButton *button) {
    return {row.right() - button->width() - 14, row.center().y() - button->height() / 2};
}

class ProfileRowDelegate final : public QStyledItemDelegate {
public:
    explicit ProfileRowDelegate(QListWidget *list, QList<QToolButton *> actions = {})
        : QStyledItemDelegate(list), actions_(std::move(actions)) {}
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        const bool unknown = index.data(Qt::UserRole + 1).toBool();
        const auto flag = index.data(ProfileFlagRole).value<QIcon>();
        const auto selectedFlag = index.data(SelectedProfileFlagRole).value<QIcon>();
        int right = option.rect.right();
        for (const auto *action : actions_) {
            if (action->isVisible() && action->geometry().intersects(option.rect))
                right = qMin(right, action->geometry().left() - 7);
        }
        QStyleOptionViewItem row = option;
        initStyleOption(&row, index);
        // initStyleOption converts newlines to Unicode line separators.
        const QString text = index.data(Qt::DisplayRole).toString();
        const QString name = text.section('\n', 0, 0);
        const QString detail = text.section('\n', 1, 1);
        const bool hasDetail = unknown || text.contains('\n');
        const QWidget *widget = row.widget;
        const QStyle *style = widget ? widget->style() : QApplication::style();
        // Use the same item insets even when the selection border changes.
        QStyleOptionViewItem layout = row;
        layout.state &= ~(QStyle::State_Selected | QStyle::State_HasFocus | QStyle::State_MouseOver);
        QRect textRect = style->subElementRect(QStyle::SE_ItemViewItemText, &layout, widget);
        textRect.setRight(qMin(textRect.right(), right));
        row.text.clear();
        style->drawControl(QStyle::CE_ItemViewItem, &row, painter, widget);
        if (textRect.isEmpty()) return;
        painter->save();
        painter->setClipRect(textRect, Qt::IntersectClip);
        painter->setFont(row.font);
        const auto group = !(row.state & QStyle::State_Enabled) ? QPalette::Disabled
            : (row.state & QStyle::State_Active) ? QPalette::Active : QPalette::Inactive;
        // The list stylesheet uses the normal text color over its selection fill.
        const bool connectedSelection = row.state.testFlag(QStyle::State_Selected)
            && widget && widget->property("connectedSelection").toBool();
        painter->setPen(connectedSelection ? QColor(appDarkMode() ? "#e8edf5" : "#152238")
            : row.palette.color(group, QPalette::Text));
        const QFontMetrics metrics(row.font, painter->device());
        const int textHeight = metrics.height() + (hasDetail ? metrics.lineSpacing() : 0);
        const int firstBaseline = row.rect.top() + (row.rect.height() - textHeight) / 2 + metrics.ascent();
        const auto drawLine = [&](int baseline, const QString &label, const QIcon &icon) {
            int left = textRect.left();
            if (!icon.isNull()) {
                const int iconTop = baseline - metrics.ascent() + (metrics.height() - 11) / 2;
                icon.paint(painter, QRect(left, iconTop, 16, 11));
                left += 20;
            }
            const int width = textRect.right() - left + 1;
            if (width > 0)
                painter->drawText(QPoint(left, baseline), metrics.elidedText(label, Qt::ElideRight, width));
        };
        drawLine(firstBaseline, name, flag);
        if (hasDetail) {
            if (unknown) painter->setPen(QColor(appDarkMode() ? "#ff9a92" : "#c62828"));
            drawLine(firstBaseline + metrics.lineSpacing(),
                unknown ? QObject::tr("Unknown protocol") : detail, selectedFlag);
        }
        painter->restore();
    }

private:
    const QList<QToolButton *> actions_;
};

QString themedStyle(QString style) {
    if (!appDarkMode()) return style;
    const QPair<const char *, const char *> colors[] = {
        {"#f8fafc", "#181e27"}, {"#f1f6fc", "#202937"},
        {"#ffffff", "#202937"}, {"white", "#202937"},
        {"#f7f9fc", "#263244"}, {"#f7fbff", "#30445d"},
        {"#f2f7fd", "#30445d"}, {"#edf5ff", "#30445d"},
        {"#e1edfb", "#365579"}, {"#dcecff", "#365579"},
        {"#e4f5eb", "#28463a"},
        {"#edf1f5", "#2b3544"}, {"#dce5ef", "#40516a"},
        {"#d6dee7", "#40516a"},
        {"#e5ebf2", "#40516a"}, {"#ccd8e5", "#52647c"},
        {"#b8c6d6", "#657b95"}, {"#152238", "#e8edf5"},
        {"#26364a", "#e8edf5"}, {"#526174", "#c1cedd"},
        {"#718096", "#aab8ca"}, {"#95a2b2", "#8493a7"}, {"#66768a", "#aab8ca"},
        {"#c62828", "#ff9a92"}, {"#16803c", "#76d49a"},
        {"#d69200", "#f3cf72"}, {"#b54708", "#f3cf72"},
        {"#1267d6", "#79b4ff"}, {"#0d56b4", "#a4ccff"},
        {"#1677ff", "#79b4ff"}, {"#b42318", "#ff9a92"},
        {"#912018", "#ffb5ae"}, {"#fff5f4", "#493039"}
    };
    for (const auto &[light, dark] : colors)
        style.replace(QString::fromLatin1(light), QString::fromLatin1(dark));
    return style;
}
QToolButton *profileActionButton(QWidget *parent, const QString &icon, const QString &label) {
    auto *button = new QToolButton(parent);
    button->setIcon(QIcon(icon));
    button->setIconSize(QSize(14, 14));
    button->setToolTip(label);
    button->setAccessibleName(label);
    button->setFixedSize(30, 30);
    button->setStyleSheet(themedStyle("QToolButton { border: 1px solid #c7d5e5; border-radius: 6px; background: white; } QToolButton:hover { background: #edf5ff; border-color: #77aef4; } QToolButton:pressed { background: #dcecff; border-color: #1677ff; }"));
    return button;
}

class CloneIcon final : public QIconEngine {
public:
    QIconEngine *clone() const override { return new CloneIcon; }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override {
        QPixmap result(size);
        result.fill(Qt::transparent);
        QPainter painter(&result);
        paint(&painter, result.rect(), mode, state);
        painter.end();
        return result;
    }

    void paint(QPainter *painter, const QRect &rect, QIcon::Mode, QIcon::State) override {
        painter->save();
        painter->translate(rect.topLeft());
        painter->scale(rect.width() / 14.0, rect.height() / 14.0);
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(QPen(QColor("#1677ff"), 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const QPointF back[] = {{5, 9.5}, {1.5, 9.5}, {1.5, 1.5}, {9.5, 1.5}, {9.5, 5}};
        painter->drawPolyline(back, 5);
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(QRectF(5, 5, 7.5, 7.5), 0.7, 0.7);
        painter->restore();
    }
};

class EndpointPingButton final : public QPushButton {
public:
    using QPushButton::QPushButton;

    QSize sizeHint() const override {
        return QPushButton::sizeHint() + QSize(iconExtent + iconSpacing, 0);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QStyleOptionButton option;
        initStyleOption(&option);
        option.text.clear();
        QStylePainter painter(this);
        painter.drawControl(QStyle::CE_PushButton, option);

        const int textWidth = fontMetrics().horizontalAdvance(text());
        const int left = (width() - textWidth - iconSpacing - iconExtent) / 2;
        painter.drawItemText(QRect(left, 0, textWidth, height()), Qt::AlignCenter,
                             option.palette, isEnabled(), text(), QPalette::ButtonText);

        painter.translate(left + textWidth + iconSpacing, (height() - iconExtent) / 2.0);
        painter.setRenderHint(QPainter::Antialiasing);
        const QColor color = isEnabled()
            ? (appDarkMode() ? QColor("#78b4ff") : option.palette.color(QPalette::Highlight))
            : option.palette.color(QPalette::Disabled, QPalette::PlaceholderText);
        painter.setPen(QPen(color, 1.25, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawArc(QRectF(2, 2, 10, 10), 18 * 16, 295 * 16);
        const QPointF head[] = {{11.75, 2.25}, {11.75, 5.45}, {8.55, 5.45}};
        painter.drawPolyline(head, 3);
    }

private:
    static constexpr int iconExtent = 14;
    static constexpr int iconSpacing = 7;
};

class ConnectionButtonContainer final : public QWidget {
public:
    explicit ConnectionButtonContainer(QPushButton *button) {
        setSizePolicy(button->sizePolicy());
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->addWidget(button);
        setMouseTracking(true);
    }

protected:
    void mouseMoveEvent(QMouseEvent *event) override {
        if (!toolTip().isEmpty())
            QToolTip::showText(event->globalPosition().toPoint(), toolTip(), this, rect());
        QWidget::mouseMoveEvent(event);
    }

    bool event(QEvent *event) override {
        if (event->type() == QEvent::ToolTip && !toolTip().isEmpty()) {
            const auto *help = static_cast<QHelpEvent *>(event);
            QToolTip::showText(help->globalPos(), toolTip(), this, rect());
            return true;
        }
        return QWidget::event(event);
    }
};

QProgressBar *managedProgressBar() {
    auto *bar = new QProgressBar;
    bar->setRange(0, 0);
    bar->setTextVisible(false);
    bar->setFixedHeight(6);
    bar->setStyleSheet(themedStyle("QProgressBar { border: none; border-radius: 3px; background: #edf1f5; } QProgressBar::chunk { background: #1677ff; border-radius: 3px; }"));
    return bar;
}

class ConnectionButton final : public QPushButton {
public:
    using QPushButton::QPushButton;

protected:
    void paintEvent(QPaintEvent *event) override {
        if (devicePixelRatioF() <= 1) {
            QPushButton::paintEvent(event);
            return;
        }
        const bool disconnect = property("mode").toString() == QStringLiteral("disconnect");
        const bool pressed = isDown();
        const bool hovered = underMouse();
        const QColor blue = pressed ? QColor("#0c5fc8") : hovered ? QColor("#0e6fe9") : QColor("#1677ff");
        const bool dark = appDarkMode();
        const QColor border = isEnabled() ? blue : QColor(dark ? "#40516a" : "#d6dee7");
        const QColor background = !isEnabled() ? QColor(dark ? "#2b3544" : "#edf1f5")
            : disconnect ? (pressed ? palette().color(QPalette::Highlight) : hovered ? palette().color(QPalette::AlternateBase) : palette().color(QPalette::Base))
                         : blue;
        const QColor foreground = !isEnabled() ? QColor(dark ? "#8493a7" : "#95a2b2")
            : disconnect ? QColor("#1677ff") : QColor(Qt::white);

        const qreal scale = devicePixelRatioF();
        QImage image(qFloor(width() * scale), qFloor(height() * scale), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        const int radius = qRound(6 * scale);
        QPainter shape(&image);
        shape.setRenderHint(QPainter::Antialiasing);
        shape.setPen(Qt::NoPen);
        shape.setBrush(border);
        shape.drawRoundedRect(QRectF(0, 0, image.width(), image.height()), radius, radius);
        if (disconnect || !isEnabled()) {
            shape.setBrush(background);
            shape.drawRoundedRect(QRectF(1, 1, image.width() - 2, image.height() - 2),
                                  radius - 1, radius - 1);
        }
        shape.fillRect(QRect(radius, 0, image.width() - 2 * radius, 1), border);
        shape.fillRect(QRect(radius, image.height() - 1, image.width() - 2 * radius, 1), border);
        shape.fillRect(QRect(0, radius, 1, image.height() - 2 * radius), border);
        shape.fillRect(QRect(image.width() - 1, radius, 1, image.height() - 2 * radius), border);
        shape.end();
        for (int y = 0; y < radius; ++y) {
            for (int x = 0; x < radius; ++x) {
                const QRgb pixel = image.pixel(image.width() - 1 - x, image.height() - 1 - y);
                image.setPixel(x, y, pixel);
                image.setPixel(image.width() - 1 - x, y, pixel);
                image.setPixel(x, image.height() - 1 - y, pixel);
            }
        }
        image.setDevicePixelRatio(scale);
        QPainter painter(this);
        painter.drawImage(QPointF(0, 0), image);
        painter.setPen(foreground);
        painter.drawText(rect(), Qt::AlignCenter | Qt::TextShowMnemonic, text());
    }
};

class SubscriptionHeader final : public QLabel {
public:
    SubscriptionHeader() {
        setObjectName("subscriptionHeader");
        setTextFormat(Qt::PlainText);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        setAttribute(Qt::WA_StyledBackground);
        setStyleSheet(themedStyle(
            "QLabel { font-weight: 600; color: #152238; background: #edf5ff; "
            "border-bottom: 1px solid #dce5ef; border-top-left-radius: 6px; border-top-right-radius: 6px; }"));
    }

    QSize sizeHint() const override { return {0, fontMetrics().height() + 12}; }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setPen(palette().color(QPalette::WindowText));
        const auto area = rect().adjusted(12, 0, -12, -1);
        painter.drawText(area, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
            fontMetrics().elidedText(text(), Qt::ElideRight, area.width()));
    }
};

#ifdef Q_OS_WIN
class WintunResetStatusLabel final : public QLabel {
public:
    WintunResetStatusLabel() {
        setTextFormat(Qt::PlainText);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    }

    QSize sizeHint() const override { return {0, fontMetrics().height()}; }
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        const QRect area = contentsRect();
        style()->drawItemText(&painter, area, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
            palette(), isEnabled(), fontMetrics().elidedText(text(), Qt::ElideRight, area.width()), QPalette::WindowText);
    }
};
#endif

class ProfileListOutline final : public QWidget {
public:
    ProfileListOutline(QWidget *parent, QListWidget *list) : QWidget(parent), list_(list) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_TranslucentBackground);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        const qreal scale = devicePixelRatioF();
        QImage image(qFloor(width() * scale), qFloor(height() * scale), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        const QColor border = list_->hasFocus() ? QColor("#1677ff") : QColor(appDarkMode() ? "#40516a" : "#dce5ef");
        const int radius = qRound(7 * scale);
        QPainter shape(&image);
        shape.setRenderHint(QPainter::Antialiasing);
        shape.setPen(Qt::NoPen);
        shape.setBrush(border);
        shape.drawRoundedRect(QRectF(0, 0, image.width(), image.height()), radius, radius);
        shape.setCompositionMode(QPainter::CompositionMode_Clear);
        shape.setBrush(Qt::black);
        shape.drawRoundedRect(QRectF(1, 1, image.width() - 2, image.height() - 2),
                              radius - 1, radius - 1);
        shape.setCompositionMode(QPainter::CompositionMode_SourceOver);
        shape.fillRect(QRect(radius, 0, image.width() - 2 * radius, 1), border);
        shape.fillRect(QRect(radius, image.height() - 1, image.width() - 2 * radius, 1), border);
        shape.fillRect(QRect(0, radius, 1, image.height() - 2 * radius), border);
        shape.fillRect(QRect(image.width() - 1, radius, 1, image.height() - 2 * radius), border);
        shape.end();
        for (int y = 0; y < radius; ++y) {
            for (int x = 0; x < radius; ++x) {
                const QRgb pixel = image.pixel(image.width() - 1 - x, image.height() - 1 - y);
                image.setPixel(x, y, pixel);
                image.setPixel(image.width() - 1 - x, y, pixel);
                image.setPixel(x, image.height() - 1 - y, pixel);
            }
        }
        image.setDevicePixelRatio(scale);
        QPainter painter(this);
        painter.drawImage(QPointF(0, 0), image);
    }

private:
    QListWidget *list_;
};

class ProfileListFrame final : public QWidget {
public:
    explicit ProfileListFrame(QListWidget *list, QWidget *header = nullptr) : list_(list) {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(1, 1, 1, 1);
        layout->setSpacing(0);
        if (header) layout->addWidget(header);
        layout->addWidget(list_);
        outline_ = new ProfileListOutline(this, list_);
        list_->installEventFilter(this);
        outline_->raise();
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (watched == list_ && (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut))
            outline_->update();
        return QWidget::eventFilter(watched, event);
    }

    void resizeEvent(QResizeEvent *event) override {
        QWidget::resizeEvent(event);
        outline_->setGeometry(rect());
        outline_->raise();
    }

private:
    QListWidget *list_;
    ProfileListOutline *outline_;
};

QString coreExecutablePath() {
#ifdef Q_OS_WIN
    return QCoreApplication::applicationDirPath() + QStringLiteral("/bimeron-core.exe");
#else
    return QCoreApplication::applicationDirPath() + QStringLiteral("/bimeron-core");
#endif
}

#ifdef Q_OS_WIN
bool cleanRecoveryStatus(const QJsonObject &status) {
    return status.value("State") == "disconnected" && status.value("LastError") == QJsonValue("")
        && (!status.contains("KillSwitch") || status.value("KillSwitch") == QJsonValue(""))
        && (!status.contains("Session") || status.value("Session").toObject().value("active") == QJsonValue(false))
        && !status.contains("ResidualReason") && !status.contains("ResidualProfile") && !status.contains("ResidualGeneration");
}

bool serviceReadyState(const QJsonObject &status) {
    const auto state = status.value("State");
    return (state == "disconnected" || state == "connected")
        && status.value("LastError") != QJsonValue("dns_restore_unconfirmed")
        && status.value("LastError") != QJsonValue("dns_journal_pending_run_recover");
}
#endif

QPushButton *navButton(const QString &text) {
    auto *button = new QPushButton(text);
    button->setCheckable(true);
    button->setAutoExclusive(true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setObjectName("nav");
    return button;
}

QIcon statusDot(const QColor &color) {
    QPixmap canvas(26, 26);
    canvas.fill(Qt::transparent);
    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(color);
    painter.setPen(Qt::NoPen);
    painter.drawEllipse(QRectF(8.5, 8.5, 9, 9));
    return QIcon(canvas);
}

// Deleting a killed QProcess before Qt observes its exit warns "Destroyed while
// process is still running" and blocks in waitForFinished(). Delete it only
// after the exit (or failed start) has been reported.
void discardProcess(QProcess *process, QObject *owner) {
    process->disconnect(owner);
    if (process->state() == QProcess::NotRunning) {
        process->deleteLater();
        return;
    }
    QObject::connect(process, &QProcess::finished, process, &QObject::deleteLater);
    QObject::connect(process, &QProcess::errorOccurred, process, [process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) process->deleteLater();
    });
    process->kill();
}

struct SubscriptionUpdateJob : QObject {
    using QObject::QObject;
    using Done = std::function<void(const QString &, bool, bool, bool)>;
    QList<Done> observers;
    QUuid sourceId;
    QString location;
    SubscriptionRefresh refresh;
    std::optional<int> intervalHours;
    Subscription candidate;
    std::function<void()> stopDownload;
    QProcess *process = nullptr;
    QPointer<QDialog> progress;
};

}

#ifdef Q_OS_WIN
static QString restoreJournalPath() {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath("restore-operation.ini");
}
#endif

MainWindow::~MainWindow() {
    subscriptionRefreshTimer_->stop();
    // QWidget can emit a focus change after MainWindow's profile data is destroyed.
    disconnect(qApp, &QApplication::focusChanged, profileList_, nullptr);
    quitRequested_ = true;
    finishSubscriptionUpdate();
    // Children are destroyed after this body; stop callbacks and reap running
    // helpers here so their destructors never see a live process.
    for (auto *process : findChildren<QProcess *>()) {
        if (process->parent() != this && !dynamic_cast<SubscriptionUpdateJob *>(process->parent())) continue;
        if (process->state() == QProcess::NotRunning) continue;
        process->disconnect();
        process->kill();
        process->waitForFinished();
    }
}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent),
    store_(QCoreApplication::arguments().contains("--visual-check")
               ? qEnvironmentVariable("BIMERON_VISUAL_CHECK_PROFILE_ROOT") : QString()),
    core_(this) {
#ifdef Q_OS_WIN
    reloadPendingRestore();
#endif
    developerMode_ = QCoreApplication::arguments().contains("--development")
        && QCoreApplication::arguments().contains("--restart")
        && !QCoreApplication::arguments().contains("--autostart");
#ifdef Q_OS_WIN
    development_ = new DevelopmentCore(coreExecutablePath(), this, [this] {
        reloadPendingRestore();
        return !pendingRestoreId_.isEmpty();
    });
#else
    development_ = new DevelopmentCore(coreExecutablePath(), this);
#endif
    validationExecutable_ = coreExecutablePath();
    setWindowTitle(tr("Bimeron"));
#ifdef Q_OS_LINUX
    setWindowIcon(QIcon(QStringLiteral(":/icons/tray/png/light-disconnected-64.png")));
#else
    setWindowIcon(QIcon(QStringLiteral(":/icons/bimeron.ico")));
#endif
    resize(720, 600);
    setMinimumSize(720, 600);

    auto *root = new QWidget;
    auto *layout = new QHBoxLayout(root);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto *sidebar = new QWidget;
    sidebar->setObjectName("sidebar");
    sidebar->setFixedWidth(150);
    auto *navigation = new QVBoxLayout(sidebar);
    navigation->setContentsMargins(10, 14, 10, 10);
    auto *brand = new QLabel(QStringLiteral("◈  Bimeron"));
    brand->setObjectName("brand");
    navigation->addWidget(brand);
    navigation->addSpacing(14);
    QStringList labels{tr("Profiles"), tr("Settings"), tr("Log"), tr("About")};
    if (developerMode_) labels << tr("Development");
    for (int i = 0; i < labels.size(); ++i) {
        auto *button = navButton(labels[i]);
        if (i == (developerMode_ ? 4 : 0)) button->setChecked(true);
        connect(button, &QPushButton::clicked, this, [this, i] { pages_->setCurrentIndex(i); });
        const QString key = i == 1 ? QStringLiteral(",") : QString::number(i + 1);
#ifdef Q_OS_MACOS
        auto *shortcut = new QShortcut(QKeySequence(QStringLiteral("Meta+") + key), this);
#else
        auto *shortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+") + key), this);
#endif
        connect(shortcut, &QShortcut::activated, this, [this, button, i] {
            pages_->setCurrentIndex(i);
            button->setChecked(true);
        });
        if (i == 0) profilesNavigation_ = button;
        if (i == 1) settingsNavigation_ = button;
        navigation->addWidget(button);
    }
    navigation->addStretch();

    pages_ = new QStackedWidget;
    pages_->setObjectName("mainPages");
    pages_->addWidget(profilesPage());
    pages_->addWidget(settingsPage());
    coreManagementOpenTimer_ = new QTimer(this);
    connect(coreManagementOpenTimer_, &QTimer::timeout, this, [this] {
#ifdef Q_OS_WIN
        if (!coreManagementOpenTimer_->isActive()) return;
#endif
        finishCoreManagementOpen(ServiceWindowResult::Timeout);
    });
    connect(pages_, &QStackedWidget::currentChanged, this, &MainWindow::cancelCoreManagementOpen);
    pages_->addWidget(logPage());
    pages_->addWidget(aboutPage());
    if (developerMode_) {
        pages_->addWidget(developmentPage());
        pages_->setCurrentIndex(4);
        autoConnectAttempted_ = true;
    }
    auto *newProfile = new QShortcut(QKeySequence::New, this);
    connect(newProfile, &QShortcut::activated, this, [this] {
        if (pages_->currentIndex() == 0) addProfile();
    });
    layout->addWidget(sidebar);
    layout->addWidget(pages_, 1);
    setCentralWidget(root);
    initTray();

    QString applicationStyle = QStringLiteral(R"(
        QMainWindow { background: #f8fafc; color: #152238; font-size: 12px; }
        QDialog { background: white; color: #152238; }
        #sidebar { background: #f1f6fc; border-right: 1px solid #dce5ef; }
        #brand { font-size: 15px; font-weight: 700; color: #1677ff; padding: 3px; }
        QPushButton#nav { border: 0; border-radius: 6px; text-align: left; padding: 7px 9px; color: #526174; }
        QPushButton#nav:checked { background: #dcecff; color: #1267d6; }
        QPushButton { min-height: 27px; border: 1px solid #ccd8e5; border-radius: 6px; padding: 0 10px; background: white; }
        QPushButton:hover { color: #1267d6; background: #f2f7fd; border-color: #77aef4; }
        QPushButton:focus { color: #1267d6; border: 1px solid #1677ff; }
        QPushButton:pressed { color: #0d56b4; background: #e1edfb; border-color: #1267d6; }
        QPushButton:disabled { color: #95a2b2; background: #edf1f5; border-color: #d6dee7; }
        QPushButton#connectButton[mode="connect"] { color: white; background: #1677ff; border-color: #1677ff; }
        QPushButton#connectButton[mode="connect"]:hover { background: #0e6fe9; border-color: #0e6fe9; }
        QPushButton#connectButton[mode="connect"]:pressed { background: #0c5fc8; border-color: #0c5fc8; }
        QPushButton#connectButton[mode="disconnect"] { color: #1677ff; background: white; border: 1px solid #1677ff; }
        QPushButton#connectButton[mode="disconnect"]:hover { background: #edf5ff; border-color: #0e6fe9; }
        QPushButton#connectButton[mode="disconnect"]:pressed { background: #dcecff; border-color: #0c5fc8; }
        QPushButton#connectButton:disabled, QPushButton#subscriptionConnectButton:disabled { color: #95a2b2; background: #edf1f5; border-color: #d6dee7; }
        QFrame#settingsCard { background: white; border: 1px solid #dce5ef; border-radius: 9px; }
        QLabel#sectionTitle { color: #26364a; font-size: 13px; font-weight: 700; }
        QLabel#sectionHint { color: #718096; }
        QFrame#settingsDivider { background: #e5ebf2; border: 0; }
        QLabel#fieldValue { min-height: 27px; padding: 0 8px; color: #526174; background: #f7f9fc; border: 1px solid #dce5ef; border-radius: 6px; }
        QPushButton#dangerButton { color: #b42318; }
        QPushButton#dangerButton:hover { color: #912018; background: #fff5f4; border-color: #e5a29c; }
        QLineEdit, QTextEdit#profileName, QComboBox, QSpinBox { min-height: 27px; background: white; border: 1px solid #ccd8e5; border-radius: 6px; }
        QLineEdit { padding: 0 8px; }
        QComboBox, QSpinBox { padding: 0 30px 0 8px; }
        QComboBox[popupOpen="true"] { border-bottom-left-radius: 0; border-bottom-right-radius: 0; }
        QLineEdit:hover, QTextEdit#profileName:hover, QComboBox:hover, QSpinBox:hover { border-color: #77aef4; }
        QLineEdit:focus, QTextEdit#profileName:focus, QComboBox:focus, QSpinBox:focus { border-color: #1677ff; }
        QLineEdit[coreProblem="true"], QTextEdit#profileName[coreProblem="true"], QComboBox[coreProblem="true"], QSpinBox[coreProblem="true"], QPlainTextEdit[coreProblem="true"] { border: 1px solid #d13438; }
        QCheckBox[coreProblem="true"] { color: #b42318; }
        QLineEdit:disabled, QTextEdit#profileName:disabled, QComboBox:disabled, QSpinBox:disabled { color: #95a2b2; background: #edf1f5; border-color: #d6dee7; }
        QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: top right; width: 26px; border: 0; }
        QComboBox::down-arrow { image: url(:/icons/chevron-down.xpm); width: 9px; height: 5px; }
        QComboBox QAbstractItemView { padding: 0; background: white; border: 1px solid #ccd8e5; border-top: 0; border-top-left-radius: 0; border-top-right-radius: 0; border-bottom-left-radius: 6px; border-bottom-right-radius: 6px; outline: 0; selection-color: #1267d6; selection-background-color: #edf5ff; }
        QComboBox QAbstractItemView::item { min-height: 26px; padding: 0 6px; border: 0; }
        QComboBox QAbstractItemView::item:selected { color: #1267d6; background: #edf5ff; border: 0; outline: 0; }
        QComboBox QAbstractItemView::item:disabled { color: #95a2b2; }
        QSpinBox::up-button, QSpinBox::down-button { subcontrol-origin: border; width: 26px; background: transparent; border: 0; border-left: 1px solid #e5ebf2; }
        QSpinBox::up-button { subcontrol-position: top right; border-top-right-radius: 6px; }
        QSpinBox::down-button { subcontrol-position: bottom right; border-bottom-right-radius: 6px; }
        QSpinBox::up-button:hover, QSpinBox::down-button:hover { background: #edf5ff; }
        QSpinBox::up-arrow { image: url(:/icons/chevron-up.xpm); width: 9px; height: 5px; }
        QSpinBox::down-arrow { image: url(:/icons/chevron-down.xpm); width: 9px; height: 5px; }
        QCheckBox { min-height: 27px; spacing: 7px; }
        QCheckBox:focus { color: #1267d6; }
        QCheckBox::indicator { width: 15px; height: 15px; background: white; border: 1px solid #b8c6d6; border-radius: 4px; }
        QCheckBox::indicator:hover { border-color: #1677ff; background: #f2f7fd; }
        QCheckBox::indicator:checked { image: url(:/icons/check.xpm); background: white; border-color: #1677ff; }
        QCheckBox::indicator:checked:hover { background: #edf5ff; border-color: #0e6fe9; }
        QCheckBox::indicator:disabled { background: #edf1f5; border-color: #d6dee7; }
        QCheckBox:disabled { color: #95a2b2; }
        QTabWidget::pane { background: white; border: 0; border-top: 1px solid #dce5ef; top: -1px; }
        QTabBar { background: white; outline: 0; }
        QTabBar::scroller { width: 0; }
        QTabBar QToolButton { width: 0; height: 0; border: 0; padding: 0; margin: 0; }
        QTabBar::tab { min-height: 32px; padding: 0 13px; color: #526174; background: transparent; border: 0; border-bottom: 2px solid transparent; outline: 0; }
        QTabBar::tab:hover { color: #1267d6; background: #f2f7fd; }
        QTabBar::tab:selected { color: #1267d6; font-weight: 600; border-bottom-color: #1677ff; }
        QTableWidget { background: white; border: 1px solid #ccd8e5; border-radius: 0; gridline-color: #e5ebf2; outline: 0; }
        QTableWidget::item:selected { color: #152238; background: #edf5ff; }
        QHeaderView::section { min-height: 28px; padding: 0 7px; color: #526174; font-weight: 600; background: #f7f9fc; border: 0; border-right: 1px solid #e5ebf2; border-bottom: 1px solid #dce5ef; }
        QLineEdit#tableEditor, QComboBox#tableEditor { min-height: 28px; padding-top: 0; padding-bottom: 0; background: white; border: 0; border-radius: 0; }
        QLineEdit#tableEditor:focus, QComboBox#tableEditor:focus { background: #f7fbff; border: 0; border-bottom: 2px solid #1677ff; }
        QListWidget, QTextEdit { background: white; border: 1px solid #dce5ef; border-radius: 7px; }
        QListWidget:focus, QTextEdit:focus { border-color: #1677ff; }
        QListWidget::item { min-height: 48px; padding: 2px 0; border-bottom: 1px solid #edf1f5; }
        QListWidget::item:selected { color: #152238; background: #edf5ff; border: none; }
        QListWidget[connectedSelection="true"]::item:selected { background: #e4f5eb; }
    )");
#ifdef Q_OS_LINUX
    applicationStyle += QStringLiteral(R"(
        QComboBox { combobox-popup: 0; }
    )");
#endif
    applicationStyle += QStringLiteral(R"(
        QComboBox QAbstractItemView { border: 0; border-radius: 0; }
    )");
    setStyleSheet(themedStyle(applicationStyle));

    connect(&core_, &CoreClient::replied, this, &MainWindow::handleReply);
    connect(&core_, &CoreClient::failed, this, &MainWindow::connectionFailure);
#ifdef Q_OS_WIN
    const auto refreshRestore = [this] {
        if (!proofRestoreAction()) return;
        if (proofClientsBusy()) {
            settingsRetry_->setEnabled(false);
            return;
        }
        // Recompute after the reply handler has applied any state changes.
        proofPollResumeAt_ = pollClock_.elapsed() + 500;
        QTimer::singleShot(0, this, &MainWindow::updateCoreAvailability);
    };
    connect(&core_, &CoreClient::busyChanged, this, refreshRestore);
    connect(&wintunResetClient_, &CoreClient::busyChanged, this, refreshRestore);
    connect(&wintunResetClient_, &CoreClient::replied, this, &MainWindow::finishWintunReset);
    connect(&wintunResetClient_, &CoreClient::failed, this,
            [this](const QString &command) { finishWintunReset(command, {}); });
#endif
    connect(&endpointPingClient_, &CoreClient::replied, this,
            [this](const QString &, const QJsonObject &response) { finishEndpointPing(response); });
    connect(&endpointPingClient_, &CoreClient::failed, this,
            [this] { finishEndpointPing({}); });
    pollClock_.start();
    startupPreparationPending_ = pendingRestoreId_.isEmpty() && !developerMode_ && !QCoreApplication::arguments().contains("--visual-check");
    startupDeadline_ = 30000;
    auto *pollTimer = new QTimer(this);
    pollTimer->setInterval(250);
    connect(pollTimer, &QTimer::timeout, this, &MainWindow::poll);
    if (!QCoreApplication::arguments().contains("--visual-check")) {
        pollTimer->start();
        QTimer::singleShot(0, this, &MainWindow::poll);
    } else if (QCoreApplication::arguments().contains("--dns-preview-profile")) {
        QTimer::singleShot(0, this, [this] { requestHello(); });
    }
    connect(development_, &DevelopmentCore::changed, this, &MainWindow::updateDevelopment);
    connect(development_, &DevelopmentCore::forcedExitReady, this, [] { QApplication::quit(); });
    connect(development_, &DevelopmentCore::completed, this, [this](bool success) {
        if (startAfterRecovery_ && development_->interruptedRecovery()) {
            startAfterRecovery_ = false;
            if (!development_->interruptedCleanupRequired()) {
                restoreAndStart_ = true;
                QTimer::singleShot(0, development_, &DevelopmentCore::recoverInterrupted);
                return;
            }
        }
        if (restoreAndStart_) {
            if (success) { refreshServiceStatus(); }
            else {
                restoreAndStart_ = false;
                repairFailure_ = tr("Failed step: restoring system service");
                repairHistory_.append(repairFailure_);
            }
        }
        if (verifyInterruptedRecovery_) {
            verifyInterruptedRecovery_ = false;
            if (success) beginAvailabilityVerification();
        }
        if (!developmentExit_) return;
        developmentExit_ = false;
        if (success && !development_->needsCleanup()) {
            if (restartRequested_) restartApplication();
            else QApplication::quit();
        } else {
            restartRequested_ = false;
            showWindow();
            QMessageBox prompt(QMessageBox::Warning, tr("Development"), development_->status(), QMessageBox::NoButton, this);
            auto *stay = prompt.addButton(tr("Stay"), QMessageBox::RejectRole);
            auto *close = prompt.addButton(tr("Close GUI only"), QMessageBox::DestructiveRole);
            QPushButton *force = nullptr;
            if (development_->orphanAvailable())
                force = prompt.addButton(tr("Force stop Core and close"), QMessageBox::DestructiveRole);
            prompt.setDefaultButton(stay);
            prompt.exec();
            if (prompt.clickedButton() == close) QApplication::quit();
            else if (force && prompt.clickedButton() == force) {
                if (QMessageBox::warning(this, tr("Force stop Core and close"),
                        tr("Core will be terminated without network cleanup. Routes, DNS and the kill switch may remain. Continue?"),
                        QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
                    development_->stopOrphan(true);
            }
        }
    });
    QString subscriptionError;
    subscriptions_ = store_.loadSubscriptions(&subscriptionError);
    subscriptionRefreshTimer_ = new QTimer(this);
    subscriptionRefreshTimer_->setSingleShot(true);
    subscriptionRefreshTimer_->setTimerType(Qt::PreciseTimer);
    connect(subscriptionRefreshTimer_, &QTimer::timeout, this, &MainWindow::runScheduledSubscriptionRefresh);
    connect(this, &MainWindow::subscriptionUpdateAvailable, this, [this] {
        if (!subscriptionRefreshTimer_->isActive()) scheduleSubscriptionRefresh();
    });
    scheduleSubscriptionRefresh();
    if (!subscriptionError.isEmpty()) appendLog(subscriptionError);
    refreshProfiles();
    geoDataUpdater_ = new GeoDataUpdater([this] { return validationExecutable_; }, [this] { return profiles_; }, this);
    connect(geoDataUpdater_, &GeoDataUpdater::updated, this, [this] { offerGeoDataReconnect(); });
    connect(GeoDataSelection::instance(), &GeoDataSelection::downloadedSelectionApplied,
            this, &MainWindow::offerGeoDataReconnect);
    // Test harnesses disable network checks; the first check is a child timer they can stop.
    if (!qEnvironmentVariableIsSet("BIMERON_DISABLE_GEODATA_UPDATES")) geoDataUpdater_->start();
    connectionLabel_->setText(tr("Connecting to core…"));
    resetMeasurements();
    probeValidationCli();
    updateConnectionButton();
    if (trayMenu_) rebuildTrayMenu();
#ifdef Q_OS_WIN
    const QString pending = QSettings(restoreJournalPath(), QSettings::IniFormat).value("operation").toString();
    if (!pending.isEmpty() && !reconcileSavedRefusal(pending)) queryGuardedRestore(pending);
#endif
}

QWidget *MainWindow::profilesPage() {
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(18, 16, 18, 16);
    layout->setSpacing(10);
    auto *title = new QLabel(tr("Profiles"));
    title->setStyleSheet("font-size: 17px; font-weight: 700");
#ifdef Q_OS_WIN
    auto *titleRow = new QHBoxLayout;
    titleRow->addWidget(title, 1);
    auto *diagnostics = new QPushButton(tr("Diagnostics"));
    diagnostics->setObjectName("openDiagnostics");
    diagnosticSummary_ = new QLabel;
    titleRow->addWidget(diagnosticSummary_);
    titleRow->addWidget(diagnostics);
    layout->addLayout(titleRow);
#else
    layout->addWidget(title);
#endif
    connectionLabel_ = new QLabel(tr("Disconnected"));
    connectionLabel_->setStyleSheet(themedStyle("color: #66768a"));
    auto *statusRow = new QHBoxLayout;
    connectionLabel_->setWordWrap(true);
    statusRow->addWidget(connectionLabel_, 1);
    retryNowButton_ = new QPushButton(tr("Retry now"));
    retryNowButton_->setObjectName("retryNowButton");
    retryNowButton_->hide();
    statusRow->addWidget(retryNowButton_);
    connect(retryNowButton_, &QPushButton::clicked, this, &MainWindow::retryReconnectNow);
    availabilityDetails_ = new QPushButton(tr("Fix connection"));
    statusRow->addWidget(availabilityDetails_);
#ifdef Q_OS_WIN
    diagnosticFix_ = new QPushButton(tr("Fix"));
    diagnosticFix_->hide();
    statusRow->addWidget(diagnosticFix_);
#endif
    layout->addLayout(statusRow);
    connect(availabilityDetails_, &QPushButton::clicked, this, &MainWindow::openCoreManagement);
    reconnectDetailLabel_ = new QLabel;
    reconnectDetailLabel_->setObjectName("reconnectDetail");
    reconnectDetailLabel_->setTextFormat(Qt::PlainText);
    reconnectDetailLabel_->setWordWrap(true);
    reconnectDetailLabel_->hide();
    layout->addWidget(reconnectDetailLabel_);
    networkHintLabel_ = new QLabel;
    networkHintLabel_->setTextFormat(Qt::PlainText);
    networkHintLabel_->setWordWrap(true);
    networkHintLabel_->hide();
    layout->addWidget(networkHintLabel_);
    internetWarningLabel_ = new QLabel(tr("Internet access is unconfirmed"));
    internetWarningLabel_->setWordWrap(true);
    internetWarningLabel_->hide();
    layout->addWidget(internetWarningLabel_);
    reconnectCountdown_ = new QTimer(this);
    reconnectCountdown_->setInterval(1000);
    connect(reconnectCountdown_, &QTimer::timeout, this, &MainWindow::renderReconnectView);
    trafficLabel_ = new QLabel(tr("Traffic: —"));
    sessionStatsLabel_ = new QLabel(tr("Unavailable"));
    sessionStatsLabel_->setWordWrap(true);
    sessionStatsLabel_->setToolTip(tr("Core counts TCP and UDP setup failures over the session. Active shows connections open now."));
#ifdef Q_OS_WIN
    diagnosticPing_ = new QPushButton(tr("Ping"));
    diagnosticPing_->hide();
    connect(diagnosticPing_, &QPushButton::clicked, this, [this] { queueDiagnostic("diagnostic_ping"); });
    diagnosticDialog_ = new QDialog(this);
    auto *dialog = diagnosticDialog_;
    dialog->setWindowTitle(tr("Diagnostics"));
    dialog->setWindowModality(Qt::WindowModal);
    dialog->resize(620, 350);
    auto *dialogLayout = new QVBoxLayout(dialog);
    auto *tabs = new QTabWidget(dialog);
    diagnosticTabs_ = tabs;
    dialogLayout->addWidget(tabs);
    auto *check = new QWidget;
    auto *checkLayout = new QVBoxLayout(check);
    diagnosticStatus_ = new QLabel;
    diagnosticStatus_->setTextFormat(Qt::PlainText);
    diagnosticStatus_->setWordWrap(true);
    checkLayout->addWidget(diagnosticStatus_);
    diagnosticProgress_ = new QProgressBar;
    checkLayout->addWidget(diagnosticProgress_);
    checkLayout->addWidget(diagnosticPing_, 0, Qt::AlignLeft);
    checkLayout->addStretch();
    auto *controls = new QHBoxLayout;
    checkLayout->addLayout(controls);
    const QList<QPair<QString, QString>> choices{{"quick", tr("Quick check")}, {"dns_series", tr("Check for five minutes")},
                                                 {"repair", tr("Fix")}, {"stop", tr("Stop")}};
    for (const auto &choice : choices) {
        auto *button = new QPushButton(choice.second);
        diagnosticButtons_.insert(choice.first, button);
        controls->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, kind = choice.first] {
            if (kind == "stop") queueDiagnostic("diagnostic_stop");
            else queueDiagnostic("diagnostic_start", kind);
        });
    }
    tabs->addTab(check, tr("Check"));
    auto *details = new QWidget;
    auto *detailsLayout = new QVBoxLayout(details);
    diagnosticReport_ = new QTextEdit;
    diagnosticReport_->setReadOnly(true);
    detailsLayout->addWidget(diagnosticReport_);
    auto *exportRow = new QHBoxLayout;
    detailsLayout->addLayout(exportRow);
    copyReport_ = new QPushButton(tr("Copy"));
    saveReport_ = new QPushButton(tr("Save as…"));
    exportRow->addWidget(copyReport_);
    exportRow->addWidget(saveReport_);
    connect(copyReport_, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(diagnostics_.report); });
    connect(saveReport_, &QPushButton::clicked, this, [this] {
        const QString text = diagnostics_.report;
        const auto path = QFileDialog::getSaveFileName(diagnosticDialog_, tr("Save diagnostic report"), "diagnostics.txt");
        if (path.isEmpty()) return;
        QSaveFile file(path);
        const auto bytes = text.toUtf8();
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
            QMessageBox::warning(diagnosticDialog_, tr("Diagnostics"), tr("Cannot save the diagnostic report."));
    });
    tabs->addTab(details, tr("Details"));
    connect(tabs, &QTabWidget::currentChanged, this, [this](int index) {
        if (index == 1) queueDiagnostic("diagnostic_report");
    });
    auto *statistics = new QWidget;
    auto *statisticsLayout = new QVBoxLayout(statistics);
    statisticsLayout->addWidget(sessionStatsLabel_);
    statisticsLayout->addWidget(trafficLabel_);
    tabs->addTab(statistics, tr("Statistics"));
    auto *close = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
    close->button(QDialogButtonBox::Close)->setText(tr("Close"));
    dialogLayout->addWidget(close);
    connect(close, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(diagnostics, &QPushButton::clicked, this, [this] {
        nextDiagnostic_ = 0;
        refreshDiagnostics();
        diagnosticDialog_->open();
    });
    connect(diagnosticFix_, &QPushButton::clicked, this, [this] {
        diagnosticTabs_->setCurrentIndex(0);
        diagnosticDialog_->open();
        queueDiagnostic("diagnostic_start", "repair");
    });
    refreshDiagnostics();
#else
    layout->addWidget(trafficLabel_);
    sessionStatsLabel_->setVisible(QSettings().value("app/showDetailedStats", false).toBool());
    layout->addWidget(sessionStatsLabel_);
#endif
    profileList_ = new QListWidget;
#ifdef Q_OS_WIN
    profileList_->setStyleSheet(QStringLiteral("QListWidget { padding: 1px; border: 0; border-radius: 0; }"));
#else
    profileList_->setStyleSheet(QStringLiteral("QListWidget { padding: 1px; }"));
#endif
    profileList_->setFocusPolicy(Qt::StrongFocus);
    profileList_->setIconSize(QSize(26, 26));
    profileList_->installEventFilter(this);
    profileList_->viewport()->installEventFilter(this);
    profileGear_ = profileActionButton(profileList_->viewport(), QStringLiteral(":/icons/edit.xpm"), tr("Edit profile"));
    sourceRefresh_ = profileActionButton(profileList_->viewport(), QStringLiteral(":/icons/refresh.xpm"), tr("Refresh"));
    sourceOpen_ = profileActionButton(profileList_->viewport(), QStringLiteral(":/icons/open-list.xpm"), tr("Open list"));
    for (auto *action : {profileGear_, sourceRefresh_, sourceOpen_}) action->hide();
    profileList_->setItemDelegate(new ProfileRowDelegate(profileList_, {profileGear_, sourceRefresh_, sourceOpen_}));
    connect(profileGear_, &QToolButton::clicked, this, [this] { editProfile(profileList_->currentRow()); });
    connect(sourceRefresh_, &QToolButton::clicked, this, [this] { refreshSubscription(selectedSubscription()); });
    connect(sourceOpen_, &QToolButton::clicked, this, [this] { openSubscription(selectedSubscription()); });
    connect(qApp, &QApplication::focusChanged, profileList_, [this] { updateProfileActions(); });
    connect(profileList_->verticalScrollBar(), &QScrollBar::valueChanged, this, &MainWindow::updateProfileActions);
    connect(profileList_, &QListWidget::currentRowChanged, this, [this] {
        clearSSConf();
        nativeActions_.select({}, {}, {});
        updateProfileActions();
    });
    connect(profileList_, &QListWidget::itemSelectionChanged, this, [this] {
        updateProfileActions();
        updateConnectionButton();
    });
    connect(profileList_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        profileList_->setCurrentItem(item);
        toggleConnection();
    });
    for (const auto key : {Qt::Key_Return, Qt::Key_Enter}) {
        auto *activateProfile = new QShortcut(QKeySequence(key), profileList_);
        activateProfile->setContext(Qt::WidgetShortcut);
        connect(activateProfile, &QShortcut::activated, this, &MainWindow::toggleConnection);
    }
    auto *refreshSource = new QShortcut(QKeySequence(Qt::Key_F5), profileList_);
    refreshSource->setContext(Qt::WidgetShortcut);
    connect(refreshSource, &QShortcut::activated, this, [this] {
        if (const auto *item = profileList_->currentItem(); item && item->data(SubscriptionRole).isValid())
            refreshSubscription(item->data(SubscriptionRole).toInt());
    });
    auto *deleteProfile = new QShortcut(QKeySequence(Qt::Key_Delete), profileList_);
    deleteProfile->setContext(Qt::WidgetWithChildrenShortcut);
    connect(deleteProfile, &QShortcut::activated, this, &MainWindow::removeProfile);
    for (int delta : {-1, 1}) {
        auto *shortcut = new QShortcut(QKeySequence(delta < 0 ? Qt::SHIFT | Qt::Key_Up : Qt::SHIFT | Qt::Key_Down), profileList_);
        shortcut->setContext(Qt::WidgetWithChildrenShortcut);
        connect(shortcut, &QShortcut::activated, this, [this, delta] { moveProfile(delta); });
    }
    subscriptionList_ = new QListWidget;
    subscriptionList_->setItemDelegate(new ProfileRowDelegate(subscriptionList_));
    subscriptionList_->setStyleSheet(QStringLiteral("QListWidget { padding: 1px; border: 0; border-radius: 0; }"));
    subscriptionList_->setIconSize(profileList_->iconSize());
    profileLists_ = new QStackedWidget;
#ifdef Q_OS_WIN
    profileLists_->addWidget(new ProfileListFrame(profileList_));
#else
    profileLists_->addWidget(profileList_);
#endif
    subscriptionHeader_ = new SubscriptionHeader;
    profileLists_->addWidget(new ProfileListFrame(subscriptionList_, subscriptionHeader_));
    layout->addWidget(profileLists_, 1);
    auto *normalActions = new QWidget;
    auto *buttons = new QHBoxLayout(normalActions);
    buttons->setContentsMargins(0, 0, 0, 0);
    auto *add = new QPushButton(tr("+  Add profile"));
    auto *remove = new QPushButton(tr("Remove"));
    removeProfileButton_ = remove;
    remove->setEnabled(false);
    connectButton_ = new ConnectionButton(tr("Connect"));
    connectButton_->setObjectName("connectButton");
    connectionLabel_->setObjectName("connectionStatus");
    connectButton_->setProperty("mode", "connect");
    connectButton_->setEnabled(false);
    connect(add, &QPushButton::clicked, this, &MainWindow::addProfile);
    connect(remove, &QPushButton::clicked, this, &MainWindow::removeProfile);
    connect(connectButton_, &QPushButton::clicked, this, &MainWindow::toggleConnection);
    buttons->addWidget(add);
    buttons->addWidget(remove);
    openListButton_ = new QPushButton(tr("Open list"));
    openListButton_->hide();
    connect(openListButton_, &QPushButton::clicked, this, [this] { openSubscription(selectedSubscription()); });
    buttons->addWidget(openListButton_);
    buttons->addStretch();
    endpointPingRefresh_ = new EndpointPingButton(tr("Ping —"), normalActions);
    endpointPingRefresh_->setObjectName("endpointPingRefresh");
    endpointPingRefresh_->setLayoutDirection(Qt::RightToLeft);
    endpointPingRefresh_->setToolTip(tr("Measure ping"));
    endpointPingRefresh_->setAccessibleName(endpointPingRefresh_->toolTip());
    const int placeholderWidth = endpointPingRefresh_->sizeHint().width();
    endpointPingRefresh_->setText(tr("%1 ms").arg(99999));
    endpointPingRefresh_->setFixedWidth(qMax(placeholderWidth, endpointPingRefresh_->sizeHint().width()));
    endpointPingRefresh_->setText(tr("Ping —"));
    endpointPingRefresh_->hide();
    buttons->addWidget(endpointPingRefresh_, 0, Qt::AlignVCenter);
    endpointPingTimer_ = new QTimer(this);
    endpointPingTimer_->setTimerType(Qt::PreciseTimer);
    endpointPingTimer_->setInterval(30000);
    const auto refreshPing = [this] { syncEndpointPing(true); };
    connect(endpointPingTimer_, &QTimer::timeout, this, refreshPing);
    connect(endpointPingRefresh_, &QPushButton::clicked, this, refreshPing);
    buttons->addWidget(new ConnectionButtonContainer(connectButton_), 0, Qt::AlignVCenter);
    auto *nestedActions = new QWidget;
    auto *nestedButtons = new QHBoxLayout(nestedActions);
    nestedButtons->setContentsMargins(0, 0, 0, 0);
    auto *back = new QPushButton(tr("Back"));
    auto *subscriptionConnect = new ConnectionButton(tr("Connect"));
    subscriptionConnectButton_ = subscriptionConnect;
    subscriptionConnect->setObjectName("subscriptionConnectButton");
    subscriptionConnect->setProperty("mode", "connect");
    subscriptionConnect->setToolTip(tr("This build lacks the Core interface required to connect Xray JSON profiles."));
    subscriptionConnect->setEnabled(false);
    connect(subscriptionConnect, &QPushButton::clicked, this, &MainWindow::toggleConnection);
    nestedButtons->addWidget(back);
    nestedButtons->addStretch();
    auto *subscriptionConnectContainer = new ConnectionButtonContainer(subscriptionConnect);
    subscriptionConnectContainer->setToolTip(subscriptionConnect->toolTip());
    subscriptionConnect->setAttribute(Qt::WA_TransparentForMouseEvents);
    nestedButtons->addWidget(subscriptionConnectContainer, 0, Qt::AlignVCenter);
    profileActions_ = new QStackedWidget;
    profileActions_->addWidget(normalActions);
    profileActions_->addWidget(nestedActions);
    layout->addWidget(profileActions_);
    connect(back, &QPushButton::clicked, this, &MainWindow::closeSubscription);
    auto *backShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), subscriptionList_);
    backShortcut->setContext(Qt::WidgetShortcut);
    connect(backShortcut, &QShortcut::activated, this, &MainWindow::closeSubscription);
    const auto rememberSubscriptionEntry = [this](QListWidgetItem *item) {
        if (openSubscription_ < 0 || !item || !item->isSelected()) return;
        const int row = subscriptionList_->row(item);
        if (!subscriptions_[openSubscription_].diagnostics.value(row).isEmpty()) return;
        const int previous = subscriptions_[openSubscription_].selected;
        if (row == previous) return;
        auto sources = subscriptions_;
        sources[openSubscription_].selected = row;
        if (!saveSubscriptions(std::move(sources))) {
            const QSignalBlocker blocker(subscriptionList_);
            subscriptionList_->setCurrentRow(previous, QItemSelectionModel::ClearAndSelect);
        }
        updateConnectionButton();
    };
    connect(subscriptionList_, &QListWidget::itemClicked, this, rememberSubscriptionEntry);
    connect(subscriptionList_, &QListWidget::itemSelectionChanged, this, [this, rememberSubscriptionEntry] {
        const auto selection = subscriptionList_->selectedItems();
        if (!selection.isEmpty()) rememberSubscriptionEntry(selection.first());
        updateConnectedProfileSelection();
    });
    nativeStatusLabel_ = new QLabel;
    nativeStatusLabel_->setTextFormat(Qt::PlainText);
    nativeStatusLabel_->setWordWrap(true);
    nativeStatusLabel_->hide();
    layout->addWidget(nativeStatusLabel_);
    return page;
}

QWidget *MainWindow::settingsPage() {
    auto *page = new QWidget;
    auto *outer = new QVBoxLayout(page);
    outer->setContentsMargins(18, 16, 18, 16);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *content = new QWidget;
    auto *layout = new QVBoxLayout(content);
    scroll->setWidget(content);
    // QScrollArea::setWidget() fills the content with the palette's Window
    // colour. The page background comes from the style sheet instead, and the
    // Linux system theme leaves the palette untouched, so keep both transparent.
    content->setAutoFillBackground(false);
    scroll->viewport()->setAutoFillBackground(false);
    outer->addWidget(scroll, 1);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    auto *title = new QLabel(tr("Settings"));
    title->setStyleSheet("font-size: 17px; font-weight: 700");
    // Databases are shared by every profile, so the action belongs to the page, not to a preference group.
    auto *databases = new QPushButton(tr("Country and site databases"));
    databases->setObjectName("settingsGeoData");
    databases->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    connect(databases, &QPushButton::clicked, this, [this] {
        manageSharedGeoData(this, validationExecutable_, {}, {});
    });
    auto *header = new QHBoxLayout;
    header->setSpacing(10);
    header->addWidget(title);
    header->addStretch();
    header->addWidget(databases);
    layout->addLayout(header);

    auto *hint = new QLabel(tr("Application behavior, automatic connection, and Bimeron maintenance."));
    hint->setObjectName("sectionHint");
    layout->addWidget(hint);

    auto *generalCard = new QFrame;
    generalCard->setObjectName("settingsCard");
    auto *general = new QVBoxLayout(generalCard);
    general->setContentsMargins(14, 12, 14, 12);
    general->setSpacing(7);
    auto *generalTitle = new QLabel(tr("Application"));
    generalTitle->setObjectName("sectionTitle");
    general->addWidget(generalTitle);
    const auto addDivider = [general] {
        auto *divider = new QFrame;
        divider->setObjectName("settingsDivider");
        divider->setFixedHeight(1);
        general->addSpacing(4);
        general->addWidget(divider);
        general->addSpacing(4);
    };
    auto *themeRow = new QHBoxLayout;
    auto *themeLabel = new QLabel(tr("Theme"));
    auto *theme = new HiDpiComboBox;
    theme->setMinimumWidth(125);
    theme->addItem(tr("System"), QStringLiteral("system"));
    theme->addItem(tr("Light"), QStringLiteral("light"));
    theme->addItem(tr("Dark"), QStringLiteral("dark"));
    const QString selectedTheme = QSettings().value("app/theme", "system").toString();
    theme->setCurrentIndex(qMax(0, theme->findData(selectedTheme)));
    themeRow->addWidget(themeLabel);
    themeRow->addStretch();
    themeRow->addWidget(theme);
    general->addLayout(themeRow);
    connect(theme, &QComboBox::currentIndexChanged, this, [this, theme](int index) {
        QSettings settings;
        const bool hadOverride = settings.contains("app/theme");
        const QString previousTheme = settings.value("app/theme", "system").toString();
        const QString nextTheme = theme->itemData(index).toString();
        if (nextTheme == previousTheme) return;
        settings.setValue("app/theme", nextTheme);
        settings.sync();
        QMessageBox prompt(QMessageBox::Information, tr("Change theme"),
            tr("Restart Bimeron to apply the new theme."), QMessageBox::NoButton, this);
        auto *restart = prompt.addButton(tr("Restart"), QMessageBox::AcceptRole);
        prompt.addButton(tr("Cancel"), QMessageBox::RejectRole);
        prompt.exec();
        if (prompt.clickedButton() == restart) {
            restartApplication();
            return;
        }
        if (hadOverride) settings.setValue("app/theme", previousTheme);
        else settings.remove("app/theme");
        const QSignalBlocker blocker(theme);
        theme->setCurrentIndex(theme->findData(previousTheme));
    });
    auto *languageRow = new QHBoxLayout;
    auto *languageLabel = new QLabel(tr("Language"));
    auto *language = new HiDpiComboBox;
    language->setMinimumWidth(125);
#ifdef Q_OS_LINUX
    language->setStyleSheet(QStringLiteral("QComboBox { combobox-popup: 0; }"));
#endif
    language->addItem(QStringLiteral("English"), QStringLiteral("en"));
    language->addItem(QStringLiteral("Русский"), QStringLiteral("ru"));
    QString selectedLanguage = QSettings().value("app/language").toString();
    if (selectedLanguage.isEmpty())
        selectedLanguage = QLocale::system().language() == QLocale(QStringLiteral("ru")).language() ? "ru" : "en";
    language->setCurrentIndex(language->findData(selectedLanguage));
    languageRow->addWidget(languageLabel);
    languageRow->addStretch();
    languageRow->addWidget(language);
    general->addLayout(languageRow);
    connect(language, &QComboBox::currentIndexChanged, this, [this, language](int index) {
        QSettings settings;
        const bool hadOverride = settings.contains("app/language");
        const QString previousLanguage = hadOverride ? settings.value("app/language").toString()
            : (QLocale::system().language() == QLocale(QStringLiteral("ru")).language() ? "ru" : "en");
        const QString nextLanguage = language->itemData(index).toString();
        if (nextLanguage == previousLanguage) return;
        settings.setValue("app/language", nextLanguage);
        settings.sync();

        QMessageBox prompt(QMessageBox::Information, tr("Change language"),
            tr("Restart Bimeron to apply the new language."), QMessageBox::NoButton, this);
        auto *restart = prompt.addButton(tr("Restart"), QMessageBox::AcceptRole);
        prompt.addButton(tr("Cancel"), QMessageBox::RejectRole);
        prompt.exec();
        if (prompt.clickedButton() == restart) {
            restartApplication();
            return;
        }

        if (hadOverride) settings.setValue("app/language", previousLanguage);
        else settings.remove("app/language");
        const QSignalBlocker blocker(language);
        language->setCurrentIndex(language->findData(previousLanguage));
    });
    addDivider();
    auto *stopOnExit = new HiDpiCheckBox(tr("Disconnect and stop core when quitting"));
    stopOnExit->setChecked(QSettings().value("app/stopCoreOnExit", false).toBool());
    connect(stopOnExit, &QCheckBox::toggled, this, [](bool checked) {
        QSettings().setValue("app/stopCoreOnExit", checked);
    });
    general->addWidget(stopOnExit);
    auto *notifications = new HiDpiCheckBox(tr("Show system notifications"));
    notifications->setChecked(QSettings().value("app/notifications", true).toBool());
    connect(notifications, &QCheckBox::toggled, this, [](bool checked) { QSettings().setValue("app/notifications", checked); });
    general->addWidget(notifications);
#ifndef Q_OS_WIN
    auto *detailedStats = new HiDpiCheckBox(tr("Show detailed connection statistics"));
    detailedStats->setChecked(QSettings().value("app/showDetailedStats", false).toBool());
    connect(detailedStats, &QCheckBox::toggled, this, [this](bool checked) {
        QSettings().setValue("app/showDetailedStats", checked);
        sessionStatsLabel_->setVisible(checked);
    });
    general->addWidget(detailedStats);
#endif
    addDivider();
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
#ifdef Q_OS_WIN
    QSettings runKey("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run", QSettings::NativeFormat);
    auto *startOnLogin = new HiDpiCheckBox(tr("Start Bimeron with Windows"));
    startOnLogin->setChecked(runKey.contains("Bimeron"));
#else
    const QString autostartPath = QDir(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation))
        .filePath(QStringLiteral("autostart/bimeron.desktop"));
    QFile existingAutostart(autostartPath);
    if (existingAutostart.open(QIODevice::ReadOnly)) {
        const QByteArray entry = existingAutostart.readAll();
        if (entry.startsWith("[Desktop Entry]\nType=Application\nName=Bimeron\nExec=")
            && !entry.contains("--autostart"))
            applyStartupSetting(true);
    }
    auto *startOnLogin = new HiDpiCheckBox(tr("Start Bimeron with Linux"));
    startOnLogin->setChecked(QFileInfo::exists(autostartPath));
#endif
    connect(startOnLogin, &QCheckBox::toggled, this, &MainWindow::applyStartupSetting);
    general->addWidget(startOnLogin);
#endif
    // One selector replaces the former checkbox plus disabled profile list. Only explicit
    // user activation writes settings; refreshProfiles() repopulates it without side effects.
    auto *autoConnectLabel = new QLabel(tr("Auto-connect"));
    autoConnectHint_ = new QLabel;
    autoConnectHint_->setObjectName("sectionHint");
    autoConnectHint_->setWordWrap(true);
    autoConnectProfile_ = new HiDpiComboBox;
    autoConnectLabel->setBuddy(autoConnectProfile_);
    autoConnectProfile_->setObjectName("settingsAutoConnect");
    autoConnectProfile_->setAccessibleName(tr("Auto-connect"));
    autoConnectProfile_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    autoConnectProfile_->setMinimumContentsLength(18);
    autoConnectProfile_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    connect(autoConnectProfile_, &QComboBox::activated, this, &MainWindow::chooseAutoConnect);
    auto *autoConnectText = new QVBoxLayout;
    autoConnectText->setSpacing(1);
    autoConnectText->addWidget(autoConnectLabel);
    autoConnectText->addWidget(autoConnectHint_);
    auto *autoConnectRow = new QHBoxLayout;
    autoConnectRow->setSpacing(16);
    autoConnectRow->addLayout(autoConnectText, 1);
    autoConnectRow->addWidget(autoConnectProfile_, 0, Qt::AlignVCenter);
    general->addLayout(autoConnectRow);
    populateAutoConnectSelector();
    layout->addWidget(generalCard);

#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    auto *serviceCard = new QFrame;
    serviceCard->setObjectName("settingsCard");
    auto *service = new QVBoxLayout(serviceCard);
    service->setContentsMargins(14, 12, 14, 12);
    service->setSpacing(8);
    auto *serviceHeader = new QHBoxLayout;
    auto *serviceTitle = new QLabel(tr("Bimeron service"));
    serviceTitle->setObjectName("sectionTitle");
    serviceStatusLabel_ = new QLabel(tr("Checking…"));
    serviceStatusLabel_->setObjectName("sectionHint");
    serviceHeader->addWidget(serviceTitle);
    serviceHeader->addStretch();
    serviceHeader->addWidget(serviceStatusLabel_);
    service->addLayout(serviceHeader);
    auto *manage = new QPushButton(tr("Open"));
    manage->setObjectName("openCoreManagement");
    serviceHeader->addWidget(manage);
    connect(manage, &QPushButton::clicked, this, &MainWindow::openCoreManagement);
#ifdef Q_OS_WIN
    auto *wintunGroup = new QGroupBox(tr("TUN adapter creation"));
    wintunGroup->setObjectName("settingsWintunMode");
    auto *wintunLayout = new QVBoxLayout(wintunGroup);
    wintunModeButtons_ = new QButtonGroup(wintunGroup);
    const auto addMode = [&](const QString &mode, const QString &title, const QString &description) {
        auto *button = new QRadioButton(title, wintunGroup);
        button->setObjectName(mode);
        button->setAccessibleDescription(description);
        wintunModeButtons_->addButton(button);
        wintunLayout->addWidget(button);

        auto *hint = new QLabel(description, wintunGroup);
        hint->setObjectName("sectionHint");
        hint->setWordWrap(true);
        hint->setIndent(button->style()->pixelMetric(QStyle::PM_ExclusiveIndicatorWidth, nullptr, button)
            + button->style()->pixelMetric(QStyle::PM_RadioButtonLabelSpacing, nullptr, button));
        wintunLayout->addWidget(hint);
    };
    addMode("precreate", tr("At service startup"),
        tr("Creates the adapter when the service starts and reuses it when switching profiles."));
    addMode("first_connect", tr("On first connection"),
        tr("Creates the adapter on the first connection and reuses it when switching profiles."));
    addMode("per_connect", tr("On every connection"),
        tr("Creates the adapter for each connection and removes it on disconnect."));
    wintunModeHint_ = new QLabel;
    wintunModeHint_->setObjectName("sectionHint");
    wintunModeHint_->setWordWrap(true);
    wintunLayout->addWidget(wintunModeHint_);
    service->addWidget(wintunGroup);
    connect(wintunModeButtons_, &QButtonGroup::buttonClicked, this, [this](QAbstractButton *button) {
        // Keep keyboard focus in the group while Core acknowledges the first choice.
        if (!pendingWintunMode_.isEmpty()) {
            renderWintunMode();
            return;
        }
        const QString mode = button->objectName();
        if (mode == wintunMode_) return;
        pendingWintunMode_ = mode;
        wintunModeSaveFailed_ = false;
        renderWintunMode();
        poll();
    });
    renderWintunMode();
    wintunResetStatus_ = new WintunResetStatusLabel;
    wintunResetStatus_->setObjectName("sectionHint");
    wintunResetButton_ = new QPushButton(tr("Reset TUN adapter"));
    wintunResetButton_->setObjectName("settingsWintunReset");
    auto *resetRow = new QHBoxLayout;
    resetRow->addWidget(wintunResetStatus_, 1);
    resetRow->addWidget(wintunResetButton_);
    service->addLayout(resetRow);
    connect(wintunResetButton_, &QPushButton::clicked, this, [this] { requestWintunReset(this); });
    renderWintunReset();
#endif
    layout->addWidget(serviceCard);
    coreManagement_ = new QDialog(this);
    coreManagement_->setWindowTitle(tr("Bimeron service"));
    coreManagement_->setModal(true);
    new WindowPlacement::KeepFrameOnScreen(coreManagement_, this);
    auto *dialogLayout = new QVBoxLayout(coreManagement_);
    dialogLayout->setContentsMargins(18, 16, 18, 16);
    dialogLayout->setSpacing(12);
    dialogLayout->setSizeConstraint(QLayout::SetFixedSize);
    auto *dialogContent = new QWidget;
    dialogContent->setFixedWidth(424);
    service = new QVBoxLayout(dialogContent);
    service->setContentsMargins(0, 0, 0, 0);
    service->setSpacing(12);
    dialogLayout->addWidget(dialogContent);
    coreManagementTitle_ = new QLabel;
    coreManagementTitle_->setObjectName("sectionTitle");
    coreManagementTitle_->setWordWrap(true);
    service->addWidget(coreManagementTitle_);
    settingsAvailability_ = new QLabel;
    settingsAvailability_->setWordWrap(true);
    settingsAvailability_->setTextFormat(Qt::PlainText);
    service->addWidget(settingsAvailability_);
#ifdef Q_OS_WIN
    auto *recoveryLinkRow = new QHBoxLayout;
    recoveryLinkRow->setObjectName("coreManagementRecoveryLink");
    recoveryLinkRow->addStretch();
    service->addLayout(recoveryLinkRow);
#endif
    auto *repairProgress = managedProgressBar();
    repairProgress->setObjectName("repairProgress");
    repairProgress->hide();
    service->addWidget(repairProgress);
    settingsRetry_ = new QPushButton(tr("Retry core check"));
    settingsRetry_->setObjectName("connectButton");
    settingsRetry_->setProperty("mode", "connect");

    interruptedRecoveryButton_ = new QPushButton(tr("Restore system backend"));
    interruptedRecoveryButton_->hide();
    service->addWidget(interruptedRecoveryButton_);
    connect(interruptedRecoveryButton_, &QPushButton::clicked, this, [this] {
        if (!development_->busy() && !serviceCommandProcess_ && !linuxServiceProcess_ && !coreUpdateCommand_)
        {
            verifyInterruptedRecovery_ = development_->recoveryRestoresRunning();
            development_->recoverInterrupted();
        }
    });
    connect(settingsRetry_, &QPushButton::clicked, this, [this] {
#ifdef Q_OS_WIN
        if (settingsRetry_->property("plainServiceStart").toBool()) { requestServiceStart(); return; }
#endif
        startRepairSession();
    });
    repairFindings_ = new QLabel;
    repairFindings_->setWordWrap(true);
    repairFindings_->setTextFormat(Qt::PlainText);
    repairFindings_->setStyleSheet(themedStyle("QLabel { color: #152238; background: #f7f9fc; border-radius: 9px; padding: 12px; }"));
    repairRefresh_ = new QPushButton(tr("Refresh diagnostics"));
    repairRefresh_->setToolTip(tr("Check application components, service state and service response."));
    connect(repairRefresh_, &QPushButton::clicked, this, &MainWindow::retryCoreAvailability);
    repairRefresh_->hide();
    auto *details = new QPushButton;
    details->setObjectName("coreManagementDetailsToggle");
    details->setText(tr("Details"));
    details->setCheckable(true);
    auto *advanced = new QWidget;
    auto *advancedLayout = new QVBoxLayout(advanced);
    advancedLayout->setContentsMargins(0, 0, 0, 0);
    advancedLayout->setSpacing(12);
    service->addWidget(advanced);
    advanced->hide();
    advancedLayout->addWidget(repairFindings_);
    connect(details, &QPushButton::toggled, advanced, &QWidget::setVisible);
    connect(details, &QPushButton::toggled, details, [details](bool open) { details->setText(open ? tr("Hide details") : tr("Details")); });
    coreManagementDetails_ = new QLabel;
    coreManagementDetails_->setWordWrap(true);
    coreManagementDetails_->setTextFormat(Qt::PlainText);
    advancedLayout->addWidget(coreManagementDetails_);
    auto *saveReport = new QPushButton(tr("Save diagnostic report"));
    connect(saveReport, &QPushButton::clicked, this, &MainWindow::saveRepairReport);
    advancedLayout->addWidget(saveReport);
    // Keep legacy settings controls out of the repair surface. The repair
    // controller, rather than individual service commands, owns this workflow.
    auto *legacyManagement = new QWidget(coreManagement_);
    legacyManagement->hide();
    auto *managementLayout = new QVBoxLayout(legacyManagement);
    auto *serviceButtons = new QHBoxLayout;
    serviceInstallButton_ = new QPushButton(tr("Install"));
    serviceAutomaticCheck_ = new HiDpiCheckBox(tr("Start the service at system boot"));
    serviceAutomaticCheck_->setChecked(true);
    serviceStartButton_ = new QPushButton(tr("Start"));
    serviceStopButton_ = new QPushButton(tr("Stop"));
    serviceUpdateButton_ = new QPushButton(tr("Check for core update"));
    serviceUninstallButton_ = new QPushButton(tr("Remove"));
    for (auto *button : {serviceInstallButton_, serviceStartButton_, serviceStopButton_, serviceUpdateButton_, serviceUninstallButton_})
        button->hide();
    serviceAutomaticCheck_->hide();
    connect(serviceInstallButton_, &QPushButton::clicked, this, [this] {
        QStringList command{"service", "install"};
        if (serviceAutomaticCheck_->isChecked()) command << "-automatic";
#ifdef Q_OS_LINUX
        command << "-owner" << QString::number(getuid());
#endif
        startServiceAfterInstall_ = true;
        if (!runServiceCommand(command, tr("Installing service"))) startServiceAfterInstall_ = false;
    });
    connect(serviceStartButton_, &QPushButton::clicked, this, &MainWindow::requestServiceStart);
    connect(serviceStopButton_, &QPushButton::clicked, this, [this] { runServiceCommand({"service", "stop"}, tr("Stopping service")); });
    connect(serviceUpdateButton_, &QPushButton::clicked, this, [this] {
        // A postponed update installs directly, without downloading it again.
        if (updater_.hasStaged()) offerCoreUpdate();
        else checkCoreUpdate();
    });
    connect(serviceUninstallButton_, &QPushButton::clicked, this, [this] {
        if (QMessageBox::warning(this, tr("Remove service"), tr("The service must be stopped before removal. Remove the installed service and its files?"),
            QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Ok)
            runServiceCommand({"service", "uninstall"}, tr("Removing service"));
    });
    for (auto *button : {serviceInstallButton_, serviceStartButton_, serviceStopButton_, serviceUpdateButton_, serviceUninstallButton_}) serviceButtons->addWidget(button);
    serviceButtons->addStretch();
    managementLayout->addLayout(serviceButtons);
    coreUpdateLabel_ = new QLabel(updater_.available() ? tr("Core updates have not been checked") : tr("Signed updates are not available yet"));
    coreUpdateLabel_->setObjectName("sectionHint");
    coreUpdateLabel_->setWordWrap(true);
    managementLayout->addWidget(coreUpdateLabel_);
    connect(&updater_, &CoreUpdater::statusChanged, coreUpdateLabel_, &QLabel::setText);
    connect(&updater_, &CoreUpdater::ready, this, &MainWindow::offerCoreUpdate);
    connect(&updater_, &CoreUpdater::stagedChanged, this, [this] {
        serviceUpdateButton_->setText(updater_.hasStaged() ? tr("Install Core %1").arg(updater_.stagedVersion())
                                                           : tr("Check for core update"));
    });
    QSettings().remove("app/coreBetaUpdates");
    betaUpdatesCheck_ = new HiDpiCheckBox(tr("Include beta core updates"));
    connect(betaUpdatesCheck_, &QCheckBox::toggled, this, [this](bool on) { updater_.applyBetaSetting(on); });
    managementLayout->addWidget(betaUpdatesCheck_);
    coreUpdateLabel_->hide();
    betaUpdatesCheck_->hide();
    managementLayout->addWidget(serviceAutomaticCheck_);
#ifdef Q_OS_WIN
    serviceRecoveryButton_ = new QPushButton(tr("Network recovery"));
#else
    serviceRecoveryButton_ = new QPushButton(tr("Emergency network recovery"));
#endif
    serviceRecoveryButton_->hide();
    connect(serviceRecoveryButton_, &QPushButton::clicked, this, &MainWindow::recoverNetwork);
#ifndef Q_OS_WIN
    serviceRecoveryButton_->setObjectName("dangerButton");
    managementLayout->addWidget(serviceRecoveryButton_);
#endif
    auto *close = new QPushButton(tr("Close"));
    coreManagementClose_ = close;
    connect(close, &QPushButton::clicked, this, [this] {
        coreManagement_->reject();
    });
#ifdef Q_OS_WIN
    class ServiceActions final : public QWidget {
    public:
        ServiceActions(QPushButton *details, QPushButton *recover, QPushButton *close, QPushButton *action) {
            setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            layout_ = new QBoxLayout(QBoxLayout::LeftToRight, this);
            layout_->setContentsMargins(0, 0, 0, 0);
            left_->setObjectName("coreManagementLeftActions");
            left_->addWidget(details);
            left_->addWidget(recover);
            left_->addStretch();
            right_->addStretch();
            right_->addWidget(close);
            right_->addWidget(action);
            layout_->addLayout(left_);
            layout_->addLayout(right_);
        }

    protected:
        bool event(QEvent *event) override {
            if (event->type() == QEvent::LayoutRequest || event->type() == QEvent::Resize) {
                const bool wrap = width() < left_->sizeHint().width() + right_->sizeHint().width() + layout_->spacing();
                layout_->setDirection(wrap ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
            }
            return QWidget::event(event);
        }

    private:
        QBoxLayout *layout_ = nullptr;
        QHBoxLayout *left_ = new QHBoxLayout;
        QHBoxLayout *right_ = new QHBoxLayout;
    };
    dialogLayout->addWidget(new ServiceActions(details, serviceRecoveryButton_, close, settingsRetry_));
    QWidget::setTabOrder(details, serviceRecoveryButton_);
    QWidget::setTabOrder(serviceRecoveryButton_, close);
    QWidget::setTabOrder(close, settingsRetry_);
#else
    auto *dialogActions = new QHBoxLayout;
    dialogActions->addWidget(details);
    dialogActions->addStretch();
    dialogActions->addWidget(close);
    dialogActions->addWidget(settingsRetry_);
    dialogLayout->addLayout(dialogActions);
#endif
    QTimer::singleShot(0, this, &MainWindow::refreshServiceStatus);
#endif
    layout->addStretch();

    auto *footer = new QHBoxLayout;
    auto *diagnostics = new QPushButton(tr("Save diagnostic report"));
    connect(diagnostics, &QPushButton::clicked, this, &MainWindow::saveDiagnostics);
    auto *quit = new QPushButton(tr("Quit Bimeron"));
    quit->setObjectName("dangerButton");
    connect(quit, &QPushButton::clicked, this, &MainWindow::requestShutdown);
    footer->addWidget(diagnostics);
    footer->addStretch();
    footer->addWidget(quit);
    outer->addLayout(footer);
    return page;
}

QWidget *MainWindow::logPage() {
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(18, 16, 18, 16);
    auto *title = new QLabel(tr("Log"));
    title->setStyleSheet("font-size: 17px; font-weight: 700");
    layout->addWidget(title);
    auto *keepPrevious = new HiDpiCheckBox(tr("Keep previous entries"));
    keepPrevious->setChecked(QSettings().value("logs/keepPrevious", true).toBool());
    connect(keepPrevious, &QCheckBox::toggled, this, [](bool checked) {
        QSettings().setValue("logs/keepPrevious", checked);
    });
    layout->addWidget(keepPrevious);
    log_ = new QTextEdit;
    log_->setObjectName("journalLog");
    log_->setReadOnly(true);
    layout->addWidget(log_);
    auto *logButtons = new QHBoxLayout;
    auto *save = new QPushButton(tr("Save log"));
    auto *clear = new QPushButton(tr("Clear"));
    const auto updateLogActions = [this, save, clear] {
        const bool hasEntries = !log_->document()->isEmpty();
        save->setEnabled(hasEntries);
        clear->setEnabled(hasEntries);
    };
    connect(log_, &QTextEdit::textChanged, this, updateLogActions);
    updateLogActions();
    connect(save, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getSaveFileName(this, tr("Save log"), QDir::homePath() + "/bimeron.log", tr("Text (*.log *.txt)"));
        if (path.isEmpty()) return;
        QSaveFile file(path);
        const QByteArray data = log_->toPlainText().toUtf8();
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
            QMessageBox::warning(this, tr("Log"), tr("Failed to save the log: %1").arg(file.errorString()));
    });
    connect(clear, &QPushButton::clicked, log_, &QTextEdit::clear);
    logButtons->addWidget(save);
    logButtons->addWidget(clear);
    logButtons->addStretch();
    layout->addLayout(logButtons);
    return page;
}

QWidget *MainWindow::aboutPage() {
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(18, 16, 18, 16);
    auto *title = new QLabel(tr("About"));
    title->setStyleSheet("font-size: 17px; font-weight: 700");
    layout->addWidget(title);
    desktopVersionLabel_ = new QLabel(tr("Bimeron Desktop %1").arg(BIMERON_GUI_VERSION));
    desktopVersionLabel_->setObjectName("desktopVersion");
    desktopVersionLabel_->installEventFilter(this);
    layout->addWidget(desktopVersionLabel_);
    coreVersionLabel_ = new QLabel(tr("Core: unknown"));
    layout->addWidget(coreVersionLabel_);
    if (serviceUpdateButton_) layout->addWidget(serviceUpdateButton_);
    if (coreUpdateLabel_) layout->addWidget(coreUpdateLabel_);
    if (betaUpdatesCheck_) layout->addWidget(betaUpdatesCheck_);
    // Bimeron ships these third-party databases; credit the author and license.
    auto *geoData = new QLabel(tr("Country and site databases: %1, GPL-3.0")
        .arg(QStringLiteral("<a href=\"https://github.com/Loyalsoldier/v2ray-rules-dat\">Loyalsoldier/v2ray-rules-dat</a>")));
    geoData->setObjectName("geoDataAttribution");
    geoData->setOpenExternalLinks(true);
    geoData->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
    geoData->setWordWrap(true);
    layout->addWidget(geoData);
    layout->addStretch();
    return page;
}

ProfileConnectionInfo MainWindow::profileInfo(int row) const {
    if (row < 0 || row >= profiles_.size()) return {};
    QFile file(profiles_[row].path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    return ProfileStore::connectionInfo(QString::fromUtf8(file.read(64 * 1024)));
}

bool MainWindow::activeProxyMode() const {
    if (sessionMode_ == "proxy" || sessionMode_ == "vpn") return sessionMode_ == "proxy";
    for (int row = 0; row < profiles_.size(); ++row)
        if (profiles_[row].id == activeProfileId_)
            return profileInfo(row).interfaceMode == "proxy";
    return lastProxyMode_;
}

QString MainWindow::profileDetail(int row, const ProfileConnectionInfo &info) const {
    const QString interfaceName = info.interfaceMode == "proxy" ? tr("Local SOCKS5") : tr("System VPN");
    if (info.backend == ProfileConnectionInfo::Backend::NativeIKEv2) return tr("Native IKEv2 unavailable");
    if (!info.connectable) return tr("Unknown protocol");
    if (info.keyFile.isEmpty()) return QString("%1 → %2").arg(info.protocol, interfaceName);
    const QString wireGuard = wireGuardLabel(row);
    if (!wireGuard.isEmpty()) return QString("%1 → %2").arg(wireGuard, interfaceName);
    return QString("%1%2").arg(profiles_[row].id == activeProfileId_ && state_ == "connected" && !activeFileProtocol_.isEmpty()
        ? activeFileProtocol_ + QStringLiteral(" → ") : QString(), interfaceName);
}

// Reads the key file of a profile when Core identifies it as WireGuard/AmneziaWG.
bool MainWindow::readWireGuard(const QString &profilePath, const QString &profileText, QByteArray *data, bool *definitive) const {
    bool probed = true;
    const bool result = probeWireGuard(validationExecutable_, profilePath, profileText, data, &probed);
    if (definitive) *definitive = probed;
    return result;
}

// Thread-safe: touches no MainWindow state.
bool MainWindow::probeWireGuard(const QString &executable, const QString &profilePath, const QString &profileText,
                                QByteArray *data, bool *definitive) {
    *definitive = true;
    const QString reference = ProfileStore::keyFileReference(profileText);
    if (reference.isEmpty() || !ProfileStore::readKeyFile(profilePath, reference, data)) return false;
    bool probed = true;
    if (!WireGuardCore::cliSupported(executable, &probed)) {
        *definitive = probed;
        return false;
    }
    const auto detected = WireGuardCore::detect(executable, ProfileStore::keyFileText(*data));
    *definitive = detected.definitive;
    return detected.answered() && detected.format() == "wireguard";
}

void MainWindow::finishWireGuardProbe(const QString &identity, const QString &label, bool definitive) {
    wireGuardProbes_.remove(identity);
    // A transient bridge failure is not remembered as "not WireGuard"; retry later.
    if (definitive) wireGuardLabels_.insert(identity, label);
    else wireGuardRetryAt_.insert(identity, QDateTime::currentMSecsSinceEpoch() + 30000);
    // Batch completions: one list refresh for any number of finished probes.
    if (!profileList_ || wireGuardRefreshQueued_) return;
    wireGuardRefreshQueued_ = true;
    QTimer::singleShot(200, this, [this] {
        wireGuardRefreshQueued_ = false;
        updateProfileAppearance();
    });
}

QString MainWindow::wireGuardLabel(int row) const {
    if (row < 0 || row >= profiles_.size()) return {};
    QFile profile(profiles_[row].path);
    if (!profile.open(QIODevice::ReadOnly)) return {};
    const QString text = QString::fromUtf8(profile.read(64 * 1024 + 1));
    const QString reference = ProfileStore::keyFileReference(text);
    if (reference.isEmpty()) return {};
    const QString keyPath = ProfileStore::keyFilePath(profiles_[row].path, reference);
    if (!ProfileStore::localRegularFile(keyPath)) return {};
    const QFileInfo key(keyPath), core(validationExecutable_);
    const QString identity = key.absoluteFilePath() + '\n' + QString::number(key.size()) + '\n'
        + QString::number(key.lastModified().toMSecsSinceEpoch()) + '\n' + core.absoluteFilePath() + '\n'
        + QString::number(core.size()) + '\n' + QString::number(core.lastModified().toMSecsSinceEpoch());
    if (wireGuardLabels_.contains(identity)) return wireGuardLabels_.value(identity);
    // Probing runs Core processes, which may stall; never block list rendering on it.
    if (wireGuardProbes_.contains(identity) || wireGuardRetryAt_.value(identity) > QDateTime::currentMSecsSinceEpoch()) return {};
    wireGuardProbes_.insert(identity);
    QPointer<MainWindow> self(const_cast<MainWindow *>(this));
    const QString executable = validationExecutable_, profilePath = profiles_[row].path;
    QThreadPool::globalInstance()->start([self, identity, executable, profilePath, text] {
        QByteArray data;
        QString label;
        bool definitive = true;
        if (probeWireGuard(executable, profilePath, text, &data, &definitive)) {
            const auto inspected = WireGuardCore::inspect(executable, ProfileStore::keyFileText(data));
            label = inspected.answered() ? WireGuardCore::protocolLabel(inspected.object) : QStringLiteral("WireGuard");
            definitive = definitive && inspected.answered();
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, identity, label, definitive] {
            if (self) self->finishWireGuardProbe(identity, label, definitive);
        }, Qt::QueuedConnection);
    });
    return {};
}

QString MainWindow::describeProblems(const QList<CoreProblem> &problems) const {
    const CoreErrorCatalog catalog = errorCatalog();
    QStringList lines;
    for (const auto &problem : problems) lines << describeCoreProblem(problem, catalog, coreFieldLabel(problem));
    return lines.isEmpty() ? tr("Core rejected the configuration. Check the key and profile settings.") : lines.join('\n');
}

QString MainWindow::wireGuardTemplate(const QString &name) {
    QString safeName = name.trimmed().left(128);
    safeName.remove(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f]")));
    // The File value is replaced with the stored key file name; Core reads the
    // tunnel settings from that file. DNS and MTU are omitted on purpose: the
    // WireGuard DNS applies while the profile sets none.
    return QStringLiteral("[Profile]\nVersion = 1\nName = %1\n\n[AccessKey]\nFile = wireguard.conf\n\n[Interface]\nMode = vpn\n\n[Routing]\nDefault = proxy\n")
        .arg(ProfileTextEdit::encode(safeName));
}

// Validates a pair as Core will read it: the profile references a protected
// draft of the WG/AWG text beside it. Both drafts are removed afterwards.
bool MainWindow::validatePair(const QString &profileText, const QString &wireGuardText, const QString &directory,
                              const QString &profilePath, const QString &draftDirectory, CoreFailure *failure, QString *preparedProfile) const {
    CoreFailure local;
    if (!failure) failure = &local;
    QString *error = &failure->text;
    if (!draftDirectory.isEmpty()
        && !ProfileStore::importReferencesSafe(ProfileTextEdit::field(profileText, "AccessKey", "File", {}).toUtf8(), error))
        return false;
    // Core accepts URI-backed File profiles too; a pair must hold a WireGuard file.
    const auto detected = WireGuardCore::detect(validationExecutable_, wireGuardText);
    if (!detected.answered()) { *error = detected.error; return false; }
    if (detected.format() != "wireguard") {
        *error = tr("The WG/AWG config is not a WireGuard or AmneziaWG configuration.");
        failure->problems = detected.problems;
        return false;
    }
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString keyName = QStringLiteral(".bimeron-validate-%1.wg.conf").arg(id);
    const QString keyPath = QDir(directory).filePath(keyName);
    const QString draftPath = QDir(directory).filePath(QStringLiteral(".bimeron-validate-%1.conf").arg(id));
    if (!ProfileStore::writeConfig(keyPath, wireGuardText.toUtf8(), error)) return false;
    QStringList skipped;
    const QString prepared = GeoDataSelection::materialize(profileText, profilePath, validationExecutable_,
        GeoDataSelection::instance()->paths(), error, draftDirectory, &skipped, keyName);
    if (error->isEmpty()) *error = routingCompatibilityError(prepared, capabilities_);
    bool valid = error->isEmpty();
    if (valid) {
        const QString draft = ProfileTextEdit::field(GeoDataSelection::withoutRules(prepared, skipped), "AccessKey", "File", keyName);
        valid = ProfileStore::writeConfig(draftPath, draft.toUtf8(), error) && validateConfig(draftPath, failure);
    }
    // Remove both drafts independently: the key draft holds the private key.
    const bool profileRemoved = !QFileInfo::exists(draftPath) || QFile::remove(draftPath);
    const bool keyRemoved = !QFileInfo::exists(keyPath) || QFile::remove(keyPath);
    const bool removed = profileRemoved && keyRemoved;
    if (!removed) {
        failure->problems.clear();
        *error = tr("Cannot remove the protected validation draft; the original profile was retained.");
        return false;
    }
    if (valid && preparedProfile) *preparedProfile = prepared;
    return valid;
}

bool MainWindow::importWireGuard(const QString &profileText, const QString &wireGuardText, QWidget *parent) {
    QTemporaryDir directory;
    if (!directory.isValid()) { QMessageBox::warning(parent, tr("Import failed"), tr("Cannot create a protected import draft directory.")); return false; }
    QString error;
    QString profile = profileText, wireGuard = wireGuardText;
    if (wireGuard.toUtf8().size() > 64 * 1024) {
        QMessageBox::warning(parent, tr("Import failed"), tr("The WireGuard configuration must be valid UTF-8 and at most 64 KiB."));
        return false;
    }
    // The key file reference is replaced; every other reference must stay valid after relocation.
    if (!ProfileStore::importReferencesSafe(ProfileTextEdit::field(profile, "AccessKey", "File", {}).toUtf8(), &error)) {
        QMessageBox::warning(parent, tr("Import failed"), error);
        return false;
    }
    const QString draftPath = directory.filePath("draft.conf");
    const auto validate = [this, &directory, draftPath](const QString &text, const QString &key, CoreFailure *failure) {
        return validatePair(text, key, directory.path(), draftPath, directory.path(), failure);
    };
    CoreFailure failure;
    if (!validate(profile, wireGuard, &failure)) {
        const QString reason = failure.text.isEmpty() ? describeProblems(failure.problems) : failure.text;
        QMessageBox::information(parent, tr("Import needs correction"),
            reason + "\n\n" + tr("The original file is unchanged. Correct this draft before importing."));
        ProfileEditorDialog draft(profile, capabilities_, parent, {}, validationExecutable_, draftPath, false, wireGuard);
        draft.setPairValidator(validate);
        draft.setDeveloperMode(developerMode_);
        if (draft.exec() != QDialog::Accepted) return false;
        profile = draft.configText();
        wireGuard = draft.wireGuardText();
    }
    const QString path = store_.createPair(profile.toUtf8(), wireGuard.toUtf8(), &error);
    if (path.isEmpty()) { QMessageBox::warning(parent, tr("Import failed"), error); return false; }
    QStringList skipped;
    if (!prepareSharedGeoData(path, &error, &skipped) || !validateWithout(path, skipped, &error)) {
        ProfileStore::removeProfileFiles(path);
        QMessageBox::warning(parent, tr("Import failed"), error);
        return false;
    }
    profiles_.append({ProfileStore::identity(path), ProfileStore::displayName(path), path});
    if (!store_.save(profiles_, &error)) {
        profiles_.removeLast();
        ProfileStore::removeProfileFiles(path);
        QMessageBox::warning(parent, tr("Import failed"), error);
        return false;
    }
    refreshProfiles();
    profileList_->setCurrentRow(profiles_.size() - 1, QItemSelectionModel::ClearAndSelect);
    return true;
}

bool MainWindow::importWireGuardLink(const QString &uri, const QString &name, QWidget *parent) {
    if (!WireGuardCore::cliSupported(validationExecutable_)) {
        QMessageBox::warning(parent, tr("Import failed"), tr("The selected Core cannot import WireGuard and AmneziaWG links. Start or update Core."));
        return false;
    }
    if (uri.trimmed().toUtf8().size() > 64 * 1024) {
        QMessageBox::warning(parent, tr("Import failed"), tr("The link exceeds the 64 KiB limit."));
        return false;
    }
    const auto reply = WireGuardCore::importUri(validationExecutable_, uri.trimmed());
    if (!reply.answered()) { QMessageBox::warning(parent, tr("Import failed"), reply.error); return false; }
    if (!reply.object.value("text").isString()) {
        QMessageBox box(QMessageBox::Warning, tr("Import failed"), describeProblems(reply.problems), QMessageBox::Ok, parent);
        box.setObjectName("wireGuardLinkRejected");
        box.setTextFormat(Qt::PlainText);
        box.exec();
        return false;
    }
    QString profileName = name.trimmed();
    if (profileName.isEmpty()) profileName = reply.object.value("name").toString().trimmed();
    if (profileName.isEmpty()) profileName = QStringLiteral("WireGuard");
    return importWireGuard(wireGuardTemplate(profileName), reply.text(), parent);
}

bool MainWindow::importWireGuardText(const QString &text, QWidget *parent) {
    const auto detected = WireGuardCore::cliSupported(validationExecutable_)
        ? WireGuardCore::detect(validationExecutable_, text) : WireGuardCore::Reply{};
    if (!detected.answered() || detected.format() != "wireguard") {
        QMessageBox::warning(parent, tr("Import failed"), WireGuardCore::cliSupported(validationExecutable_)
            ? tr("The clipboard does not contain a WireGuard or AmneziaWG configuration.")
            : tr("The selected Core cannot import WireGuard and AmneziaWG configurations. Start or update Core."));
        return false;
    }
    return importWireGuard(wireGuardTemplate(QStringLiteral("WireGuard")), text, parent);
}

void MainWindow::refreshProfiles() {
    QString error;
    profiles_ = store_.load(&error);
    profileList_->clear();
    for (int row = 0; row < profiles_.size(); ++row) {
        const auto &profile = profiles_[row];
        const auto info = profileInfo(row);
        const QString detail = profileDetail(row, info);
        auto *item = new QListWidgetItem(statusDot(QColor("#94a3b8")), QString("%1\n%2").arg(profile.name, detail), profileList_);
        item->setData(Qt::UserRole + 1, !info.connectable && info.backend != ProfileConnectionInfo::Backend::NativeIKEv2);
        if (info.protocol.endsWith(QStringLiteral("⟳"))) item->setToolTip(tr("Dynamic profile"));
        item->setSizeHint(QSize(0, 50));
    }
    rebuildSubscriptionRows();
    if (trayMenu_) rebuildTrayMenu();
    populateAutoConnectSelector();
    updateProfileAppearance();
    if (!error.isEmpty()) appendLog(tr("Failed to load profiles: %1").arg(error));
}

// Rebuilds the startup selector from the stored preference without writing settings.
// Item 0 is Off; profile items carry their stable ID, and every other item has no data.
void MainWindow::populateAutoConnectSelector() {
    if (!autoConnectProfile_) return;
    const QSettings settings;
    const bool enabled = settings.value("app/autoConnect", false).toBool();
    const QString selected = settings.value("app/autoConnectProfile").toString();
    QList<int> eligible;
    bool selectedEligible = false;
    for (int row = 0; row < profiles_.size(); ++row) {
        // The startup path connects only packet profiles; offer exactly those.
        if (!packetProfile(row)) continue;
        eligible.append(row);
        selectedEligible = selectedEligible || profiles_[row].id == selected;
    }
    const bool stale = enabled && !selectedEligible;

    const QSignalBlocker blocker(autoConnectProfile_);
    autoConnectProfile_->clear();
    autoConnectProfile_->addItem(tr("Off"));
    int current = 0;
    if (stale) {
        current = autoConnectProfile_->count();
        autoConnectProfile_->addItem(tr("Profile unavailable"));
        if (auto *model = qobject_cast<QStandardItemModel *>(autoConnectProfile_->model()))
            model->item(current)->setEnabled(false);
    }
    if (!eligible.isEmpty()) autoConnectProfile_->insertSeparator(autoConnectProfile_->count());
    for (const int row : eligible) {
        const auto &profile = profiles_[row];
        const int index = autoConnectProfile_->count();
        autoConnectProfile_->addItem(profile.name, profile.id);
        autoConnectProfile_->setItemData(index, profile.name, Qt::ToolTipRole);
        if (enabled && current == 0 && profile.id == selected) current = index;
    }
    autoConnectProfile_->setCurrentIndex(current);
    const bool profileSelected = !autoConnectProfile_->itemData(current).toString().isEmpty();
    autoConnectProfile_->setToolTip(profileSelected ? autoConnectProfile_->itemText(current) : QString());
    if (autoConnectHint_)
        autoConnectHint_->setText(stale ? tr("The selected profile was removed or cannot connect automatically.")
            : eligible.isEmpty() ? tr("No profiles can connect automatically yet.")
            : tr("When Bimeron starts"));
}

void MainWindow::chooseAutoConnect(int index) {
    if (!autoConnectProfile_ || index < 0) return;
    QSettings settings;
    if (index == 0) {
        // Off keeps the remembered profile so turning auto-connect back on is one choice away.
        settings.setValue("app/autoConnect", false);
    } else {
        const QString id = autoConnectProfile_->itemData(index).toString();
        if (id.isEmpty()) return;  // Placeholder or separator; never a profile ID.
        settings.setValue("app/autoConnectProfile", id);
        settings.setValue("app/autoConnect", true);
    }
    populateAutoConnectSelector();
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event) {
    if (watched == desktopVersionLabel_ && !developerMode_ && developmentClicks_ < 5
        && event->type() == QEvent::MouseButtonRelease) {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() == Qt::LeftButton && desktopVersionLabel_->rect().contains(mouse->position().toPoint())
            && ++developmentClicks_ == 5)
            QTimer::singleShot(0, this, [this] { restartApplication(true); });
    }
    if (profileList_ && watched == profileList_->viewport() && event->type() == QEvent::MouseButtonPress) {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() == Qt::LeftButton && !profileList_->itemAt(mouse->position().toPoint())) {
            profileList_->clearSelection();
            profileList_->setCurrentItem(nullptr);
        }
    }
    if (profileList_ && watched == profileList_) {
        if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Right) {
            const auto *item = profileList_->currentItem();
            if (item && item->data(SubscriptionRole).isValid()) openSubscription(item->data(SubscriptionRole).toInt());
            else editProfile(profileList_->currentRow());
            return true;
        }
    }
    if (profileList_ && watched == profileList_->viewport() && event->type() == QEvent::Resize)
        QTimer::singleShot(0, this, &MainWindow::updateProfileActions);
    return QMainWindow::eventFilter(watched, event);
}

#if defined(BIMERON_CORECLIENT_SOCKS_AUTH_START_V1) && BIMERON_CORECLIENT_SOCKS_AUTH_START_V1 == 1
static constexpr bool secureSocksStart = true;
#else
static constexpr bool secureSocksStart = false;
#endif

static LocalSocksAuthBinding profileAuthBinding(const QString &profileId, LocalSocksAuthBackend &backend) {
    const auto dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const auto uuid = QUuid::fromRfc4122(QByteArray::fromHex(profileId.toLatin1()).first(16));
    return {QDir(dir), uuid, backend};
}

void MainWindow::editProfile(int row) {
    if (row >= profiles_.size()) {
        editSubscription(row - profiles_.size());
        return;
    }
    if (row < 0) return;
    QFile source(profiles_[row].path);
    if (!source.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, tr("Profile could not be opened"), source.errorString());
        return;
    }
    const QByteArray originalData = source.read(65537);
    source.close();
    if (originalData.size() > 65536 || QString::fromUtf8(originalData).toUtf8() != originalData) {
        QMessageBox::warning(this, tr("Profile could not be opened"), tr("The profile must be valid UTF-8 and at most 64 KiB.")); return;
    }
    const auto validateDraft = [this, row](const QString &text, CoreFailure *failure) {
        QString *error = failure ? &failure->text : nullptr;
        QStringList skipped;
        const QString prepared = GeoDataSelection::materializeDraft(text, profiles_[row].path,
            validationExecutable_, GeoDataSelection::instance()->paths(), error, {}, &skipped, {}, failure);
        if (error && !error->isEmpty()) {
            explainRejectedDraft(text, QFileInfo(profiles_[row].path).absolutePath(), failure);
            return false;
        }
        const QString conflict = routingCompatibilityError(prepared, capabilities_);
        if (!conflict.isEmpty()) { if (error) *error = conflict; return false; }
        // Rules whose database is unavailable may be saved; Core checks the rest.
        const QByteArray data = GeoDataSelection::withoutRules(prepared, skipped).toUtf8();
        const QFileInfo profileInfo(profiles_[row].path);
        const QString temporary = profileInfo.dir().filePath(QString(".bimeron-validate-%1.conf").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
        if (!ProfileStore::writeConfig(temporary, data, error)) return false;
        const bool valid = validateConfig(temporary, failure);
        if (!QFile::remove(temporary)) {
            if (error) *error = tr("Cannot remove the protected validation draft; the original profile was retained.");
            return false;
        }
        return valid;
    };
    QByteArray wireGuardData;
    bool detected = true;
    const QString originalReference = ProfileStore::keyFileReference(QString::fromUtf8(originalData));
    const bool wireGuard = readWireGuard(profiles_[row].path, QString::fromUtf8(originalData), &wireGuardData, &detected);
    // A managed pair that Core cannot positively identify, or a file Core could
    // not classify, never opens as an ordinary profile: that would drop the guard
    // for its managed File reference.
    const bool managed = ProfileStore::managedKeyFile(profiles_[row].path, originalReference);
    if (!wireGuard && (!detected || managed)) {
        QByteArray unused;
        QMessageBox::warning(this, tr("Profile could not be opened"), !detected
            ? tr("Core could not identify the configuration file of this profile. Check that Core is available and try again.")
            : !ProfileStore::readKeyFile(profiles_[row].path, originalReference, &unused)
            ? tr("The WireGuard configuration file of this profile is unavailable.")
            : tr("The selected Core cannot open WireGuard and AmneziaWG profiles. Start or update Core."));
        return;
    }
    const QString profileDirectory = QFileInfo(profiles_[row].path).absolutePath();
    LocalSocksAuthBinding *editorBinding = nullptr;
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    DesktopSocksAuthBackend authBackend;
    auto binding = profileAuthBinding(profiles_[row].id, authBackend);
    editorBinding = &binding;
#endif
    ProfileEditorDialog dialog(QString::fromUtf8(originalData), capabilities_, this, validateDraft, validationExecutable_, profiles_[row].path,
        false, wireGuard ? std::optional<QString>(ProfileStore::keyFileText(wireGuardData)) : std::nullopt, editorBinding, secureSocksStart);
    const QString wireGuardReference = ProfileStore::keyFileReference(QString::fromUtf8(originalData));
    if (wireGuard)
        dialog.setPairValidator([this, row, profileDirectory, wireGuardReference](const QString &text, const QString &key, CoreFailure *failure) {
            // Desktop owns the key file reference of a pair; validation substitutes a
            // draft file, so a redirected reference would otherwise be saved unchecked.
            if (ProfileStore::keyFileReference(text) != wireGuardReference) {
                failure->text = tr("The WireGuard configuration file of this profile is managed by Bimeron. Keep File = %1 and edit the WG/AWG config tab instead.").arg(wireGuardReference);
                return false;
            }
            return validatePair(text, key, profileDirectory, profiles_[row].path, {}, failure);
        });
    dialog.setDeveloperMode(developerMode_);
    while (dialog.exec() == QDialog::Accepted) {
        if (dialog.savedCredentialsOnly()) break;
        QString error;
        const QString draft = dialog.savedConfigText();
        const QByteArray keyData = wireGuard ? dialog.wireGuardText().toUtf8() : QByteArray();
        const bool keyChanged = wireGuard && keyData != wireGuardData;
        CoreFailure failure;
        QString prepared;
        if (wireGuard) {
            if (ProfileStore::keyFileReference(draft) != wireGuardReference) {
                QMessageBox::warning(&dialog, tr("Error"), tr("The WireGuard configuration file of this profile is managed by Bimeron. Keep File = %1 and edit the WG/AWG config tab instead.").arg(wireGuardReference));
                continue;
            }
            if (!validatePair(draft, ProfileStore::keyFileText(keyData), profileDirectory, profiles_[row].path, {}, &failure, &prepared)) {
                QMessageBox::warning(&dialog, tr("Error"), failure.text.isEmpty() ? describeProblems(failure.problems) : failure.text);
                continue;
            }
        } else {
            QStringList skipped;
            prepared = GeoDataSelection::materialize(draft, profiles_[row].path,
                validationExecutable_, GeoDataSelection::instance()->paths(), &error, {}, &skipped);
            if (!error.isEmpty()) { QMessageBox::warning(&dialog, tr("Error"), error); continue; }
            if (prepared.toUtf8() == originalData) break;
            if (!validateDraft(prepared, &failure)) {
                QMessageBox::warning(&dialog, tr("Error"), failure.text.isEmpty() ? describeProblems(failure.problems) : failure.text);
                continue;
            }
        }
        const QByteArray data = prepared.toUtf8();
        if (data == originalData && !keyChanged) break;
        QFile current(profiles_[row].path);
        QByteArray currentKey;
        if (!current.open(QIODevice::ReadOnly) || current.read(65537) != originalData
            || (wireGuard && (!readWireGuard(profiles_[row].path, QString::fromUtf8(originalData), &currentKey) || currentKey != wireGuardData))) {
            QMessageBox::warning(&dialog, tr("Error"), tr("The profile changed during validation. Retry with the current file."));
            break;
        }
        current.close();
        if (!ProfileStore::writeProfilePair(profiles_[row].path, data, keyChanged ? &keyData : nullptr, &error)) {
            QMessageBox::warning(&dialog, tr("Error"), error, QMessageBox::Ok);
            continue;
        }
        profiles_[row].name = ProfileStore::displayName(profiles_[row].path);
        if (!store_.save(profiles_, &error)) {
            QMessageBox::warning(&dialog, tr("Error"),
                tr("The profile was saved, but its list entry could not be updated. Retry Save to update the list."), QMessageBox::Ok);
            continue;
        }
        const QString editedId = profiles_[row].id;
        refreshProfiles();
        for (int index = 0; index < profiles_.size(); ++index)
            if (profiles_[index].id == editedId) profileList_->setCurrentRow(index);
        if (profileHeldBySession(editedId))
            QMessageBox::information(this, tr("Reconnect required"), tr("Changes have been saved and will apply after disconnecting and reconnecting."));
        break;
    }
}

namespace {
QNetworkRequest subscriptionRequest(const QUrl &url) {
    QNetworkRequest request(url);
    if (url.host() == "localhost" && QCoreApplication::arguments().contains("--visual-check")) {
        const QString fixtureCa = qEnvironmentVariable("BIMERON_VISUAL_CHECK_LOCAL_CA");
        if (!fixtureCa.isEmpty()) {
            auto tls = request.sslConfiguration();
            tls.addCaCertificates(QSslCertificate::fromPath(fixtureCa));
            request.setSslConfiguration(tls);
        }
    }
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setRawHeader("Accept", "application/json");
    return request;
}

// Each hop starts from a fresh request so credentials and Referer cannot be forwarded.
class SubscriptionDownload : public QObject {
public:
    using QObject::QObject;
    std::function<QDialog *()> progress;
    std::function<bool()> current;
    std::function<void()> consentRequired;
    std::function<void(QByteArray, QString, bool)> finished;

    void start(const QUrl &url) {
        deadline.start();
        QTimer::singleShot(20000, Qt::PreciseTimer, this, [this] { timeout(); });
        request(url);
    }

    void stop() {
        active = false;
        if (question) question->hide();
        if (reply && !reply->isFinished()) reply->abort();
    }

private:
    QNetworkAccessManager network;
    QPointer<QNetworkReply> reply;
    QPointer<QMessageBox> question;
    QElapsedTimer deadline;
    QByteArray body;
    int redirects = 0;
    bool active = true;

    void end(QString error = {}, bool needsConsent = false) {
        if (!active) return;
        stop();
        finished(std::move(body), error, needsConsent);
    }

    void timeout() { end(tr("Subscription download timed out.")); }

    void read() {
        body += reply->read(XraySubscription::MaxBytes + 1 - body.size());
        if (body.size() > XraySubscription::MaxBytes) end(tr("Subscription exceeds 4 MiB."));
    }

    void request(const QUrl &url) {
        if (!active) return;
        if (!current()) { end({}, true); return; }
        if (deadline.elapsed() >= 20000) { timeout(); return; }
        body.clear();
        reply = network.get(subscriptionRequest(url));
        reply->setReadBufferSize(XraySubscription::MaxBytes + 1);
        connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
            if (!active || total <= 0 || !progress()) return;
            auto *bar = progress()->findChild<QProgressBar *>();
            bar->setRange(0, 1000);
            bar->setValue(qRound(1000.0 * received / total));
        });
        connect(reply, &QNetworkReply::readyRead, this, [this] { if (active) read(); });
        connect(reply, &QNetworkReply::finished, this, [this, url] {
            if (!active) return;
            if (deadline.elapsed() >= 20000) { timeout(); return; }
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const auto failure = tr("Could not download the subscription over HTTPS.");
            if (reply->error() != QNetworkReply::NoError) { end(failure); return; }
            read();
            if (!active) return;
            if (status >= 200 && status < 300) {
                end(body.isEmpty() ? tr("The response must contain an Xray JSON object or nonempty array.") : QString{});
                return;
            }
            const auto location = QUrl::fromEncoded(reply->rawHeader("Location"), QUrl::StrictMode);
            const auto target = url.resolved(location);
            if ((status != 301 && status != 302 && status != 303 && status != 307 && status != 308)
                || location.isEmpty() || !location.isValid() || !XraySubscription::validUrl(target)
                || ++redirects > 5) { end(failure); return; }
            reply->deleteLater();
            if (XraySubscription::sameHttpsOrigin(url, target)) {
                request(target);
                return;
            }
            if (!current()) { end({}, true); return; }
            if (consentRequired) consentRequired();
            auto *owner = progress();
            if (!owner) { end({}, true); return; }
            const auto origin = [](const QUrl &address) {
                QUrl display;
                display.setScheme("https");
                display.setHost(address.host());
                display.setPort(address.port(443));
                return display.toString(QUrl::FullyEncoded);
            };
            question = new QMessageBox(QMessageBox::Question, tr("Subscription"),
                tr("Allow a subscription request from %1 to %2?").arg(origin(url), origin(target)),
                QMessageBox::Yes | QMessageBox::No, owner);
            question->setTextFormat(Qt::PlainText);
            question->setDefaultButton(QMessageBox::No);
            question->setAttribute(Qt::WA_DeleteOnClose);
            connect(question, &QDialog::finished, this, [this, target](int answer) {
                if (!active) return;
                if (answer == QMessageBox::Yes && progress() && current()) request(target);
                else end({}, true);
            });
            question->open();
        });
    }
};

QByteArray readSubscription(QWidget *parent, const QString &location, bool remote, QString *error) {
    if (!remote) {
        const auto bytes = XraySubscription::readSourceFile(location);
        if (!bytes.isEmpty()) return bytes;
        *error = QObject::tr("Could not read an Xray JSON object or nonempty array from the file (limit: 4 MiB).");
        return {};
    }

    const QUrl url(location, QUrl::StrictMode);
    if (!XraySubscription::validUrl(url)) {
        *error = QObject::tr("Enter an HTTPS URL without embedded credentials or a fragment.");
        return {};
    }
    QDialog progress(parent);
    progress.setWindowTitle(QObject::tr("Downloading subscription…"));
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumWidth(400);
    auto *layout = new QVBoxLayout(&progress);
    layout->setContentsMargins(18, 16, 18, 16);
    layout->setSpacing(12);
    auto *bar = managedProgressBar();
    bar->setObjectName("subscriptionDownloadProgress");
    bar->setAccessibleName(QObject::tr("Downloading subscription…"));
    layout->addWidget(bar);
    layout->addStretch();
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &progress, &QDialog::reject);
    SubscriptionDownload download;
    QByteArray data;
    download.progress = [&] { return &progress; };
    download.current = [&] { return progress.isVisible(); };
    download.finished = [&](QByteArray bytes, QString failure, bool cancelled) {
        *error = failure;
        if (!cancelled && failure.isEmpty()) data = std::move(bytes);
        progress.accept();
    };
    QTimer::singleShot(0, &progress, [&] { download.start(url); });
    progress.resize(440, progress.sizeHint().height());
    progress.exec();
    download.stop();
    return data;
}
}

namespace {
void configureXrayCommand(QProcess *process, const QByteArray &payload, qsizetype maxOutput) {
    QObject::connect(process, &QProcess::started, process, [process, payload] {
        if (process->write(payload) != payload.size()) process->kill();
        process->closeWriteChannel();
    });
    QObject::connect(process, &QProcess::readyReadStandardError, process, [process] { process->readAllStandardError(); });
    QObject::connect(process, &QProcess::readyReadStandardOutput, process, [process, maxOutput] {
        if (process->bytesAvailable() > maxOutput) process->kill();
    });
}
}

QByteArray MainWindow::coreSubscriptionCommand(const QString &command, const QByteArray &input, qsizetype maxOutput) const {
    QProcess process;
    configureXrayCommand(&process, input, maxOutput);
    process.start(validationExecutable_, {"subscription", command});
    if (!process.waitForFinished(5000)) {
        process.kill();
        process.waitForFinished(1000);
        return {};
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0
        || process.bytesAvailable() > maxOutput) return {};
    return process.readAllStandardOutput();
}

QJsonArray MainWindow::coreSubscriptionEntries(const QByteArray &payload, int entries) const {
    if (!xrayValidationSupported()) return {};
    const auto input = xraySourceSyntaxSupported() ? payload : XraySubscription::coreSource(payload);
    return XraySubscription::importedEntries(
        coreSubscriptionCommand("import", input, 2 * XraySubscription::MaxBytes), entries);
}

namespace {
void applySubscriptionPreview(Subscription &source, const QByteArray &output, QJsonArray &results) {
    const auto preview = XraySubscription::sourcePreview(output);
    if (XraySubscription::parse(source.payload, true).isEmpty()) source.normalized = preview.normalized;
    source.entries = preview.entries;
    source.single = preview.single;
    results = preview.results;
}

void projectSubscription(Subscription &source) {
    source.entries = XraySubscription::parse(source.payload, true);
    source.single = XraySubscription::sourceStart(source.payload) == '{';
}
}

bool MainWindow::validateSubscription(Subscription &source, QString &error) const {
    QJsonArray results;
    const bool preview = xraySourceSyntaxSupported() && !source.payload.isEmpty()
        && source.payload.size() <= XraySubscription::MaxBytes;
    if (preview) {
        applySubscriptionPreview(source, coreSubscriptionCommand("preview", source.payload, XraySubscription::MaxPreviewBytes), results);
    } else {
        projectSubscription(source);
        if (xrayValidationSupported() && !source.entries.isEmpty())
            results = coreSubscriptionEntries(source.payload, source.entries.size());
    }
    return finishSubscriptionValidation(source, results, xrayValidationSupported(), error);
}

bool MainWindow::finishSubscriptionValidation(Subscription &source, const QJsonArray &results,
                                                bool coreSupported, QString &error) const {
    if (source.entries.isEmpty()) {
        error = tr("Enter a valid Xray JSON object or nonempty array (limit: 4 MiB).");
        return false;
    }
    if (coreSupported && results.isEmpty()) {
        error = tr("Core could not validate this Xray JSON source.");
        return false;
    }
    for (int index = 0; index < source.entries.size(); ++index) {
        const auto diagnostic = results.isEmpty() ? QJsonObject{} : results.at(index).toObject().value("diagnostic").toObject();
        if (!diagnostic.isEmpty())
            source.diagnostics.append(XraySubscription::diagnosticCode(diagnostic.value("code").toString()));
        else if (!XraySubscription::usableEntry(source.entries[index]))
            source.diagnostics.append(QStringLiteral("entry_invalid"));
        else source.diagnostics.append(QString{});
    }
    if (source.diagnostics.contains(QString{})) return true;
    if (source.entries.size() == 1 && !results.isEmpty() && results.first().toObject().contains("diagnostic"))
        error = tr("Core rejected the selected Xray JSON profile (%1).").arg(source.diagnostics.first());
    else error = tr("No usable Xray JSON profiles. Check the outbound connection settings.");
    return false;
}


bool MainWindow::importSubscription(const QString &location, bool remote, QString name, QByteArray text,
                                    QString *feedback, const Subscription *snapshot) {
    if (subscriptionBusy_ || subscriptionUpdate_ || openSubscription_ >= 0) return false;
    const auto available = qScopeGuard([this] { if (!quitRequested_) emit subscriptionUpdateAvailable(); });
    const QScopedValueRollback busy(subscriptionBusy_, true);
    const QString title = remote ? tr("Import subscription") : tr("Import Xray JSON");
    const auto showError = [&](const QString &message) {
        if (feedback) *feedback = message;
        else if (!message.isEmpty()) QMessageBox::warning(this, title, message);
    };
    QString error;
    Subscription source = snapshot ? *snapshot : Subscription{};
    if (snapshot) {
        source.refresh = {};
        source.diagnostics.resize(source.entries.size());
        source.runtimeId = QUuid::createUuid();
    } else {
        source.payload = location.isEmpty() ? std::move(text) : readSubscription(this, location, remote, &error);
        if ((!location.isEmpty() && source.payload.isEmpty()) || !validateSubscription(source, error)) {
            showError(error);
            return false;
        }
    }
    const auto &entries = source.entries;
    const auto &diagnostics = source.diagnostics;
    const bool single = source.single;
    name = name.simplified().left(256);
    if (name.isEmpty() && single) name = entries.first().toObject().value("remarks").toString().simplified().left(256);
    if (name.isEmpty() && !remote) name = QFileInfo(location).completeBaseName().simplified().left(256);
    if (name.isEmpty()) name = remote ? tr("Subscription %1").arg(subscriptions_.size() + 1) : tr("Xray JSON");
    if (!single) {
        QMessageBox preview(QMessageBox::Question, title,
            tr("Import %1 profiles?").arg(diagnostics.count(QString{})), QMessageBox::Yes | QMessageBox::No,
            feedback ? QApplication::activeModalWidget() : this);
        QStringList names;
        for (int row = 0; row < entries.size(); ++row)
            names.append(diagnostics[row].isEmpty() ? XraySubscription::entryName(entries[row], row)
                : tr("Skipped profile %1 (%2)").arg(row + 1).arg(diagnostics[row]));
        preview.setDetailedText(names.join('\n'));
        preview.setDefaultButton(QMessageBox::Yes);
        preview.setEscapeButton(QMessageBox::No);
        if (preview.exec() != QMessageBox::Yes) return false;
    }
    auto sources = subscriptions_;
    source.name = name;
    source.location = location;
    source.remote = remote;
    source.selected = single ? 0 : -1;
    sources.append(std::move(source));
    if (!saveSubscriptions(std::move(sources), feedback)) return false;
    rebuildSubscriptionRows();
    profileList_->setCurrentRow(profileList_->count() - 1, QItemSelectionModel::ClearAndSelect);
    profileList_->scrollToItem(profileList_->currentItem());
    profileList_->setFocus();
    return true;
}

int MainWindow::selectedSubscription() const {
    const auto *item = profileList_->currentItem();
    const auto source = item && item->isSelected() ? item->data(SubscriptionRole) : QVariant{};
    return source.isValid() ? source.toInt() : -1;
}

void MainWindow::updateProfileActions() {
    const auto *item = profileList_->currentItem();
    const int index = selectedSubscription();
    const bool source = index >= 0;
    const bool group = source && !subscriptions_[index].single;
    const bool refreshable = source && (group || subscriptions_[index].remote)
        && !subscriptions_[index].location.isEmpty();
    if (openListButton_) openListButton_->setVisible(group);
    if (removeProfileButton_) removeProfileButton_->setEnabled(item && item->isSelected());
    const QWidget *focus = QApplication::focusWidget();
    const QRect row = profileList_->visualItemRect(item);
    const bool show = item && item->isSelected() && profileList_->isVisible()
        && row.intersects(profileList_->viewport()->rect())
        && (focus == profileList_ || focus == profileGear_ || focus == sourceRefresh_ || focus == sourceOpen_);
    const bool editable = !source || subscriptions_[index].remote || subscriptions_[index].location.isEmpty();
    profileGear_->setVisible(show && editable);
    sourceRefresh_->setVisible(show && refreshable);
    sourceOpen_->setVisible(show && group);
    profileList_->viewport()->update();
    if (!show) return;
    profileGear_->move(profileActionPosition(row, profileGear_));
    sourceRefresh_->move(profileGear_->pos() - QPoint(editable ? profileGear_->width() + 6 : 0, 0));
    sourceOpen_->move(sourceRefresh_->pos() - QPoint(refreshable ? sourceRefresh_->width() + 6 : 0, 0));
    profileGear_->raise();
    sourceRefresh_->raise();
    sourceOpen_->raise();
}

void MainWindow::rebuildSubscriptionRows() {
    while (profileList_->count() > profiles_.size())
        delete profileList_->takeItem(profileList_->count() - 1);
    for (int index = 0; index < subscriptions_.size(); ++index) {
        const auto &source = subscriptions_[index];
        auto *item = new QListWidgetItem(statusDot(QColor("#94a3b8")), {}, profileList_);
        item->setData(SubscriptionRole, index);
        item->setSizeHint(QSize(0, 50));
        renderSubscriptionRow(item, source);
    }
}

void MainWindow::renderSubscriptionRow(QListWidgetItem *item, const Subscription &source) {
    item->setData(ProfileFlagRole, QVariant{});
    item->setData(SelectedProfileFlagRole, QVariant{});
    if (source.single) {
        const auto entry = source.entries.first();
        setProfileRowText(item, source.name,
            tr("%1 → %2").arg(XraySubscription::protocolLabel(entry), tr("System VPN")));
    } else {
        const ProfileFlag selection = source.selected < 0 ? ProfileFlag{tr("Choose a profile"), {}}
            : ProfileFlag::fromName(XraySubscription::entryName(source.entries[source.selected], source.selected));
        const auto group = ProfileFlag::fromName(source.name, false);
        item->setText(group.name + '\n' + selection.name);
        if (!group.icon.isNull()) item->setData(ProfileFlagRole, group.icon);
        if (!selection.icon.isNull()) item->setData(SelectedProfileFlagRole, selection.icon);
        item->setToolTip(source.location.isEmpty() ? tr("Press Right to open the list.")
            : tr("Press Right to open the list or F5 to refresh."));
    }
    if (source.remote && pendingSubscriptionConsent_.value(source.runtimeId) == source.location) {
        const auto hint = tr("Press F5 to review the subscription redirect.");
        setProfileRowText(item, source.name, hint);
    }
}

void MainWindow::openSubscription(int index) {
    if (openSubscription_ >= 0 || index < 0 || index >= subscriptions_.size() || subscriptions_[index].single) return;
    subscriptionReturnScroll_ = profileList_->verticalScrollBar()->value();
    profileList_->setCurrentRow(profiles_.size() + index, QItemSelectionModel::ClearAndSelect);
    openSubscription_ = index;
    renderOpenSubscription();
    profileLists_->setCurrentIndex(1);
    profileActions_->setCurrentIndex(1);
    subscriptionList_->setFocus();
    updateConnectionButton();
}

void MainWindow::renderOpenSubscription() {
    const int index = openSubscription_;
    const int scroll = subscriptionList_->verticalScrollBar()->value();
    const auto &source = subscriptions_[index];
    const QSignalBlocker restoring(subscriptionList_);
    subscriptionList_->clear();
    for (int row = 0; row < source.entries.size(); ++row) {
        const auto &entry = source.entries[row];
        auto *item = new QListWidgetItem(statusDot(QColor("#94a3b8")), {}, subscriptionList_);
        const auto diagnostic = source.diagnostics.value(row);
        if (diagnostic.isEmpty()) {
            setProfileRowText(item, XraySubscription::entryName(entry, row),
                tr("%1 → %2").arg(XraySubscription::protocolLabel(entry), tr("System VPN")));
        } else {
            item->setText(tr("Skipped profile %1 (%2)").arg(row + 1).arg(diagnostic));
            item->setFlags(Qt::NoItemFlags);
        }
        item->setSizeHint(QSize(0, 50));
    }
    subscriptionHeader_->setText(source.name.simplified());
    subscriptionHeader_->setToolTip(subscriptionHeader_->text());
    subscriptionList_->setCurrentRow(source.selected, QItemSelectionModel::ClearAndSelect);
    subscriptionList_->verticalScrollBar()->setValue(scroll);
}

void MainWindow::closeSubscription() {
    if (openSubscription_ < 0) return;
    const int row = profiles_.size() + openSubscription_;
    openSubscription_ = -1;
    rebuildSubscriptionRows();
    profileLists_->setCurrentIndex(0);
    profileActions_->setCurrentIndex(0);
    profileList_->setCurrentRow(row, QItemSelectionModel::ClearAndSelect);
    profileList_->setFocus();
    profileList_->verticalScrollBar()->setValue(subscriptionReturnScroll_);
}

bool MainWindow::saveSubscriptions(QList<Subscription> sources, QString *feedback) {
    QString error;
    if (!store_.saveSubscriptions(sources, &error)) {
        if (feedback) *feedback = error;
        else QMessageBox::warning(this, tr("Subscription"), error);
        return false;
    }
    pendingSubscriptionConsent_.removeIf([&](const std::pair<const QUuid &, QString &> &entry) {
        return std::none_of(sources.cbegin(), sources.cend(), [&](const Subscription &source) {
            return source.runtimeId == entry.first && source.location == entry.second;
        });
    });
    subscriptions_ = std::move(sources);
    scheduleSubscriptionRefresh();
    return true;
}

void MainWindow::scheduleSubscriptionRefresh() {
    if (!quitRequested_) subscriptionRefreshTimer_->start(0);
}

void MainWindow::runScheduledSubscriptionRefresh() {
    if (quitRequested_) return;
    const auto now = QDateTime::currentDateTimeUtc();
    qsizetype next = -1;
    QDateTime deadline;
    for (qsizetype i = 0; i < subscriptions_.size(); ++i) {
        const auto &source = subscriptions_.at(i);
        const auto &refresh = source.refresh;
        if (!source.remote || !SubscriptionRefresh::validInterval(refresh.intervalHours)
            || refresh.intervalHours == 0 || !XraySubscription::validUrl(QUrl(source.location, QUrl::StrictMode)))
            continue;
        if (pendingSubscriptionConsent_.value(source.runtimeId) == source.location) continue;
        const auto due = refresh.nextDue.isValid() ? refresh.nextDue : now;
        if (next < 0 || due < deadline) {
            next = i;
            deadline = due;
        }
    }
    if (next < 0) return;
    if (deadline > now) {
        // Recheck wall time after sleep even on platforms whose Qt timer pauses in suspend.
        subscriptionRefreshTimer_->start(int(qMin<qint64>(now.msecsTo(deadline), 60000)));
        return;
    }
    const auto &source = subscriptions_.at(next);
    const auto location = source.location;
    // A deferred start resumes when the job or editor signals availability.
    startSubscriptionUpdate(int(next), location, nullptr,
        [this, id = source.runtimeId, location, refresh = source.refresh](
            const QString &error, bool, bool, bool cancelled) {
            if (pendingSubscriptionConsent_.value(id) == location) {
                scheduleSubscriptionRefresh();
                return;
            }
            if (cancelled) {
                subscriptionRefreshTimer_->start(1000);
                return;
            }
            if (!error.isEmpty()) {
                const auto current = std::find_if(subscriptions_.cbegin(), subscriptions_.cend(),
                    [&](const Subscription &saved) {
                        return saved.runtimeId == id && saved.remote && saved.location == location
                            && saved.refresh == refresh;
                    });
                if (current != subscriptions_.cend()) {
                    const auto row = current - subscriptions_.cbegin();
                    auto retry = refresh;
                    constexpr int delays[] = {300, 900, 1800, 3600};
                    retry.retryDelaySeconds = *std::upper_bound(
                        std::begin(delays), std::prev(std::end(delays)), refresh.retryDelaySeconds);
                    retry.nextDue = QDateTime::currentDateTimeUtc().addSecs(retry.retryDelaySeconds);
                    auto sources = subscriptions_;
                    sources[row].refresh = retry;
                    QString writeError;
                    if (!saveSubscriptions(std::move(sources), &writeError)) {
                        subscriptions_[row].refresh = retry;
                        appendLog(tr("Could not save the automatic subscription retry deadline."));
                    }
                }
            }
            scheduleSubscriptionRefresh();
        });
}

namespace {
int restoredSubscriptionSelection(const Subscription &source, const Subscription &replacement) {
    if (replacement.single) return 0;
    if (source.selected < 0) return -1;
    const int match = XraySubscription::uniqueMatch(replacement.entries, source.entries.at(source.selected));
    return match >= 0 && replacement.diagnostics[match].isEmpty() ? match : -1;
}
}

void MainWindow::editSubscription(int index) {
    if (subscriptionBusy_ || subscriptionEditorOpen_ || openSubscription_ >= 0
        || index < 0 || index >= subscriptions_.size()) return;
    Subscription saved = subscriptions_.at(index);
    auto *job = static_cast<SubscriptionUpdateJob *>(subscriptionUpdate_);
    if (job && (job->progress || job->sourceId != saved.runtimeId)) return;
    if (!saved.remote) {
        if (!job && saved.location.isEmpty()) createXrayProfile(this, &saved, index);
        return;
    }
    const auto available = qScopeGuard([this] { if (!quitRequested_) emit subscriptionUpdateAvailable(); });
    const QScopedValueRollback editing(subscriptionEditorOpen_, true);
    if (job) finishSubscriptionUpdate();
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Edit subscription"));
    dialog.setMinimumWidth(440);
    auto *layout = new QVBoxLayout(&dialog);
    auto *label = new QLabel(tr("Subscription URL"));
    auto *url = new QLineEdit;
    url->setObjectName("subscriptionEditUrl");
    url->setMaxLength(static_cast<int>(qMax<qsizetype>(64 * 1024 + 1, saved.location.size())));
    url->setText(saved.location);
    label->setBuddy(url);
    layout->addWidget(label);
    layout->addWidget(url);
    auto *intervalLabel = new QLabel(tr("Refresh interval"));
    auto *interval = new QComboBox;
    interval->setObjectName("subscriptionRefreshInterval");
    interval->addItem(tr("Manual"), 0);
    interval->addItem(tr("Every hour"), 1);
    interval->addItem(tr("Every 6 hours"), 6);
    interval->addItem(tr("Every day"), 24);
    interval->setCurrentIndex(interval->findData(saved.refresh.intervalHours));
    intervalLabel->setBuddy(interval);
    auto *intervalHint = new QLabel(tr("Automatic refresh runs in the background while Desktop is open."));
    intervalHint->setWordWrap(true);
    interval->setAccessibleDescription(intervalHint->text());
    layout->addWidget(intervalLabel);
    layout->addWidget(interval);
    layout->addWidget(intervalHint);
    auto *feedback = new QLabel;
    feedback->setObjectName("subscriptionEditError");
    feedback->setWordWrap(true);
    feedback->setTextFormat(Qt::PlainText);
    feedback->setStyleSheet(themedStyle("color: #c62828"));
    feedback->hide();
    layout->addWidget(feedback);

    auto *clone = profileActionButton(&dialog, {}, tr("Clone"));
    clone->setIcon(QIcon(new CloneIcon));
    clone->setObjectName("cloneSubscription");
    clone->setFocusPolicy(Qt::StrongFocus);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    auto *refresh = buttons->addButton(tr("Update now"), QDialogButtonBox::ActionRole);
    refresh->setObjectName("refreshSubscriptionNow");
    auto *actions = new QHBoxLayout;
    actions->addWidget(clone);
    actions->addStretch();
    actions->addWidget(buttons);
    layout->addLayout(actions);

    connect(url, &QLineEdit::textChanged, feedback, &QWidget::hide);
    connect(interval, &QComboBox::currentIndexChanged, feedback, &QWidget::hide);
    connect(url, &QLineEdit::textChanged, refresh, [&, refresh](const QString &text) {
        refresh->setEnabled(text.trimmed() == saved.location);
    });
    connect(refresh, &QPushButton::clicked, &dialog, [&, this] {
        refreshSubscription(index, &dialog);
    });
    connect(clone, &QToolButton::clicked, &dialog, [&] {
        const auto snapshot = subscriptions_.at(index);
        if (createXrayProfile(&dialog, &snapshot)) dialog.accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        const QString location = url->text().trimmed();
        const int hours = interval->currentData().toInt();
        feedback->hide();
        if (location == saved.location) {
            if (hours == subscriptions_.at(index).refresh.intervalHours) {
                dialog.accept();
                return;
            }
            auto sources = subscriptions_;
            sources[index].refresh.setInterval(hours, QDateTime::currentDateTimeUtc());
            QString error;
            if (saveSubscriptions(std::move(sources), &error)) dialog.accept();
            else {
                feedback->setText(error);
                feedback->show();
            }
            return;
        }
        if (!XraySubscription::validUrl(QUrl(location, QUrl::StrictMode))) {
            feedback->setText(tr("Enter an HTTPS URL without embedded credentials or a fragment."));
            feedback->show();
            return;
        }
        startSubscriptionUpdate(index, location, &dialog,
            [this, &dialog, feedback](const QString &error, bool, bool selectionLost, bool cancelled) {
                if (cancelled) return;
                if (!error.isEmpty()) {
                    feedback->setText(error);
                    feedback->show();
                    return;
                }
                if (selectionLost)
                    QMessageBox::information(&dialog, tr("Edit subscription"), tr("Choose a profile before connecting again."));
                dialog.accept();
            }, hours);
    });
    url->setFocus();
    dialog.exec();
}

void MainWindow::refreshSubscription(int index, QWidget *parent) {
    if (quitRequested_ || index < 0 || index >= subscriptions_.size()) return;
    if (!parent) parent = this;
    const auto &source = subscriptions_.at(index);
    if (source.remote && !XraySubscription::validUrl(QUrl(source.location, QUrl::StrictMode))) {
        QMessageBox::warning(parent, tr("Refresh subscription"),
            tr("Enter an HTTPS URL without embedded credentials or a fragment."));
        return;
    }
    startSubscriptionUpdate(index, source.location, parent,
        [this, parent](const QString &error, bool changed, bool selectionLost, bool cancelled) {
            if (cancelled) return;
            if (!error.isEmpty()) QMessageBox::warning(parent, tr("Refresh subscription"), error);
            else if (!changed) QMessageBox::information(parent, tr("Refresh subscription"), tr("The subscription is up to date."));
            else if (selectionLost)
                QMessageBox::information(parent, tr("Refresh subscription"), tr("Choose a profile before connecting again."));
        });
}

void MainWindow::finishSubscriptionUpdate(const QString &error, bool changed, bool selectionLost, bool cancelled) {
    auto *job = static_cast<SubscriptionUpdateJob *>(subscriptionUpdate_);
    if (!job) return;
    subscriptionUpdate_ = nullptr;
    const auto observers = std::move(job->observers);
    if (job->stopDownload) job->stopDownload();
    if (job->progress) {
        job->progress->hide();
        job->progress->deleteLater();
    }
    auto *process = job->process;
    if (!process || process->state() == QProcess::NotRunning) {
        job->deleteLater();
    } else {
        process->disconnect(job);
        QObject::disconnect(process, &QProcess::started, process, nullptr);
        connect(process, &QProcess::started, process, &QProcess::kill);
        connect(process, &QProcess::finished, job, &QObject::deleteLater);
        connect(process, &QProcess::errorOccurred, job, [job](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) job->deleteLater();
        });
        process->kill();
    }
    const QPointer<MainWindow> window(this);
    for (const auto &done : observers) {
        if (!window || quitRequested_) return;
        done(error, changed, selectionLost, cancelled);
    }
    if (window && !quitRequested_) emit subscriptionUpdateAvailable();
}

MainWindow::SubscriptionUpdateStart MainWindow::startSubscriptionUpdate(int index, const QString &location,
    QWidget *parent, SubscriptionUpdateDone done, std::optional<int> intervalHours) {
    using Start = SubscriptionUpdateStart;
    if (quitRequested_ || index < 0 || index >= subscriptions_.size()) return Start::Rejected;
    if (subscriptionBusy_ || (!parent && subscriptionEditorOpen_)) return Start::Deferred;
    const auto &source = subscriptions_.at(index);
    if (source.location.isEmpty() || (source.single && !source.remote)) return Start::Rejected;
    auto *job = static_cast<SubscriptionUpdateJob *>(subscriptionUpdate_);
    const bool joining = job != nullptr;
    if (joining && (!parent || job->sourceId != source.runtimeId || job->location != location
                    || job->intervalHours != intervalHours || job->refresh != source.refresh)) return Start::Deferred;
    if (joining && job->progress) return Start::Deferred;

    const bool remote = source.remote;
    const QString oldLocation = source.location;
    const QUrl url(location, QUrl::StrictMode);
    if (remote && !XraySubscription::validUrl(url)) return Start::Rejected;
    if (!joining) {
        job = new SubscriptionUpdateJob(this);
        job->sourceId = source.runtimeId;
        job->location = location;
        job->refresh = source.refresh;
        job->intervalHours = intervalHours;
        subscriptionUpdate_ = job;
    }
    if (done) {
        job->observers.append([done = std::move(done), owner = QPointer<QWidget>(parent),
                                  interactive = parent != nullptr](const QString &error, bool changed,
                                                                  bool selectionLost, bool cancelled) {
            if (!interactive || owner) done(error, changed, selectionLost, cancelled);
        });
    }
    if (parent) {
        auto *progress = new QDialog(parent);
        job->progress = progress;
        progress->setWindowTitle(remote && !job->process ? tr("Downloading subscription…") : tr("Validating subscription…"));
        progress->setMinimumWidth(400);
        auto *layout = new QVBoxLayout(progress);
        auto *bar = managedProgressBar();
        bar->setObjectName("subscriptionDownloadProgress");
        bar->setAccessibleName(progress->windowTitle());
        layout->addWidget(bar);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, progress, &QDialog::reject);
        connect(progress, &QDialog::rejected, job, [this, job] {
            if (subscriptionUpdate_ == job) finishSubscriptionUpdate();
        });
        connect(progress, &QObject::destroyed, job, [this, job] {
            if (subscriptionUpdate_ == job) finishSubscriptionUpdate();
        });
        progress->open();
    }
    if (joining) return Start::Joined;

    const auto complete = [this, job, remote, oldLocation, location = job->location, intervalHours](QString error) {
        if (subscriptionUpdate_ != job) return;
        const auto found = std::find_if(subscriptions_.cbegin(), subscriptions_.cend(), [&](const Subscription &saved) {
            return saved.runtimeId == job->sourceId && saved.location == oldLocation
                && saved.remote == remote && saved.refresh == job->refresh;
        });
        if (found == subscriptions_.cend()) {
            finishSubscriptionUpdate();
            return;
        }
        bool changed = false;
        bool selectionLost = false;
        if (error.isEmpty()) {
            const auto &saved = *found;
            auto &candidate = job->candidate;
            if (candidate.single != saved.single) {
                error = saved.single ? tr("Expected an Xray JSON object. The previous profile was retained.")
                                     : tr("Expected an Xray JSON array. The previous list was retained.");
            } else {
                candidate.selected = restoredSubscriptionSelection(saved, candidate);
                selectionLost = saved.selected >= 0 && candidate.selected < 0;
                changed = location != oldLocation || candidate.payload != saved.payload
                    || candidate.selected != saved.selected || candidate.diagnostics != saved.diagnostics
                    || candidate.normalized != saved.normalized;
                if (changed || saved.remote) {
                    const int row = int(found - subscriptions_.cbegin());
                    auto sources = subscriptions_;
                    auto &updated = sources[row];
                    updated.location = location;
                    updated.payload = std::move(candidate.payload);
                    updated.normalized = std::move(candidate.normalized);
                    updated.entries = std::move(candidate.entries);
                    updated.diagnostics = std::move(candidate.diagnostics);
                    updated.selected = candidate.selected;
                    if (updated.remote) {
                        if (intervalHours) updated.refresh.intervalHours = *intervalHours;
                        updated.refresh.recordSuccess(QDateTime::currentDateTimeUtc());
                    }
                    if (saveSubscriptions(std::move(sources), &error)
                        && (pendingSubscriptionConsent_.remove(job->sourceId) || changed)) {
                        renderSubscriptionRow(profileList_->item(profiles_.size() + row), subscriptions_.at(row));
                        if (openSubscription_ == row) renderOpenSubscription();
                        updateConnectionButton();
                    }
                }
            }
        }
        finishSubscriptionUpdate(error, changed, selectionLost, false);
    };

    const auto validate = [this, job, complete] {
        if (subscriptionUpdate_ != job) return;
        auto &candidate = job->candidate;
        const bool coreSupported = xrayValidationSupported();
        const bool preview = xraySourceSyntaxSupported();
        if (!preview) projectSubscription(candidate);
        const auto finish = [this, job, complete, coreSupported](const QJsonArray &results) {
            QString error;
            finishSubscriptionValidation(job->candidate, results, coreSupported, error);
            complete(error);
        };
        if (!coreSupported || (!preview && candidate.entries.isEmpty())) {
            finish({});
            return;
        }
        if (job->progress) {
            job->progress->setWindowTitle(tr("Validating subscription…"));
            auto *bar = job->progress->findChild<QProgressBar *>();
            bar->setAccessibleName(job->progress->windowTitle());
            bar->setRange(0, 0);
        }
        auto *process = new QProcess(job);
        job->process = process;
        const qsizetype limit = preview ? XraySubscription::MaxPreviewBytes : 2 * XraySubscription::MaxBytes;
        configureXrayCommand(process, preview ? candidate.payload : XraySubscription::coreSource(candidate.payload), limit);
        connect(process, &QProcess::finished, job, [job, process, preview, limit, finish](int code, QProcess::ExitStatus status) {
            QByteArray output;
            if (status == QProcess::NormalExit && code == 0 && process->bytesAvailable() <= limit)
                output = process->readAllStandardOutput();
            QJsonArray results;
            if (preview) applySubscriptionPreview(job->candidate, output, results);
            else results = XraySubscription::importedEntries(output, job->candidate.entries.size());
            finish(results);
        });
        connect(process, &QProcess::errorOccurred, job, [finish](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) finish({});
        });
        QTimer::singleShot(5000, Qt::PreciseTimer, process, [this, job, process, complete] {
            if (subscriptionUpdate_ == job && process->state() != QProcess::NotRunning)
                complete(tr("Core could not validate this Xray JSON source."));
        });
        process->start(validationExecutable_, {"subscription", preview ? "preview" : "import"});
    };

    if (!remote) {
        QTimer::singleShot(0, job, [this, job, location = job->location, validate, complete] {
            if (subscriptionUpdate_ != job) return;
            job->candidate.payload = XraySubscription::readSourceFile(location);
            if (job->candidate.payload.isEmpty())
                complete(tr("Could not read an Xray JSON object or nonempty array from the file (limit: 4 MiB)."));
            else validate();
        });
        return Start::Started;
    }

    auto *download = new SubscriptionDownload(job);
    job->stopDownload = [download] { download->stop(); };
    download->progress = [job] { return job->progress.data(); };
    download->current = [this, job, oldLocation] {
        return subscriptionUpdate_ == job && std::any_of(subscriptions_.cbegin(), subscriptions_.cend(),
            [&](const Subscription &saved) { return saved.runtimeId == job->sourceId
                && saved.location == oldLocation && saved.refresh == job->refresh; });
    };
    download->consentRequired = [this, job, oldLocation] {
        if (job->location != oldLocation) return;
        pendingSubscriptionConsent_.insert(job->sourceId, oldLocation);
        for (int i = 0; i < subscriptions_.size(); ++i) {
            if (subscriptions_[i].runtimeId != job->sourceId) continue;
            if (auto *item = profileList_->item(profiles_.size() + i))
                renderSubscriptionRow(item, subscriptions_[i]);
            break;
        }
    };
    download->finished = [this, job, validate, complete](QByteArray bytes, QString error, bool cancelled) {
        if (subscriptionUpdate_ != job) return;
        if (cancelled) {
            finishSubscriptionUpdate();
        } else if (!error.isEmpty()) complete(error);
        else {
            job->candidate.payload = std::move(bytes);
            validate();
        }
    };
    download->start(url);
    return Start::Started;
}


void MainWindow::addProfile() {
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Add profile"));
    dialog.setWindowFlag(Qt::MSWindowsFixedSizeDialogHint);
    dialog.setMinimumWidth(440);
    auto *layout = new QVBoxLayout(&dialog);
    auto *hint = new QLabel(tr("Paste a connection or subscription link, or choose a file"));
    hint->setWordWrap(true);
    auto *hintRow = new QHBoxLayout;
    auto *uriHelp = new QToolButton(&dialog);
    uriHelp->setText("?");
    uriHelp->setAutoRaise(true);
    uriHelp->setAccessibleName(tr("Supported protocol URIs"));
    connect(uriHelp, &QToolButton::clicked, &dialog, [uriHelp] {
        QToolTip::showText(uriHelp->mapToGlobal(QPoint(0, uriHelp->height())),
            QStringLiteral("ss://, ssconf://, socks5://, vless://,\nhysteria2://, hy2://, vmess://, trojan://, tuic://,\nhttp://, https://, anytls://,\nnaive+https://, naive+quic://, masque://, ssh://,\nvpn:// (AmneziaWG), wireguard://, wg://") + "\n\n"
                + tr("Files: Bimeron or WireGuard/AmneziaWG (.conf) and Xray JSON (.json, .jsonc). Choose a file or enter its absolute path.") + "\n"
                + tr("A WireGuard or AmneziaWG configuration can also be pasted from the clipboard."), uriHelp, uriHelp->rect());
    });
    hintRow->addWidget(hint, 1);
    hintRow->addWidget(uriHelp);
    auto *key = new QLineEdit;
    key->setObjectName("profileUri");
    // Links may be up to 64 KiB; the default 32767-character limit would cut them.
    key->setMaxLength(64 * 1024 + 1);
    key->setPlaceholderText(tr("Connection link or file path"));
    key->setMinimumHeight(30);
    auto *paste = new QPushButton;
    paste->setObjectName("pasteProfileInput");
    paste->setText(tr("Paste"));
    auto *nameLabel = new QLabel(tr("Profile name"));
    auto *name = new QLineEdit;
    name->setObjectName("profileName");
    name->setMinimumHeight(30);
    auto *sshFiles = new QWidget;
    auto *sshForm = new QFormLayout(sshFiles);
    auto *identity = new QLineEdit;
    auto *hosts = new QLineEdit;
    auto *identityBrowse = new QPushButton(tr("Browse"));
    auto *hostsBrowse = new QPushButton(tr("Browse"));
    auto *identityRow = new QWidget;
    auto *identityLayout = new QHBoxLayout(identityRow);
    identityLayout->setContentsMargins(0, 0, 0, 0);
    identityLayout->addWidget(identity);
    identityLayout->addWidget(identityBrowse);
    auto *hostsRow = new QWidget;
    auto *hostsLayout = new QHBoxLayout(hostsRow);
    hostsLayout->setContentsMargins(0, 0, 0, 0);
    hostsLayout->addWidget(hosts);
    hostsLayout->addWidget(hostsBrowse);
    sshForm->addRow(tr("Identity file (optional)"), identityRow);
    sshForm->addRow(tr("Known hosts file"), hostsRow);
    sshFiles->hide();
    connect(identityBrowse, &QPushButton::clicked, &dialog, [&] {
        const QString path = QFileDialog::getOpenFileName(&dialog, tr("SSH identity file"));
        if (!path.isEmpty()) identity->setText(QFileInfo(path).absoluteFilePath());
    });
    connect(hostsBrowse, &QPushButton::clicked, &dialog, [&] {
        const QString path = QFileDialog::getOpenFileName(&dialog, tr("SSH known_hosts file"));
        if (!path.isEmpty()) hosts->setText(QFileInfo(path).absoluteFilePath());
    });
    layout->addWidget(nameLabel);
    layout->addWidget(name);
    nameLabel->hide();
    name->hide();
    layout->addLayout(hintRow);
    auto *inputRow = new QHBoxLayout;
    auto *browseConfig = new QPushButton(tr("Choose file"));
    browseConfig->setObjectName("browseProfileFile");
    inputRow->addWidget(key, 1);
    inputRow->addWidget(browseConfig);
    layout->addLayout(inputRow);
    connect(browseConfig, &QPushButton::clicked, &dialog, [&] {
        const QString path = QFileDialog::getOpenFileName(&dialog, tr("Import configuration"), {}, tr("Supported files (*.conf *.json *.jsonc);;Bimeron or WireGuard/AmneziaWG (*.conf);;Xray JSON (*.json *.jsonc);;All files (*)"));
        if (!path.isEmpty()) key->setText(QFileInfo(path).absoluteFilePath());
    });
    layout->addWidget(paste);
    auto *httpsPurpose = new QComboBox;
    httpsPurpose->setObjectName("httpsPurpose");
    httpsPurpose->setAccessibleName(tr("HTTPS link type"));
    httpsPurpose->addItems({tr("Choose HTTPS link type"), tr("Subscription"), tr("HTTPS proxy")});
    httpsPurpose->hide();
    layout->addWidget(httpsPurpose);
    auto *httpsHint = new QLabel;
    httpsHint->hide();
    layout->addWidget(httpsHint);
    layout->addWidget(sshFiles);
    bool createNative = false;
    // Native IKEv2 creation is not a finished user workflow yet, and the native
    // backend exists only on Windows.
#ifdef Q_OS_WIN
    const bool nativeCreationAvailable = developerMode_;
#else
    const bool nativeCreationAvailable = false;
#endif
    if (nativeCreationAvailable) {
        auto *native = new QPushButton(tr("Create IKEv2 profile"));
        native->setObjectName("createNativeProfile");
        native->setAutoDefault(false);
        layout->addWidget(native);
        connect(native, &QPushButton::clicked, &dialog, [&] {
            createNative = true;
            dialog.reject();
        });
    }
    QDialogButtonBox buttons(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    buttons.button(QDialogButtonBox::Save)->setText(tr("Save"));
    buttons.button(QDialogButtonBox::Cancel)->setText(tr("Cancel"));
    buttons.button(QDialogButtonBox::Save)->setEnabled(false);
    auto *create = new QPushButton(tr("Create in editor"));
    create->setObjectName("createProfileInEditor");
    connect(create, &QPushButton::clicked, &dialog, [&] {
        if (createProfile()) dialog.done(2);
    });
    auto *footer = new QHBoxLayout;
    footer->addWidget(create);
    auto *xray = new QPushButton(tr("XRAY JSON"));
    xray->setObjectName("createXrayProfile");
    xray->setAutoDefault(false);
    footer->addWidget(xray);
    connect(xray, &QPushButton::clicked, &dialog, [&] {
        if (createXrayProfile(&dialog)) {
            dialog.done(2);
            profileList_->setFocus();
        }
    });
    footer->addStretch();
    footer->addWidget(&buttons);
    layout->addLayout(footer);
    layout->activate();
    dialog.setFixedWidth(440);
    dialog.setFixedHeight(dialog.sizeHint().height());
    auto keyName = [](const QString &value) {
        if (!QStringList{"SS", "SSConf", "VLESS", "Hysteria2"}.contains(ProfileStore::uriSourceField(value))) return QString();
        const qsizetype hash = value.indexOf('#');
        if (hash < 0 || hash + 1 >= value.size()) return QString();
        return QUrl::fromPercentEncoding(value.mid(hash + 1).toUtf8()).trimmed();
    };
    auto isKey = [](const QString &value) {
        const QString trimmed = value.trimmed();
        if (trimmed.contains(QRegularExpression("\\s"))) return false;
        if (WireGuardCore::linkScheme(trimmed)) return true;
        if (QStringList{"VMess", "Trojan", "TUIC", "HTTP", "AnyTLS", "Naive", "MASQUE"}.contains(ProfileStore::uriSourceField(trimmed))) return true;
        const QUrl url(trimmed);
        if (url.scheme() == "ssconf")
            return url.isValid() && !url.host().isEmpty();
        if (url.scheme() == "ssh")
            return ProfileStore::connectionInfo("[AccessKey]\nSSH = " + trimmed).connectable;
        if (url.scheme() == "socks5") {
            if (!url.isValid() || url.host().isEmpty() || url.port() < 1 || url.port() > 65535
                || !url.path().isEmpty() || url.hasQuery() || url.hasFragment()) return false;
            const bool hasUser = !url.userName().isEmpty();
            return hasUser == !url.password().isEmpty();
        }
        if (url.scheme() == "vless")
            return url.isValid() && !url.host().isEmpty() && url.port() > 0 && url.port() <= 65535
                && url.password().isEmpty() && url.path().isEmpty()
                && QRegularExpression("^[0-9a-fA-F]{8}(-[0-9a-fA-F]{4}){3}-[0-9a-fA-F]{12}$").match(url.userName()).hasMatch();
        if (url.scheme() == "hysteria2" || url.scheme() == "hy2") {
            const QUrlQuery query(url);
            const bool auth = !query.queryItemValue("auth", QUrl::FullyDecoded).isEmpty();
            return url.isValid() && !url.host().isEmpty() && url.port() > 0 && url.port() <= 65535
                && (auth != !url.userName().isEmpty()) && url.password().isEmpty() && url.path().isEmpty();
        }
        if (url.scheme() != "ss") return false;

        QString body = trimmed.mid(5);
        const qsizetype suffix = body.indexOf(QRegularExpression("[?#]"));
        if (suffix >= 0) body.truncate(suffix);
        if (body.size() < 8) return false;
        if (!body.contains('@'))
            return QRegularExpression("^[A-Za-z0-9_+/=-]+$").match(body).hasMatch();

        const QUrl endpoint("ss://" + body.mid(body.lastIndexOf('@') + 1));
        return !endpoint.host().isEmpty() && endpoint.port() > 0;
    };
    const auto localPath = [](QString value) {
        value = value.trimmed();
        if (value.size() > 1 && value.front() == '"' && value.back() == '"') value = value.mid(1, value.size() - 2);
        if (value.startsWith("file:", Qt::CaseInsensitive)) {
            const QUrl url(value);
            if (!url.isValid() || !url.isLocalFile() || url.hasQuery() || url.hasFragment()) return QString();
            value = url.toLocalFile();
        } else if (value.contains("://")) return QString();
        if (value.startsWith("~/")) value = QDir::homePath() + value.mid(1);
        return QFileInfo(value).isAbsolute() ? QDir::cleanPath(value) : QString();
    };
    // Dynamic SSConf is a link source only; a file with that extension is not a supported import format.
    const auto ssconfFile = [&localPath](const QString &value) {
        return QFileInfo(localPath(value)).suffix().compare(QStringLiteral("ssconf"), Qt::CaseInsensitive) == 0;
    };
    const auto filePath = [&localPath, &ssconfFile](const QString &value) {
        return ssconfFile(value) ? QString() : localPath(value);
    };
    const auto isSubscriptionUrl = [](const QString &value) {
        return XraySubscription::validUrl(QUrl(value.trimmed(), QUrl::StrictMode));
    };
    bool nameEdited = false;
    bool keyValid = false;
    bool subscriptionUrl = false;
    const auto subscriptionSelected = [&] {
        return subscriptionUrl && (!keyValid || httpsPurpose->currentIndex() == 1);
    };
    const auto proxySelected = [&] {
        return keyValid && (!subscriptionUrl || httpsPurpose->currentIndex() == 2);
    };
    const auto updateSave = [&] {
        const QString uriHosts = QUrlQuery(QUrl(key->text())).queryItemValue("known_hosts", QUrl::FullyDecoded);
        const bool sshHostsReady = QFileInfo(hosts->text()).isAbsolute()
            || (hosts->text().isEmpty() && QFileInfo(uriHosts).isAbsolute());
        // A WireGuard link may carry its own name; the name field is optional for it.
        const bool namedLink = !name->text().trimmed().isEmpty() || WireGuardCore::linkScheme(key->text());
        buttons.button(QDialogButtonBox::Save)->setEnabled(!filePath(key->text()).isEmpty() || subscriptionSelected()
            || (proxySelected() && namedLink
                && (!key->text().startsWith("ssh://") || (sshHostsReady
                    && (identity->text().isEmpty() || QFileInfo(identity->text()).isAbsolute())))));
    };
    const auto updateInput = [&] {
        const QString value = key->text().trimmed();
        httpsPurpose->setVisible(keyValid && subscriptionUrl);
        const bool httpsProxyOnly = keyValid && !subscriptionUrl && value.startsWith("https://", Qt::CaseInsensitive);
        httpsHint->setText(subscriptionUrl ? tr("Subscription") : tr("HTTPS proxy"));
        httpsHint->setVisible((!keyValid && subscriptionUrl) || httpsProxyOnly);
        nameLabel->setText(subscriptionSelected() ? tr("Group name (optional)") : tr("Profile name"));
        const bool showName = proxySelected() || subscriptionSelected();
        nameLabel->setVisible(showName);
        name->setVisible(showName);
        sshFiles->setVisible(proxySelected() && value.startsWith("ssh://"));
        layout->invalidate();
        layout->activate();
        dialog.setFixedHeight(dialog.sizeHint().height());
        updateSave();
    };
    connect(name, &QLineEdit::textEdited, &dialog, [&] { nameEdited = true; });
    connect(name, &QLineEdit::textChanged, &dialog, updateSave);
    connect(hosts, &QLineEdit::textChanged, &dialog, updateSave);
    connect(identity, &QLineEdit::textChanged, &dialog, updateSave);
    connect(httpsPurpose, &QComboBox::currentIndexChanged, &dialog, updateInput);
    connect(key, &QLineEdit::textChanged, &dialog, [&](const QString &value) {
        keyValid = isKey(value);
        subscriptionUrl = isSubscriptionUrl(value);
        const QSignalBlocker reset(httpsPurpose);
        httpsPurpose->setCurrentIndex(0);
        key->setToolTip(ssconfFile(value) ? tr("SSConf files are not supported. Paste the ssconf:// link instead.")
            : !value.trimmed().isEmpty() && !keyValid && !subscriptionUrl && filePath(value).isEmpty()
                ? tr("Enter an absolute path or a supported connection or subscription link.") : QString());
        name->setPlaceholderText(WireGuardCore::linkScheme(value) ? tr("Optional: the name from the link is used") : QString());
        const QString suggested = keyName(value);
        if (!nameEdited && !suggested.isEmpty()) name->setText(suggested);
        updateInput();
    });
    // A multi-line WireGuard configuration cannot enter the link field. This is
    // a presentation hint only; Core decides the format when it is imported.
    const auto clipboardConfig = [](const QString &text) {
        return text.contains('\n') && text.contains('[') && text.toUtf8().size() <= 64 * 1024;
    };
    // One classification for the label and the click: a recognized link or path
    // (after trimming) wins; otherwise multi-line text goes to Core detection.
    const auto clipboardIsConfig = [&](const QString &original) {
        const QString trimmed = original.trimmed();
        return !isKey(trimmed) && filePath(trimmed).isEmpty() && clipboardConfig(original);
    };
    auto updatePaste = [&] {
        const QString clipboardKey = QApplication::clipboard()->text().trimmed();
        const bool keyInClipboard = isKey(clipboardKey);
        const bool subscriptionInClipboard = isSubscriptionUrl(clipboardKey);
        const bool pathInClipboard = !filePath(clipboardKey).isEmpty();
        const bool config = clipboardIsConfig(QApplication::clipboard()->text());
        paste->setVisible(keyInClipboard || subscriptionInClipboard || pathInClipboard || config);
        const QString suggested = keyName(clipboardKey);
        if (config) paste->setText(tr("Paste WireGuard configuration"));
        else if (pathInClipboard) paste->setText(tr("Paste file path"));
        else if (subscriptionInClipboard) paste->setText(keyInClipboard ? tr("Paste HTTPS link") : tr("Paste subscription link"));
        else if (keyInClipboard && clipboardKey.startsWith("https://", Qt::CaseInsensitive)) paste->setText(tr("Paste HTTPS proxy"));
        else paste->setText(suggested.isEmpty() ? tr("Paste key") : tr("Paste key #%1").arg(suggested));
        paste->setEnabled(!paste->isHidden());
        layout->invalidate();
        layout->activate();
        dialog.setFixedHeight(dialog.sizeHint().height());
    };
    connect(QApplication::clipboard(), &QClipboard::dataChanged, &dialog, updatePaste);
    connect(paste, &QPushButton::clicked, &dialog, [&] {
        const QString clipboard = QApplication::clipboard()->text();
        if (clipboardIsConfig(clipboard)) {
            if (importWireGuardText(clipboard, &dialog)) dialog.done(2);
            return;
        }
        nameEdited = false;
        key->setText(QApplication::clipboard()->text().trimmed());
        key->setFocus();
    });
    updatePaste();
    connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (buttons.button(QDialogButtonBox::Save)->isEnabled()) dialog.accept();
    });
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    while (dialog.exec() == QDialog::Accepted) {
        if (subscriptionSelected()) {
            if (importSubscription(key->text().trimmed(), true, name->text())) break;
            continue;
        }
        const QString source = filePath(key->text());
        if (!source.isEmpty()) {
            const auto suffix = QFileInfo(source).suffix().toLower();
            const bool xrayJson = suffix == "json" || suffix == "jsonc";
            if (xrayJson ? importSubscription(source, false) : importProfile(source)) break;
            continue;
        }
        if (WireGuardCore::linkScheme(key->text())) {
            if (importWireGuardLink(key->text(), name->text(), &dialog)) { key->clear(); break; }
            continue;
        }
        QString error;
        const QString path = store_.createConfig(name->text(), key->text(), &error, identity->text(), hosts->text());
        if (path.isEmpty()) {
            QMessageBox::warning(&dialog, tr("Error"), error, QMessageBox::Ok);
            continue;
        }
        QFile imported(path);
        const bool referencesReady = imported.open(QIODevice::ReadOnly)
            && ProfileStore::sshFilesReadable(QString::fromUtf8(imported.read(64 * 1024 + 1)), path, &error);
        imported.close();
        if (!referencesReady || !validateConfig(path, &error)) {
            QFile::remove(path);
            QMessageBox::warning(&dialog, tr("Error"), error, QMessageBox::Ok);
            continue;
        }
        const QString profileName = name->text().trimmed();
        profiles_.append({ProfileStore::identity(path), profileName, path});
        if (!store_.save(profiles_, &error)) {
            profiles_.removeLast();
            QFile::remove(path);
            QMessageBox::warning(&dialog, tr("Error"), error, QMessageBox::Ok);
            continue;
        }
        key->clear();
        refreshProfiles();
        break;
    }
    if (createNative) createNativeProfile();
}

void MainWindow::createNativeProfile() {
    QTemporaryDir directory;
    if (!directory.isValid()) {
        QMessageBox::warning(this, tr("Error"), tr("Cannot create a protected import draft directory."));
        return;
    }
    const QString draftPath = directory.filePath("draft.conf");
    const auto validateDraft = [this, draftPath](const QString &text, CoreFailure *failure) {
        QString *error = failure ? &failure->text : nullptr;
        if (!ProfileStore::importReferencesSafe(text.toUtf8(), error)
            || !ProfileStore::writeConfig(draftPath, text.toUtf8(), error)) return false;
        const bool valid = validateConfig(draftPath, failure);
        if (!QFile::remove(draftPath)) {
            if (error) *error = tr("Cannot remove the protected validation draft; the original profile was retained.");
            return false;
        }
        return valid;
    };
    ProfileEditorDialog editor(QStringLiteral("[Profile]\nName = \n\n[IKEv2]\nWindowsProfile = \nServerName = \nKillSwitch = true\n\n[Interface]\nMode = vpn\n"),
        capabilities_, this, validateDraft, validationExecutable_, draftPath);
    while (editor.exec() == QDialog::Accepted) {
        QString error;
        QStringList skipped;
        const QString text = GeoDataSelection::materialize(editor.savedConfigText(), draftPath,
            validationExecutable_, GeoDataSelection::instance()->paths(), &error, directory.path(), &skipped);
        CoreFailure failure;
        if (error.isEmpty() && !validateDraft(text, &failure))
            error = failure.text.isEmpty() ? tr("Core validation failed. The draft has been retained.") : failure.text;
        if (!error.isEmpty() || !ProfileStore::writeConfig(draftPath, text.toUtf8(), &error)) {
            QMessageBox::warning(&editor, tr("Cannot save profile"), error);
            continue;
        }
        const QString path = store_.importConfig(draftPath, &error);
        QFile::remove(draftPath);
        if (path.isEmpty()) {
            QMessageBox::warning(&editor, tr("Cannot save profile"), error);
            continue;
        }
        if (!prepareSharedGeoData(path, &error, &skipped) || !validateWithout(path, skipped, &error)) {
            QFile::remove(path);
            QMessageBox::warning(&editor, tr("Cannot save profile"), error);
            continue;
        }
        profiles_.append({ProfileStore::identity(path), ProfileStore::displayName(path), path});
        if (!store_.save(profiles_, &error)) {
            profiles_.removeLast();
            QFile::remove(path);
            QMessageBox::warning(&editor, tr("Cannot save profile"), error);
            continue;
        }
        refreshProfiles();
        profileList_->setCurrentRow(profiles_.size() - 1, QItemSelectionModel::ClearAndSelect);
        return;
    }
}

bool MainWindow::createXrayProfile(QWidget *parent, const Subscription *saved, int editIndex) {
    const bool cloning = saved && editIndex < 0;
    QDialog dialog(parent);
    dialog.setWindowTitle(cloning ? tr("Clone Xray JSON")
        : editIndex >= 0 ? tr("Edit Xray JSON") : tr("XRAY JSON"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *name = new QLineEdit;
    name->setObjectName("xrayProfileName");
    name->setMaxLength(256);
    auto *label = new QLabel(tr("Name"));
    label->setBuddy(name);
    layout->addWidget(label);
    layout->addWidget(name);
    auto *json = new QPlainTextEdit;
    json->setObjectName("xrayProfileJson");
    json->setAccessibleName(tr("Xray JSON"));
    json->setLineWrapMode(QPlainTextEdit::NoWrap);
    ProfileEditorDialog::highlightJson(json->document());
    auto *jsonLabel = new QLabel(tr("Xray JSON"));
    jsonLabel->setBuddy(json);
    layout->addWidget(jsonLabel);
    layout->addWidget(json, 1);
    auto *error = new QLabel;
    error->setObjectName("xrayProfileError");
    error->setWordWrap(true);
    error->setTextFormat(Qt::PlainText);
    error->setStyleSheet(themedStyle("color: #c62828"));
    layout->addWidget(error);
    error->hide();
    QDialogButtonBox buttons(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    if (cloning) buttons.button(QDialogButtonBox::Save)->setText(tr("Clone"));
    auto *paste = new QPushButton(tr("Paste from clipboard"));
    paste->setObjectName("pasteXrayJson");
    auto *actions = new QHBoxLayout;
    actions->addWidget(paste);
    actions->addStretch();
    actions->addWidget(&buttons);
    layout->addLayout(actions);
    auto *clipboard = QApplication::clipboard();
    const auto requestPreview = [&](const QByteArray &text,
            QProcess *&pending, std::function<void(XraySubscription::SourcePreview)> ready) {
        if (pending) {
            pending->disconnect(&dialog);
            pending->kill();
            pending->deleteLater();
            pending = nullptr;
        }
        const char first = XraySubscription::sourceStart(text);
        if (text.size() > XraySubscription::MaxBytes || (first != '{' && first != '[' && first != '/')) return;
        auto *process = new QProcess(&dialog);
        pending = process;
        configureXrayCommand(process, text, XraySubscription::MaxPreviewBytes);
        connect(process, &QProcess::errorOccurred, &dialog, [process, &pending](QProcess::ProcessError error) {
            if (error != QProcess::FailedToStart) return;
            pending = nullptr;
            process->deleteLater();
        });
        connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), &dialog,
            [process, &pending, ready = std::move(ready)](int code, QProcess::ExitStatus status) {
                pending = nullptr;
                process->deleteLater();
                if (code == 0 && status == QProcess::NormalExit)
                    ready(XraySubscription::sourcePreview(process->readAllStandardOutput()));
            });
        QTimer::singleShot(5000, process, [process] {
            if (process->state() != QProcess::NotRunning) process->kill();
        });
        process->start(validationExecutable_, {"subscription", "preview"});
    };
    QProcess *clipboardPreview = nullptr;
    QProcess *namePreview = nullptr;
    QString approvedClipboard;
    auto updatePaste = [&] {
        const QString text = clipboard->text();
        approvedClipboard.clear();
        paste->hide();
        if (!xraySourceSyntaxSupported()) {
            if (!XraySubscription::parse(text.toUtf8()).isEmpty()) {
                approvedClipboard = text;
                paste->show();
            }
            return;
        }
        requestPreview(text.toUtf8(), clipboardPreview, [&, text](const XraySubscription::SourcePreview &preview) {
            if (clipboard->text() != text) return;
            for (int index = 0; index < preview.entries.size(); ++index) {
                if (preview.results[index].toObject().contains("diagnostic")
                    || !XraySubscription::usableEntry(preview.entries[index])) continue;
                approvedClipboard = text;
                paste->show();
                break;
            }
        });
    };
    QTimer clipboardDelay;
    clipboardDelay.setSingleShot(true);
    clipboardDelay.setInterval(180);
    connect(clipboard, &QClipboard::dataChanged, &dialog, [&] {
        if (!xraySourceSyntaxSupported()) {
            updatePaste();
            return;
        }
        paste->hide();
        approvedClipboard.clear();
        clipboardDelay.start();
    });
    connect(&clipboardDelay, &QTimer::timeout, &dialog, updatePaste);
    connect(paste, &QPushButton::clicked, &dialog, [&] {
        const QString text = clipboard->text();
        if (xraySourceSyntaxSupported() ? !approvedClipboard.isEmpty() && text == approvedClipboard
                                        : !XraySubscription::parse(text.toUtf8()).isEmpty()) json->setPlainText(text);
        json->setFocus();
    });
    updatePaste();
    QTimer nameHint;
    nameHint.setSingleShot(true);
    nameHint.setInterval(180);
    connect(json, &QPlainTextEdit::textChanged, &dialog, [&] {
        error->hide();
        nameHint.start();
    });
    connect(&nameHint, &QTimer::timeout, &dialog, [&] {
        const auto draft = json->toPlainText();
        const auto text = draft.toUtf8();
        const auto setHint = [name](const QJsonArray &entries, bool single) {
            name->setPlaceholderText(single && !entries.isEmpty()
                ? entries.first().toObject().value("remarks").toString().simplified().left(256) : QString());
        };
        if (!xraySourceSyntaxSupported()) {
            setHint(XraySubscription::parse(text, true), XraySubscription::sourceStart(text) == '{');
            return;
        }
        name->setPlaceholderText({});
        requestPreview(text, namePreview, [json, draft, setHint](const XraySubscription::SourcePreview &preview) {
            if (json->toPlainText() == draft) setHint(preview.entries, preview.single);
        });
    });
    if (saved) {
        name->setText(saved->name);
        json->setPlainText(QString::fromUtf8(saved->payload));
    }
    const auto initialText = json->toPlainText();
    connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        QString feedback;
        const auto draft = json->toPlainText();
        const Subscription *snapshot = draft == initialText ? saved : nullptr;
        const auto persist = [&] {
            if (editIndex < 0)
                return importSubscription({}, false, name->text(), snapshot ? QByteArray{} : draft.toUtf8(), &feedback, snapshot);
            const auto available = qScopeGuard([this] { if (!quitRequested_) emit subscriptionUpdateAvailable(); });
            const QScopedValueRollback busy(subscriptionBusy_, true);
            Subscription replacement = snapshot ? *snapshot : Subscription{};
            if (!snapshot) {
                replacement.payload = draft.toUtf8();
                if (!validateSubscription(replacement, feedback)) return false;
                replacement.selected = restoredSubscriptionSelection(*saved, replacement);
                replacement.runtimeId = saved->runtimeId;
            }
            replacement.name = name->text().simplified();
            if (replacement.name.isEmpty() && replacement.single)
                replacement.name = replacement.entries.first().toObject().value("remarks").toString().simplified().left(256);
            if (replacement.name.isEmpty()) replacement.name = tr("Xray JSON");
            if (snapshot && replacement.name == saved->name) return true;
            auto sources = subscriptions_;
            sources[editIndex] = std::move(replacement);
            if (!saveSubscriptions(std::move(sources), &feedback)) return false;
            const int scroll = profileList_->verticalScrollBar()->value();
            rebuildSubscriptionRows();
            profileList_->setCurrentRow(profiles_.size() + editIndex, QItemSelectionModel::ClearAndSelect);
            profileList_->verticalScrollBar()->setValue(scroll);
            return true;
        };
        if (persist())
            dialog.accept();
        else if (!feedback.isEmpty()) {
            error->setText(feedback);
            error->show();
        }
    });
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    dialog.resize(620, 440);
    json->setFocus();
    const bool accepted = dialog.exec() == QDialog::Accepted;
    for (auto *preview : {clipboardPreview, namePreview}) {
        if (!preview) continue;
        preview->disconnect(&dialog);
        preview->kill();
    }
    return accepted;
}

bool MainWindow::createProfile() {
    QTemporaryDir directory;
    if (!directory.isValid()) { QMessageBox::warning(this, tr("Error"), tr("Cannot create a protected import draft directory.")); return false; }
    const QString path = directory.filePath("New profile.conf");
    const auto validate = [this, path](const QString &text, CoreFailure *failure) {
        QString *error = failure ? &failure->text : nullptr;
        if (!ProfileStore::writeConfig(path, text.toUtf8(), error)) return false;
        return ProfileStore::importReferencesSafe(text.toUtf8(), error) && validateConfig(path, failure);
    };
    ProfileEditorDialog editor({}, capabilities_, this, validate, validationExecutable_, path, true);
    editor.setPairValidator([this, &directory, path](const QString &text, const QString &key, CoreFailure *failure) {
        return validatePair(text, key, directory.path(), path, directory.path(), failure);
    });
    while (editor.exec() == QDialog::Accepted) {
        if (editor.isWireGuard()) {
            if (importWireGuard(editor.configText(), editor.wireGuardText(), &editor)) return true;
            continue;
        }
        QString error;
        if (!ProfileStore::writeConfig(path, editor.savedConfigText().toUtf8(), &error)) {
            QMessageBox::warning(&editor, tr("Error"), error);
            continue;
        }
        if (importProfile(path)) return true;
    }
    return false;
}

bool MainWindow::importProfile(const QString &source) {
    if (source.isEmpty()) return false;
    QString error;
    QString importSource = source;
    QString correctionPath;
    QTemporaryDir correctionDirectory;
    if (!correctionDirectory.isValid()) { QMessageBox::warning(this, tr("Import failed"), tr("Cannot create a protected import draft directory.")); return false; }
    QFile input(source);
    if (!input.open(QIODevice::ReadOnly)) { QMessageBox::warning(this, tr("Import failed"), input.errorString()); return false; }
    QByteArray imported = input.read(64 * 1024 + 1);
    const bool hadBom = imported.startsWith(QByteArray::fromHex("efbbbf"));
    input.close();
    if (imported.size() > 64 * 1024) { QMessageBox::warning(this, tr("Import failed"), tr("The profile exceeds the 64 KiB limit.")); return false; }
    bool probed = true;
    const bool bridge = WireGuardCore::cliSupported(validationExecutable_, &probed);
    if (!bridge && !probed) {
        QMessageBox::warning(this, tr("Import failed"), tr("Core could not identify the configuration file referenced by this profile. Check that Core is available and try again."));
        return false;
    }
    if (bridge) {
        const auto detected = WireGuardCore::detect(validationExecutable_, ProfileStore::keyFileText(imported));
        if (detected.answered() && detected.format() == "wireguard") {
            // The WireGuard file is stored byte for byte, including a BOM.
            if (ProfileStore::keyFileText(imported).toUtf8() != imported) {
                QMessageBox::warning(this, tr("Import failed"), tr("The WireGuard configuration must be valid UTF-8 and at most 64 KiB.")); return false;
            }
            return importWireGuard(wireGuardTemplate(QFileInfo(source).completeBaseName()), ProfileStore::keyFileText(imported), this);
        }
        for (const auto &problem : detected.problems)
            if (problem.code == "document_format_ambiguous") {
                QMessageBox::warning(this, tr("Import failed"), describeProblems(detected.problems)); return false;
            }
        if (!detected.answered()) { QMessageBox::warning(this, tr("Import failed"), detected.error); return false; }
        // A Bimeron profile transferred with its WireGuard file imports as a pair.
        QByteArray key;
        bool keyDetected = true;
        const bool pair = detected.format() == "bimeron" && readWireGuard(source, QString::fromUtf8(imported), &key, &keyDetected);
        if (!keyDetected) {
            QMessageBox::warning(this, tr("Import failed"), tr("Core could not identify the configuration file referenced by this profile. Check that Core is available and try again."));
            return false;
        }
        if (pair) {
            QByteArray profile = imported;
            if (!ProfileStore::normalizeImport(profile)) {
                QMessageBox::warning(this, tr("Import failed"), tr("The profile must be valid UTF-8 and at most 64 KiB.")); return false;
            }
            return importWireGuard(QString::fromUtf8(profile), ProfileStore::keyFileText(key), this);
        }
    }
    if (!ProfileStore::normalizeImport(imported)) {
        QMessageBox::warning(this, tr("Import failed"), tr("The profile must be valid UTF-8 and at most 64 KiB.")); return false;
    }
    QStringList skipped;
    const QString sharedDraft = GeoDataSelection::materialize(QString::fromUtf8(imported), source,
        validationExecutable_, GeoDataSelection::instance()->paths(), &error, correctionDirectory.path(), &skipped);
    if (error.isEmpty() && (hadBom || sharedDraft.toUtf8() != imported)) {
        correctionPath = correctionDirectory.filePath("shared.conf");
        if (!correctionDirectory.isValid() || !ProfileStore::writeConfig(correctionPath, sharedDraft.toUtf8(), &error)) {
            QMessageBox::warning(this, tr("Import failed"), error); return false;
        }
        importSource = correctionPath;
    }
    if (!error.isEmpty() || !ProfileStore::importReferencesSafe(sharedDraft.toUtf8(), &error) || !validateWithout(importSource, skipped, &error)) {
        QMessageBox::information(this, tr("Import needs correction"),
            error + "\n\n" + tr("The original file is unchanged. Correct this draft before importing. Relative database paths must be made portable explicitly or replaced with host-local absolute paths."));
        if (!correctionDirectory.isValid()) { QMessageBox::warning(this, tr("Import failed"), tr("Cannot create a protected import draft directory.")); return false; }
        correctionPath = correctionDirectory.filePath("corrected.conf");
        const auto validateImport = [this, correctionPath, source](const QString &text, CoreFailure *failure) {
            QString *details = failure ? &failure->text : nullptr;
            QStringList unavailable;
            const QString prepared = GeoDataSelection::materializeDraft(text, source,
                validationExecutable_, GeoDataSelection::instance()->paths(), details, QFileInfo(correctionPath).absolutePath(), &unavailable, {}, failure);
            if (details && !details->isEmpty()) {
                explainRejectedDraft(text, QFileInfo(source).absolutePath(), failure);
                return false;
            }
            if (!ProfileStore::importReferencesSafe(prepared.toUtf8(), details)) return false;
            if (!ProfileStore::writeConfig(correctionPath, GeoDataSelection::withoutRules(prepared, unavailable).toUtf8(), details)) return false;
            const bool valid = validateConfig(correctionPath, failure);
            if (!QFile::remove(correctionPath)) {
                if (details) *details = tr("Cannot remove the protected validation draft; the original profile was retained.");
                return false;
            }
            return valid;
        };
        ProfileEditorDialog draft(error.isEmpty() ? sharedDraft : QString::fromUtf8(imported), capabilities_, this, validateImport,
            validationExecutable_, source);
        while (true) {
            if (draft.exec() != QDialog::Accepted) { QFile::remove(correctionPath); return false; }
            const QString prepared = GeoDataSelection::materialize(draft.savedConfigText(), source,
                validationExecutable_, GeoDataSelection::instance()->paths(), &error, correctionDirectory.path(), &skipped);
            CoreFailure failure;
            const bool valid = error.isEmpty() && validateImport(prepared, &failure);
            if (!valid && error.isEmpty()) error = failure.text;
            if (valid && ProfileStore::writeConfig(correctionPath, prepared.toUtf8(), &error)) break;
            QMessageBox::warning(&draft, tr("Import needs correction"), error);
        }
        importSource = correctionPath;
    }
    QString importedName = ProfileStore::displayName(importSource);
    if (!correctionPath.isEmpty() && importedName == QFileInfo(importSource).completeBaseName())
        importedName = ProfileStore::displayName(source);
    const QString path = store_.importConfig(importSource, &error);
    if (!correctionPath.isEmpty()) QFile::remove(correctionPath);
    if (path.isEmpty()) {
        QMessageBox::warning(this, tr("Import failed"), error);
        return false;
    }
    if (!prepareSharedGeoData(path, &error, &skipped) || !validateWithout(path, skipped, &error)) {
        QFile::remove(path);
        QMessageBox::warning(this, tr("Import failed"), error);
        return false;
    }
    profiles_.append({ProfileStore::identity(path), importedName, path});
    if (!store_.save(profiles_, &error)) {
        profiles_.removeLast();
        QFile::remove(path);
        QMessageBox::warning(this, tr("Import failed"), error);
        return false;
    }
    refreshProfiles();
    return true;
}

void MainWindow::removeProfile() {
    const int row = profileList_->currentRow();
    if (row < 0 || !profileList_->currentItem()->isSelected()) return;
    const int source = selectedSubscription();
    const auto *job = static_cast<SubscriptionUpdateJob *>(subscriptionUpdate_);
    if (source >= 0 && (subscriptionBusy_ || subscriptionEditorOpen_ || (job && job->progress)
                        || openSubscription_ >= 0)) return;
    if (source < 0 && profileHeldBySession(profiles_[row].id)) {
        QMessageBox::information(this, tr("Profile in use"), tr("Disconnect the active session first."));
        return;
    }
    const auto sourceId = source >= 0 ? subscriptions_[source].runtimeId : QUuid{};
    const bool group = source >= 0 && !subscriptions_[source].single;
    QString question = group
        ? tr("Remove source “%1” from Desktop?").arg(subscriptions_[source].name)
        : tr("Delete profile “%1”?").arg(source >= 0
            ? subscriptions_[source].name : profiles_[row].name);
    if (source < 0 && profileInfo(row).backend == ProfileConnectionInfo::Backend::NativeIKEv2)
        question += "\n\n" + tr("Only the local configuration will be removed. The Windows VPN profile will remain.");
    QMessageBox confirmation(QMessageBox::Question, group ? tr("Remove source") : tr("Delete profile"),
        question, QMessageBox::NoButton, this);
    confirmation.setTextFormat(Qt::PlainText);
    auto *confirm = confirmation.addButton(tr("Remove"), QMessageBox::DestructiveRole);
    confirmation.addButton(tr("Cancel"), QMessageBox::RejectRole);
    confirmation.exec();
    if (confirmation.clickedButton() != confirm) return;
    if (source >= 0) {
        auto sources = subscriptions_;
        const auto saved = std::find_if(sources.cbegin(), sources.cend(), [&sourceId](const Subscription &entry) {
            return entry.runtimeId == sourceId;
        });
        if (saved == sources.cend()) return;
        sources.removeAt(saved - sources.cbegin());
        const int scroll = profileList_->verticalScrollBar()->value();
        if (!saveSubscriptions(std::move(sources))) return;
        rebuildSubscriptionRows();
        profileList_->setCurrentRow(qMin(row, profileList_->count() - 1), QItemSelectionModel::ClearAndSelect);
        profileList_->verticalScrollBar()->setValue(scroll);
        profileList_->setFocus();
        return;
    }
    QString error;
    if (!ProfileStore::removeProfileFiles(profiles_[row].path, &error)) {
        QMessageBox::warning(this, tr("Delete profile"), error);
        if (QFileInfo::exists(profiles_[row].path)) return;
    }
    profiles_.removeAt(row);
    store_.save(profiles_, &error);
    refreshProfiles();
}

void MainWindow::moveProfile(int delta) {
    const int row = profileList_->currentRow();
    const int target = row + delta;
    if (row < 0 || row >= profiles_.size() || !profileList_->currentItem()->isSelected() || target < 0 || target >= profiles_.size()) return;
    profiles_.swapItemsAt(row, target);
    QString error;
    if (!store_.save(profiles_, &error)) {
        profiles_.swapItemsAt(row, target);
        QMessageBox::warning(this, tr("Error"), error, QMessageBox::Ok);
        return;
    }
    refreshProfiles();
    profileList_->setCurrentRow(target, QItemSelectionModel::ClearAndSelect);
    profileList_->setFocus();
}

QString MainWindow::geoDataBlocker(int row) const {
    if (row < 0 || row >= profiles_.size()) return {};
    QFile file(profiles_[row].path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const QStringList needed = GeoDataSelection::requiredKinds(QString::fromUtf8(file.read(64 * 1024 + 1)));
    const auto paths = GeoDataSelection::instance()->paths();
    for (const QString &kind : needed) {
        const bool countries = kind == "geoip";
        const QString selected = paths.value(kind);
        if (selected.isEmpty())
            return countries ? tr("The profile has enabled country rules, but no country database is selected. Choose a database or disable these rules in the profile.")
                             : tr("The profile has enabled site rules, but no site database is selected. Choose a database or disable these rules in the profile.");
        const QString absolute = QDir::isAbsolutePath(selected) ? selected
            : QFileInfo(profiles_[row].path).absoluteDir().absoluteFilePath(selected);
        GeoDataSelection::CatalogFailure failure = GeoDataSelection::CatalogFailure::None;
        QString diagnostic;
        GeoDataSelection::inspect(validationExecutable_, kind, absolute, &diagnostic, &failure);
        if (failure == GeoDataSelection::CatalogFailure::None) continue;
        QString status = GeoDataSelection::failureStatus(failure);
        if (!status.isEmpty()) status[0] = status[0].toLower();
        return countries ? tr("The country database failed its check: %1. Choose another database or disable the country rules in the profile.").arg(status)
                         : tr("The site database failed its check: %1. Choose another database or disable the site rules in the profile.").arg(status);
    }
    return {};
}

void MainWindow::reportUnavailableProfile(int row, const QString &reason) {
    const QString name = row >= 0 && row < profiles_.size() ? profiles_[row].name : QString();
    appendLog(tr("Could not connect “%1”: %2").arg(name, reason));
    // Automatic connection at startup only notifies; a dialog would appear unasked.
    if (automaticStart_) {
        if (tray_ && QSettings().value("app/notifications", true).toBool())
            tray_->showMessage(tr("Bimeron"), tr("Could not connect “%1”. See the log for details.").arg(name),
                               QSystemTrayIcon::Warning, 5000);
        return;
    }
    QMessageBox box(QMessageBox::Warning, tr("Profile unavailable"), tr("Could not connect “%1”.").arg(name),
                    QMessageBox::NoButton, this);
    box.setObjectName("profileUnavailable");
    box.setTextFormat(Qt::PlainText);
    box.setInformativeText(reason);
    auto *databases = box.addButton(tr("Manage databases"), QMessageBox::ActionRole);
    databases->setObjectName("manageDatabases");
    auto *edit = box.addButton(tr("Edit profile"), QMessageBox::ActionRole);
    edit->setObjectName("editProfile");
    box.addButton(tr("Close"), QMessageBox::RejectRole);
    box.setDefaultButton(databases);
    box.exec();
    if (box.clickedButton() == databases) manageSharedGeoData(this, validationExecutable_, {}, {});
    else if (box.clickedButton() == edit) editProfile(row);
}

void MainWindow::offerGeoDataReconnect() {
    if (!sessionActive_ || nativeSession_ || activeProfileId_.isEmpty()
        || sessionId_.isEmpty() || !geoDataReconnectProfileId_.isEmpty()) return;
    const QString instance = instance_;
    const QString sessionId = sessionId_;
    const QString profileId = activeProfileId_;
    QMessageBox box(QMessageBox::Question, tr("Bimeron"), tr("New databases were downloaded. Reconnect now?"),
                    QMessageBox::NoButton, this);
    box.setObjectName("geoDataReconnect");
    auto *now = box.addButton(tr("Now"), QMessageBox::AcceptRole);
    auto *later = box.addButton(tr("Later"), QMessageBox::RejectRole);
    box.setDefaultButton(later);
    box.setEscapeButton(later);
    if (isVisible() && !isMinimized()) {
        box.adjustSize();
        // Create the native window so its frame is included before placement.
        box.winId();
        const QRect frame = box.frameGeometry();
        box.move(frame.topLeft() + frameGeometry().center() - frame.center());
    }
    box.exec();
    if (box.clickedButton() != now) return;
    if (!sessionActive_ || instance_ != instance || sessionId_ != sessionId || activeProfileId_ != profileId) {
        appendLog(tr("GeoData reconnection canceled because the VPN session changed"));
        return;
    }
    reconnectActiveProfile(profileId);
}

void MainWindow::reconnectActiveProfile(const QString &profileId) {
    if (controlBlocked() || !helloReady_ || !operation_.isEmpty() || nativeSession_ || cleanupBlocked_ || state_ == "stopping") {
        appendLog(tr("GeoData reconnection canceled before stopping the VPN because the connection is busy"));
        return;
    }
    QString path;
    for (int row = 0; row < profiles_.size(); ++row)
        if (profiles_[row].id == profileId && packetProfile(row)) { path = profiles_[row].path; break; }
    if (path.isEmpty()) {
        appendLog(tr("GeoData reconnection canceled because the active profile is unavailable"));
        return;
    }
    // The existing stop-then-start path prepares the profile again with the new databases.
    pendingStartPath_ = path;
    geoDataReconnectProfileId_ = profileId;
    geoDataStopSessionId_ = sessionId_;
    operation_ = "stop";
    endSSHOperation();
    stopRequested_ = true;
    updateConnectionButton();
    poll();
}

void MainWindow::finishGeoDataReconnect(const QString &message) {
    if (geoDataReconnectProfileId_.isEmpty()) return;
    geoDataReconnectProfileId_.clear();
    geoDataStopSessionId_.clear();
    appendLog(message);
}

bool MainWindow::packetProfile(int row) const {
    const auto info = profileInfo(row);
    return info.backend == ProfileConnectionInfo::Backend::Packet && info.connectable;
}

QString MainWindow::nativeUnavailableReason() const {
    return tr("Native IKEv2 requires an approved Core/Desktop artifact pair and fresh admission.");
}

void MainWindow::confirmNativePreview() {
    const auto consent = nativeActions_.review();
    const auto snapshot = nativeActions_.snapshot();
    auto *dialog = ProfileEditorDialog::nativeConfirmation(this, consent.profile,
        consent.server, snapshot.profile.value("action").toString(), consent.generation != 0, consent.plan);
    if (dialog->exec() == QDialog::Accepted) nativeActions_.confirm(consent);
    else nativeActions_.cancel();
    delete dialog;
}

void MainWindow::bindNativeController(NativeIKEv2Session *controller) {
    // No production caller until protected installation approval is available.
    if (!controller || nativeOwnerBlocked_) return;
    nativeController_ = controller;
    nativeActions_.bind(controller);
    const QPointer<NativeIKEv2Session> guarded(controller);
    connect(controller, &NativeIKEv2Session::changed, this, [this, guarded] {
        if (guarded) showNativeSnapshot(nativeActions_.snapshot());
    });
    connect(controller, &QObject::destroyed, this, [this] {
        nativeController_.clear();
        showNativeSnapshot({}); // Disappearance never establishes cleanup.
    });
    showNativeSnapshot(controller->snapshot());
}

void MainWindow::showNativeSnapshot(const NativeIKEv2Session::Snapshot &snapshot) {
    // A snapshot never grants launch approval or absence.
    nativeOwnerBlocked_ = true;
    networkHintLabel_->hide();
    internetWarningLabel_->hide();
    const auto protection = [this](const QString &value) {
        if (value == "active") return tr("Active");
        if (value == "retained") return tr("Retained");
        if (value == "modified") return tr("Modified");
        if (value == "inactive") return tr("Inactive");
        return tr("Unknown");
    };
    QString state = tr("Connection state is unknown.");
    if (snapshot.ownerClosed) state = tr("Connection ended. Owner closure confirmed.");
    else if (snapshot.closureAccepted) state = tr("Connection ended. Waiting for owner closure.");
    else if (snapshot.authoritative) {
        if (snapshot.state == "connecting") state = tr("Connecting…");
        else if (snapshot.state == "connected") state = tr("Connected");
        else if (snapshot.state == "stopping") state = tr("Disconnecting…");
        else if (snapshot.state == "failed") state = tr("Native connection failed.");
        else if (snapshot.state == "disconnected") state = tr("Connection ended. Cleanup and closure must be confirmed.");
    }
    QString detail = tr("Traffic protection: %1. DNS protection: %2. Statistics are unavailable.")
        .arg(protection(snapshot.authoritative ? snapshot.wfp : QString{}),
             protection(snapshot.authoritative ? snapshot.dns : QString{}));
    if (snapshot.recoveryRequired) detail += " " + tr("Cleanup requires attention. New connections are blocked.");
    // Hypothetical private fixture only: current transport cannot emit error 775.
    if (snapshot.authoritative && snapshot.state == "failed" && snapshot.safeError == "775")
        detail += " " + tr("Connection failed with Windows error 775. The local cause is unknown.");
    else if (!snapshot.safeError.isEmpty()) detail += " " + tr("The native operation could not be completed.");
    if (nativeActions_.provisioning() || QStringList{"previewing", "previewed", "applying", "succeeded"}.contains(snapshot.operation)) {
        switch (nativeActions_.state()) {
        case NativeIKEv2Actions::State::Previewing: state = tr("Preparing Windows profile review..."); break;
        case NativeIKEv2Actions::State::Reviewable: state = tr("Windows profile plan is ready for review."); break;
        case NativeIKEv2Actions::State::Applying: state = tr("Applying Windows profile changes..."); break;
        case NativeIKEv2Actions::State::Succeeded: state = tr("Windows profile changes completed."); break;
        case NativeIKEv2Actions::State::Stale: state = tr("Windows profile plan changed. A fresh review is required."); break;
        case NativeIKEv2Actions::State::Failed: state = tr("Windows profile operation failed. Manual review is required."); break;
        default: state = tr("Windows profile outcome is unknown. Manual review is required."); break;
        }
        detail = tr("New connections remain blocked. Owner closure does not confirm recovery.");
    }
    nativeStatusLabel_->setText(state + "\n" + detail);
    nativeStatusLabel_->show();
    connectionLabel_->setWordWrap(true);
    connectionLabel_->setText(nativeStatusLabel_->text());
    if (tray_) {
        tray_->setIcon(trayIcon(false));
        tray_->setToolTip(tr("Bimeron — %1").arg(nativeStatusLabel_->text()));
    }
    if (trayStatusAction_) trayStatusAction_->setText(tr("Status: %1").arg(nativeStatusLabel_->text()));
    resetMeasurements();
    updateConnectionButton();
}

bool MainWindow::controlBlocked() const {
    return !pendingRestoreId_.isEmpty() || nativeOwnerBlocked_ || startupPreparationPending_ || manualStartInspection_ || development_->busy() || development_->failed() || coreUpdateCommand_
        || coreUpdateAwaitingResult_ || serviceCommandProcess_ || linuxServiceProcess_ || repairSession_ || quitRequested_;
}

bool MainWindow::cleanDisconnected() const {
    return state_ == "disconnected" && !sessionActive_ && !cleanupBlocked_;
}

// Core keeps reporting the last session's profile after failed/disconnected; that
// session is inactive and already cleaned up, so it no longer holds the profile.
bool MainWindow::profileHeldBySession(const QString &profileId) const {
    return !profileId.isEmpty() && profileId == activeProfileId_
        && (sessionActive_ || state_ == "connecting" || state_ == "connected"
            || state_ == "reconnecting" || state_ == "stopping");
}

bool MainWindow::canActivateProfile(int row) const {
    if (row < 0 || row >= profiles_.size() || !helloReady_ || statusNeeded_ || controlBlocked()
        || nativeSession_ || !operation_.isEmpty() || state_ == "stopping"
        || profileInfo(row).backend == ProfileConnectionInfo::Backend::NativeIKEv2) return false;
    const bool active = sessionActive_ || state_ == "connecting" || state_ == "connected" || state_ == "reconnecting";
    return (active && profiles_[row].id == activeProfileId_) || (!cleanupBlocked_ && packetProfile(row));
}

void MainWindow::probeValidationCli() {
    if (QCoreApplication::arguments().contains("--visual-check")) return;
    auto *process = new QProcess(this);
    const quint64 generation = connectionGeneration_;
    const QString executable = validationExecutable_;
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
        [this, process, generation, executable](int code, QProcess::ExitStatus status) {
        process->deleteLater();
        if (generation != connectionGeneration_ || executable != validationExecutable_) return;
        validationIdentity_ = {};
        if (code == 0 && status == QProcess::NormalExit) {
            validationIdentity_ = coreIdentity(QJsonDocument::fromJson(process->readAllStandardOutput().left(16384)).object());
        }
        updateCoreIdentity();
    });
    connect(process, &QProcess::errorOccurred, process, [process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) process->deleteLater();
    });
    connect(process, &QProcess::readyReadStandardError, process, [process] { process->readAllStandardError(); });
    connect(process, &QProcess::readyReadStandardOutput, process, [process] {
        if (process->bytesAvailable() > 16384) process->kill();
    });
    QTimer::singleShot(5000, process, [process] { if (process->state() != QProcess::NotRunning) { process->setProperty("probeTimedOut", true); process->kill(); } });
    process->start(executable, {"version"});
    probeXrayCapabilities();
}

void MainWindow::probeXrayCapabilities() {
    const QString executable = validationExecutable_;
    xrayCliExecutable_.clear();
    xrayCliSourceSyntax_ = false;
    auto *probe = new QProcess(this);
    connect(probe, &QProcess::readyReadStandardError, probe, [probe] { probe->readAllStandardError(); });
    connect(probe, &QProcess::readyReadStandardOutput, probe, [probe] {
        if (probe->bytesAvailable() > 16384) probe->kill();
    });
    connect(probe, &QProcess::errorOccurred, probe, [probe](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) probe->deleteLater();
    });
    connect(probe, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
        [this, probe, executable](int code, QProcess::ExitStatus status) {
            probe->deleteLater();
            if (validationExecutable_ != executable || status != QProcess::NormalExit || code != 0) return;
            const auto output = probe->readAllStandardOutput();
            if (output.size() > 16384) return;
            const auto advertised = QJsonDocument::fromJson(output).object();
            if (advertised.value("xrayJsonSubscription").toInt() == 1) {
                xrayCliExecutable_ = executable;
                xrayCliSourceSyntax_ = advertised.value("xrayJsonSourceSyntax").toInt() == 1;
            }
            updateConnectionButton();
        });
    QTimer::singleShot(5000, probe, [probe] { if (probe->state() != QProcess::NotRunning) probe->kill(); });
    probe->start(executable, {"capabilities"});
}

void MainWindow::updateCoreIdentity() {
    const auto describe = [this](const QJsonObject &identity) {
        return QString("%1; %2; %3/%4; %5").arg(identity.value("version").toString(tr("unknown")),
            identity.value("revision").toString(tr("unknown")), identity.value("platform").toString(tr("unknown")),
            identity.value("architecture").toString(tr("unknown")), identity.contains("modified")
                ? (identity.value("modified").toBool() ? tr("modified") : tr("unmodified")) : tr("unknown"));
    };
    coreVersionLabel_->setText(CoreIdentity::aboutText(runtimeIdentity_, validationIdentity_,
        QStringLiteral(BIMERON_PINNED_CORE_VERSION), QStringLiteral(BIMERON_PINNED_CORE_REVISION)));
    coreVersionLabel_->setToolTip(tr("Validation CLI: %1\nRuntime Core: %2").arg(describe(validationIdentity_), describe(runtimeIdentity_)));
}

void MainWindow::resetMeasurements() {
    statsClock_.invalidate();
    previousUp_ = previousDown_ = 0;
    trayTraffic_ = tr("Traffic: —");
    trafficLabel_->setText(trayTraffic_);
    sessionStatsLabel_->setText(tr("Unavailable"));
    if (trayTrafficAction_) trayTrafficAction_->setText(trayTraffic_);
}

#ifdef Q_OS_WIN
void MainWindow::renderWintunMode() {
    const bool serviceReady = helloReady_ && !development_->local();
    const bool legacy = serviceReady && !capabilities_.contains("wintun_adapter_modes");
    const bool saving = !pendingWintunMode_.isEmpty();
    const bool supported = serviceReady && capabilities_.value("wintun_adapter_modes") == QJsonValue(1);
    const QString mode = legacy ? QStringLiteral("per_connect")
        : !supported ? QString() : saving ? pendingWintunMode_ : wintunMode_;
    if (mode.isEmpty() && wintunModeButtons_->checkedButton()) {
        wintunModeButtons_->setExclusive(false);
        wintunModeButtons_->checkedButton()->setChecked(false);
        wintunModeButtons_->setExclusive(true);
    }
    for (auto *button : wintunModeButtons_->buttons()) {
        const bool selected = button->objectName() == mode;
        if (selected) button->setChecked(true);
        button->setFocusPolicy(selected ? Qt::StrongFocus : Qt::ClickFocus);
        button->setEnabled(supported && !wintunMode_.isEmpty());
    }
    wintunModeHint_->setText(wintunModeSaveFailed_ ? tr("Could not confirm that the VPN adapter mode was saved.")
        : saving ? tr("Saving…")
        : legacy ? tr("This version of Core uses this mode for all Wintun connections.")
        : mode.isEmpty() ? tr("VPN adapter modes are unavailable.")
        : tr("Applies to Wintun profiles on the next connection."));
}

bool MainWindow::wintunResetSupported() const {
    return helloReady_ && !development_->local() && !nativeOwnerBlocked_
        && capabilities_.value("wintun_adapter_reset") == QJsonValue(1);
}

bool MainWindow::wintunResetFresh() const {
    return wintunResetSupported() && !instance_.isEmpty() && !wintunAdapterToken_.isEmpty()
        && (wintunAdapterState_ == "idle" || wintunAdapterState_ == "active")
        && wintunAdapterReadAt_ >= 0 && pollClock_.elapsed() - wintunAdapterReadAt_ < 5000;
}

void MainWindow::renderWintunReset() {
    const bool supported = wintunResetSupported();
    wintunResetButton_->setEnabled(wintunResetFresh() && !wintunResetPending_ && !wintunResetConfirming_);
    const QString status = wintunResetPending_ ? tr("Resetting TUN adapter…")
        : !wintunResetFeedback_.isEmpty() ? wintunResetFeedback_
        : !supported ? tr("TUN adapter reset is unavailable.")
        : wintunAdapterState_ == "absent" ? tr("TUN adapter absent")
        : wintunAdapterState_ == "idle" ? tr("TUN adapter idle")
        : wintunAdapterState_ == "active" ? tr("TUN adapter active")
        : wintunAdapterState_ == "busy" ? tr("TUN adapter busy")
        : wintunAdapterState_ == "refreshing" ? tr("Checking TUN adapter state…")
        : tr("TUN adapter state unavailable");
    wintunResetStatus_->setText(status);
    wintunResetStatus_->setToolTip(status);
    wintunResetStatus_->setAccessibleName(status);
    emit wintunResetChanged();
}

void MainWindow::pollWintunReset(qint64 now) {
    if (!wintunAdapterToken_.isEmpty() && !wintunResetFresh()) {
        wintunAdapterToken_.clear();
        wintunAdapterState_.clear();
        renderWintunReset();
    }
    if (!wintunResetSupported() || wintunResetClient_.busy() || now < nextWintunResetRead_) return;
    nextWintunResetRead_ = now + 2000;
    wintunResetClient_.request("get_wintun_adapter_status");
}

void MainWindow::requestWintunReset(QWidget *parent) {
    if (!wintunResetFresh() || wintunResetPending_ || wintunResetConfirming_) return;
    const QString token = wintunAdapterToken_;
    const QString instance = instance_;
    const auto generation = connectionGeneration_;
    const bool active = wintunAdapterState_ == "active";
    wintunResetConfirming_ = true;
    renderWintunReset();
    QPointer<QMessageBox> prompt = new QMessageBox(QMessageBox::Warning,
        active ? tr("Disconnect VPN and reset the adapter?") : tr("Reset TUN adapter?"),
        tr("Bimeron will create a new adapter on the next connection."), QMessageBox::Cancel, parent);
    prompt->setObjectName("confirmWintunReset");
    auto *cancel = prompt->button(QMessageBox::Cancel);
    auto *reset = prompt->addButton(active ? tr("Disconnect and reset") : tr("Reset"), QMessageBox::DestructiveRole);
    reset->setAutoDefault(false);
    prompt->setDefaultButton(QMessageBox::Cancel);
    prompt->setEscapeButton(cancel);
    cancel->setFocus();
    prompt->exec();
    const bool confirmed = prompt && prompt->clickedButton() == reset;
    delete prompt.data();
    wintunResetConfirming_ = false;
    nextWintunResetRead_ = 0;
    if (!confirmed) {
        renderWintunReset();
        return;
    }
    if (!wintunResetFresh() || instance_ != instance || generation != connectionGeneration_
        || token != wintunAdapterToken_) {
        finishWintunReset("reset_wintun_adapter", {{"error", "wintun_adapter_changed"}});
        return;
    }
    wintunResetClient_.cancel();
    wintunResetFeedback_.clear();
    wintunResetPending_ = true;
    renderWintunReset();
    wintunResetClient_.request("reset_wintun_adapter", {{"wintun_adapter_token", token}}, 120000);
}

void MainWindow::finishWintunReset(const QString &command, const QJsonObject &response) {
    const QString error = response.value("error").toString();
    const bool sameService = wintunResetSupported() && response.value("instance") == QJsonValue(instance_);
    wintunAdapterState_.clear();
    wintunAdapterToken_.clear();
    wintunAdapterReadAt_ = -1;
    if (command == "reset_wintun_adapter") {
        wintunResetPending_ = false;
        if (sameService && error.isEmpty()) {
            wintunResetFeedback_.clear();
            wintunAdapterState_ = "refreshing";
        } else {
            wintunResetFeedback_ = error == "wintun_adapter_changed" || (!response.isEmpty() && !sameService)
                ? tr("The TUN adapter changed. Check its state before trying again.")
                : tr("Could not confirm the TUN adapter reset.");
        }
        nextWintunResetRead_ = 0;
    } else if (command == "get_wintun_adapter_status" && sameService && error.isEmpty()) {
        wintunAdapterState_ = response.value("wintun_adapter_state").toString();
        if (wintunAdapterState_ == "idle" || wintunAdapterState_ == "active") {
            wintunAdapterToken_ = response.value("wintun_adapter_token").toString();
            wintunAdapterReadAt_ = pollClock_.elapsed();
        }
    }
    renderWintunReset();
}
#endif

void MainWindow::clearStartTimeout() {
    if (startTimeoutMessage_.isEmpty()) return;
    startTimeoutMessage_.clear();
    updateCoreAvailability();
    if (tray_) tray_->setToolTip(tr("Bimeron — %1").arg(connectionLabel_->text()));
}

bool MainWindow::requestHello() {
    if (core_.busy()) return false;
    clearStartTimeout();
    return core_.request("hello");
}

void MainWindow::invalidateConnection(bool preserveServiceProbe) {
    clearStartTimeout();
    finishGeoDataReconnect(tr("GeoData reconnection interrupted while checking the Core connection"));
    connectionLabel_->setToolTip({});
    networkHintLabel_->hide();
    endSSHOperation();
    internetWarningLabel_->hide();
    sshAuthSupported_ = true;
    clearSSConf();
    ++connectionGeneration_;
    if (validationProcess_) {
        discardProcess(validationProcess_, this);
        validationProcess_ = nullptr;
    }
    core_.cancel();
    if (!preserveServiceProbe) {
        ++serviceProbeGeneration_;
        availabilityIpcCheckPending_ = false;
        availabilityIpcCheckQueued_ = false;
    }
    if (!preserveServiceProbe && serviceStatusProcess_) {
        discardProcess(serviceStatusProcess_, this);
        serviceStatusProcess_ = nullptr;
    }
    operation_.clear();
    pendingStartPath_.clear();
    startReadyPath_.clear();
    startWireGuardData_.clear();
    stopRequested_ = false;
    updateResidual_ = {};
    startReadyResume_ = {};
    retryNowRequested_ = false;
    reconnect_ = {};
    reconnectView_ = {};
    reconnectCause_.clear();
    renderReconnectView();
    helloReady_ = false;
    endpointPingSupported_ = false;
    syncEndpointPing();
    statusNeeded_ = true;
    capabilities_ = {};
#ifdef Q_OS_WIN
    residualResponseUntil_ = 0;
    wintunModeSaveFailed_ |= !pendingWintunMode_.isEmpty();
    pendingWintunMode_.clear();
    wintunMode_.clear();
    nextWintunModeRead_ = -1;
    renderWintunMode();
    if (!wintunResetPending_) wintunResetClient_.cancel();
    wintunAdapterState_.clear();
    wintunAdapterToken_.clear();
    nextWintunResetRead_ = 0;
    renderWintunReset();
#endif
    diagnostics_.advertise({});
    diagnosticSent_ = false;
    if (diagnosticCommand_ != "diagnostic_start") diagnosticCommand_.clear();
    refreshDiagnostics();
    daemonSessionGuards_ = false;
    runtimeIdentity_ = {};
    runningCoreVersion_.clear();
    updateCoreIdentity();
    instance_.clear();
    sessionId_.clear();
    eventCursor_ = 0;
    nextEvents_ = nextStatus_ = nextStats_ = 0;
    resetMeasurements();
    connectionLabel_->setText(tr("Connecting to core…"));
    updateConnectionButton();
    updateProfileAppearance();
    if (tray_) tray_->setIcon(trayIcon(false));
    if (trayMenu_) rebuildTrayMenu();
}

// Guidance for control_server_untrusted: the bundled Core's catalog text, or the
// same English text (translated like the catalog) when no catalog is available.
static QString untrustedServerGuidance(const CoreErrorCatalog &catalog) {
    const QString text = coreCodeText(catalog, QStringLiteral("control_server_untrusted"));
    return !text.isEmpty() ? text : QCoreApplication::translate("MainWindow",
        "Could not verify the background VPN service. Update Bimeron Core to match this version of the application, then try again.");
}

void MainWindow::connectionFailure(const QString &command, CoreClient::Failure reason, const QString &message) {
    if ((command == "auth_pending" || command == "auth_reply")
        && (!sshAttemptActive_ || sshRequestGeneration_ != sshGeneration_)) return;
    if (nativeOwnerBlocked_) return;
    if (command == "stop") finishGeoDataReconnect(tr("GeoData reconnection failed while waiting for Core to stop the VPN"));
    if (command == "start") finishGeoDataReconnect(tr("GeoData reconnection failed while waiting for Core to start the VPN"));
    ipcObservedAt_ = QDateTime::currentMSecsSinceEpoch();
    availabilityIpcCheckPending_ = availabilityIpcCheckQueued_;
    availabilityFailure_ = reason;
    startupIpcChecked_ = true;
    invalidateConnection(true);
    if (!startupPreparationPending_) autoConnectAttempted_ = true;
    reconnectProfileAfterUpdate_.clear();
    if (coreUpdateAwaitingResult_ || !reconnectResultProfileId_.isEmpty()) {
        coreUpdateAwaitingResult_ = false;
        expectedCoreVersionAfterUpdate_.clear();
        reconnectResultProfileId_.clear();
        reportCoreUpdateResult(tr("Core connection could not be verified; reconnection was canceled"));
    }
    static const int delays[]{1000, 2000, 5000, 10000};
    retryAt_ = pollClock_.elapsed() + delays[qMin(retryCount_++, 3)];
    if (command == "start" && reason == CoreClient::Failure::Timeout) startTimeoutMessage_ = message;
    const QString text = reason == CoreClient::Failure::AccessDenied ? tr("Access to Core was denied")
        : reason == CoreClient::Failure::Incompatible ? tr("The GUI and core protocol versions are incompatible")
        : reason == CoreClient::Failure::Untrusted ? tr("The service needs to be updated or repaired")
        : !startTimeoutMessage_.isEmpty() ? startTimeoutMessage_ : tr("Core unavailable");
    connectionLabel_->setText(text);
    connectionLabel_->setStyleSheet(themedStyle("color: #c62828; font-weight: 500"));
    if (tray_) { tray_->setIcon(trayIcon(false)); tray_->setToolTip(tr("Bimeron — %1").arg(text)); }
    if (lastCoreError_ != message) {
        // Identity failures use the Core catalog guidance, like Status.LastError.
        if (reason == CoreClient::Failure::Untrusted || reason == CoreClient::Failure::ServiceNotRunning)
            appendLog(tr("Core: %1 (%2)").arg(untrustedServerGuidance(errorCatalog()), QStringLiteral("control_server_untrusted")));
        appendLog(message);
        lastCoreError_ = message;
    }
    updateConnectionButton();
    if (trayMenu_) rebuildTrayMenu();
    if (quitRequested_) { quitRequested_ = false; if (tray_) tray_->show(); showWindow(); }
}

bool MainWindow::xrayValidationSupported() const {
    return !xrayCliExecutable_.isEmpty() && xrayCliExecutable_ == validationExecutable_;
}

bool MainWindow::xraySourceSyntaxSupported() const {
    return xrayValidationSupported() && xrayCliSourceSyntax_;
}

bool MainWindow::xrayConnectionSupported() const {
    return xrayValidationSupported() && capabilities_.value("xrayJsonSubscription").toInt() == 1;
}

void MainWindow::startSubscription(int index) {
    if (!xrayConnectionSupported() || cleanupBlocked_ || (state_ != "disconnected" && state_ != "failed")) return;
    const auto source = subscriptions_.at(index);
    if (source.selected < 0 || !source.diagnostics.value(source.selected).isEmpty()
        || (!source.normalized.isEmpty() && !xraySourceSyntaxSupported())) return;
    const quint64 generation = connectionGeneration_;
    auto *process = new QProcess(this);
    validationProcess_ = process;
    operation_ = "validate";
    updateConnectionButton();
    configureXrayCommand(process, xraySourceSyntaxSupported() ? source.payload : XraySubscription::coreSource(source.payload),
        2 * XraySubscription::MaxBytes);
    const auto finished = [this, process, source, index, generation](int code, QProcess::ExitStatus status) {
        if (validationProcess_ != process || generation != connectionGeneration_) return;
        validationProcess_ = nullptr;
        process->deleteLater();
        operation_.clear();
        const auto output = process->readAllStandardOutput();
        const auto entry = code == 0 && status == QProcess::NormalExit && output.size() <= 2 * XraySubscription::MaxBytes
            ? XraySubscription::importedEntry(output, source.entries.size(), source.selected) : QJsonObject{};
        if (entry.isEmpty() || !entry.contains("record")) {
            const auto reason = entry.value("diagnostic").toObject().value("code").toString();
            static const QSet<QString> codes{"entry_invalid", "duplicate_key", "unsupported_xray_feature",
                "unresolved_outbound_tag", "missing_geodata"};
            const QString detail = codes.contains(reason) ? tr("Core rejected the selected Xray JSON profile (%1).").arg(reason)
                : tr("Core could not import the selected Xray JSON profile.");
            appendLog(detail);
            connectionLabel_->setText(detail);
        } else if (index < subscriptions_.size() && subscriptions_[index].runtimeId == source.runtimeId
                   && subscriptions_[index].payload == source.payload
                   && subscriptions_[index].selected == source.selected && xrayConnectionSupported()
                   && !controlBlocked() && helloReady_ && !statusNeeded_ && !sessionActive_
                   && !cleanupBlocked_ && (state_ == "disconnected" || state_ == "failed")) {
            QString error;
            startReadyPath_ = store_.writeSubscriptionRecord(entry.value("record").toObject(), &error);
            if (startReadyPath_.isEmpty()) {
                appendLog(error);
                connectionLabel_->setText(tr("Could not save the private Xray JSON record."));
            } else {
                xrayStartIdentity_ = {ProfileStore::identity(startReadyPath_), instance_, source.runtimeId,
                    source.payload, source.entries.at(source.selected).toObject(), source.selected};
                startReadyXray_ = true;
                startReadyResume_ = {};
                startWireGuardData_.clear();
                startUsesGeoData_ = false;
                operation_ = "start";
            }
        }
        updateConnectionButton();
        poll();
    };
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, finished);
    connect(process, &QProcess::errorOccurred, this, [finished](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finished(-1, QProcess::CrashExit);
    });
    QTimer::singleShot(20000, process, [process] { if (process->state() != QProcess::NotRunning) process->kill(); });
    process->start(validationExecutable_, {"subscription", "import"});
}

void MainWindow::toggleConnection() {
    const int source = openSubscription_ >= 0 && sender() == subscriptionConnectButton_
        ? openSubscription_ : selectedSubscription();
    if (source >= 0 && !xrayConnectionSupported()) return;
    if (controlBlocked() || !helloReady_ || statusNeeded_ || !operation_.isEmpty() || nativeSession_) return;
    const int row = profileList_->currentItem() && profileList_->currentItem()->isSelected()
        && profileList_->currentRow() < profiles_.size() ? profileList_->currentRow() : -1;
    if (state_ == "unknown" || state_ == "stopping") return;
    clearSSConf();
    autoConnectAttempted_ = true;
    const bool held = reconnectView_.holdDisconnect;
    const bool active = held || sessionActive_ || state_ == "connected" || state_ == "connecting"
        || state_ == "reconnecting";
    if (active) {
        pendingStartPath_.clear();
        if (!held && row >= 0 && profiles_[row].id != activeProfileId_ && packetProfile(row) && !cleanupBlocked_)
            pendingStartPath_ = profiles_[row].path;
        operation_ = "stop";
        endSSHOperation();
        stopRequested_ = true;
        updateConnectionButton();
        poll();
    } else if (source >= 0) {
        startSubscription(source);
    } else if (row >= 0 && !cleanupBlocked_) {
        startProfile(row, {}, true);
    }
}

void MainWindow::requestStatus() {
    core_.request("status", !ssconfSent_ ? QJsonObject{} : QJsonObject{{"ssconf_operation", ssconfOperation_}});
}

void MainWindow::clearSSConf() {
    if (!ssconfOperation_.isEmpty() && !startReadyPath_.isEmpty()) {
        startReadyPath_.clear();
        operation_.clear();
    }
    ssconfSent_ = false;
    ssconfOperation_.clear();
    ssconfPath_.clear();
    ssconfSeen_.clear();
    ssconfInstance_.clear();
    ssconfReadyConsent_.clear();
    if (ssconfDialog_) ssconfDialog_->reject();
}

void MainWindow::handleSSConfStatus(const QJsonObject &status) {
    if (!ssconfSent_) return;
    if (instance_ != ssconfInstance_ || state_ == "disconnected") {
        clearSSConf();
        return;
    }
    if (state_ != "failed") return;
    const auto challenge = status.value("SSConfConsent").toObject();
    const QString id = challenge.value("id").toString();
    const QString from = challenge.value("from").toString(), to = challenge.value("to").toString();
    const auto origin = [](const QString &value) {
        const QUrl url(value, QUrl::StrictMode);
        return url.isValid() && url.scheme() == "https" && !url.host().isEmpty()
            && !url.authority().contains('@') && url.path().isEmpty() && !url.hasQuery() && !url.hasFragment();
    };
    if (status.value("LastError") != QJsonValue("ssconf_redirect_consent_required")
        || id.isEmpty() || !origin(from) || !origin(to)) {
        clearSSConf();
        return;
    }
    if (ssconfSeen_.contains(id)) return;
    if (ssconfDialog_) { clearSSConf(); return; }
    ssconfSeen_.insert(id);
    const auto operation = ssconfOperation_;
    auto *box = new QMessageBox(QMessageBox::Question, tr("SSConf redirect"),
        tr("Allow an SSConf request from %1 to %2?").arg(from, to), QMessageBox::Yes | QMessageBox::No, this);
    ssconfDialog_ = box;
    box->setTextFormat(Qt::PlainText);
    box->setDefaultButton(QMessageBox::No);
    box->setAttribute(Qt::WA_DeleteOnClose);
    connect(box, &QDialog::finished, this, [this, operation, id](int result) {
        ssconfDialog_.clear();
        if (ssconfOperation_ != operation) return;
        const int row = profileList_->currentRow();
        if (result != QMessageBox::Yes || row < 0 || row >= profiles_.size()
            || !profileList_->currentItem()->isSelected() || QFileInfo(profiles_[row].path).absoluteFilePath() != ssconfPath_
            || !startProfile(row, {}, true, id)) clearSSConf();
    });
    box->open();
}

bool MainWindow::startProfile(int row, QJsonObject resume, bool manual, QString consent) {
    if (consent.isEmpty()) clearSSConf();
    if (controlBlocked() || !helloReady_ || statusNeeded_ || !operation_.isEmpty()
        || (cleanupBlocked_ && (resume.isEmpty() || resume != updateResidual_))
        || nativeSession_ || sessionActive_ || (state_ != "disconnected" && state_ != "failed")) return false;
    if (row < 0 || row >= profiles_.size())
        return false;
    const auto info = profileInfo(row);
    if (!packetProfile(row)) return false;
    const QString blocker = geoDataBlocker(row);
    if (!blocker.isEmpty()) { reportUnavailableProfile(row, blocker); return false; }
    QString sharedError;
    if (!prepareSharedGeoData(profiles_[row].path, &sharedError)) {
        reportUnavailableProfile(row, sharedError); return false;
    }
    QFile profileFile(profiles_[row].path);
    if (!profileFile.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, tr("Profile unavailable"), profileFile.errorString());
        return false;
    }
    const QByteArray profileBytes = profileFile.read(64 * 1024 + 1);
    const QString profileText = QString::fromUtf8(profileBytes);
    if (profileBytes.size() > 64 * 1024) return false;
    if (profileText.contains(QRegularExpression(QStringLiteral("(?m)^\\s*\\[IKEv2\\]\\s*$")))) {
        QMessageBox::warning(this, tr("Feature not supported"), tr("Native IKEv2 requires a separate foreground backend"));
        return false;
    }
    activeFileProtocol_.clear();
    QByteArray wireGuardData;
    bool probed = true;
    const bool wireGuardFile = readWireGuard(profiles_[row].path, profileText, &wireGuardData, &probed);
    if (!wireGuardFile && !probed) {
        QMessageBox::warning(this, tr("Profile unavailable"), tr("Core could not identify the configuration file of this profile. Check that Core is available and try again."));
        return false;
    }
    const QString keyReference = ProfileStore::keyFileReference(profileText);
    const bool managedWireGuard = ProfileStore::managedKeyFile(profiles_[row].path, keyReference);
    if (managedWireGuard && !wireGuardFile) {
        const auto path = ProfileStore::keyFilePath(profiles_[row].path, keyReference);
        std::error_code error;
        const auto status = std::filesystem::symlink_status(std::filesystem::path(path.toStdU16String()), error);
        if (status.type() == std::filesystem::file_type::not_found
            && (!error || error == std::errc::no_such_file_or_directory)) {
            QMessageBox::warning(this, tr("Profile unavailable"),
                tr("The WireGuard configuration file was not found. Add the profile again or restore the file."));
            return false;
        }
    }
    if ((wireGuardFile || managedWireGuard) && !WireGuardCore::serviceSupported(capabilities_)) {
        QMessageBox::warning(this, tr("Feature not supported"), tr("The running Core does not support WireGuard and AmneziaWG. Start or update Core."));
        return false;
    }
    if (managedWireGuard && !wireGuardFile) {
        QMessageBox::warning(this, tr("Profile unavailable"), tr("The selected Core cannot open this WireGuard configuration. Check the profile file or update Core."));
        return false;
    }
    if (wireGuardFile && !WireGuardCore::serviceSupportsReserved(capabilities_)) {
        const auto inspection = WireGuardCore::inspect(validationExecutable_, ProfileStore::keyFileText(wireGuardData));
        const bool requiresReserved = WireGuardCore::hasReserved(inspection.object);
        if (!inspection.answered() || inspection.format() != "wireguard"
            || (!inspection.fieldsError().isEmpty() && !requiresReserved)) {
            QMessageBox::warning(this, tr("Profile unavailable"), tr("Core could not identify the configuration file of this profile. Check that Core is available and try again."));
            return false;
        }
        if (requiresReserved) {
            QMessageBox prompt(QMessageBox::Information, tr("Feature not supported"),
                tr("The running Core does not support WireGuard Reserved. Update Core before connecting."),
                QMessageBox::Cancel, this);
            prompt.setObjectName("wireGuardReservedUpdate");
            auto *update = prompt.addButton(tr("Manage Core"), QMessageBox::ActionRole);
            prompt.exec();
            if (prompt.clickedButton() == update) openCoreManagement();
            return false;
        }
    }
    const QString wireGuard = wireGuardLabel(row);
    if (!wireGuard.isEmpty()) activeFileProtocol_ = wireGuard;
    else if (!keyReference.isEmpty()) {
        QFile keyFile(ProfileStore::keyFilePath(profiles_[row].path, keyReference));
        if (ProfileStore::localRegularFile(keyFile.fileName()) && keyFile.open(QIODevice::ReadOnly)) {
            QString key = QString::fromUtf8(keyFile.read(64 * 1024)).trimmed();
            if (key.startsWith(QChar::ByteOrderMark)) key.remove(0, 1);
            activeFileProtocol_ = ProfileStore::connectionInfo("[AccessKey]\nKey = " + key).protocol;
        }
    }
    QString sshFileError;
    if (!ProfileStore::sshFilesReadable(profileText, profiles_[row].path, &sshFileError)) {
        QMessageBox::warning(this, tr("SSH files unavailable"), sshFileError.isEmpty()
            ? tr("The profile dependency file is unavailable.") : sshFileError);
        return false;
    }
    const QString mode = routingInterfaceValue(profileText, "Mode", "vpn");
    if (!resume.isEmpty() && (mode != "vpn" ||
        routingInterfaceValue(profileText, "KillSwitch", "false") != "true")) return false;
    const bool onlyAllowedIPs = routingAllowedIPsOnly(profileText);
    const QString routingConflict = routingCompatibilityError(profileText, capabilities_);
    if (!routingConflict.isEmpty()) {
        QMessageBox::warning(this, tr("Feature not supported"), routingConflict);
        return false;
    }
    QString unsupported;
    if (mode == "vpn" && !capabilities_.value("vpn").toBool()) unsupported = tr("system VPN");
    else if (mode == "proxy" && !capabilities_.value("proxy").toBool()) unsupported = tr("local SOCKS5");
    else if (!onlyAllowedIPs
             && QRegularExpression(R"((?im)^\s*Domain\s*=)").match(profileText).hasMatch() && !capabilities_.value("domain_split").toBool()) unsupported = tr("domain rules");
    else if (!onlyAllowedIPs
             && QRegularExpression(R"((?im)^\s*CIDR\s*=)").match(profileText).hasMatch() && !capabilities_.value("ip_split").toBool()) unsupported = tr("IP/CIDR rules");
    else if (mode == "vpn" && !capabilities_.value("ipv6").toBool()
             && routingInterfaceValue(profileText, "IPv6", "enable") != "disable") unsupported = tr("IPv6");
    else if (routingInterfaceValue(profileText, "KillSwitch", "false") == "true" && !capabilities_.value("kill_switch").toBool()) unsupported = tr("kill switch");
    if (!unsupported.isEmpty()) {
        QMessageBox::warning(this, tr("Feature not supported"), tr("The current core build does not support: %1.").arg(unsupported));
        return false;
    }
    const QString path = QFileInfo(profiles_[row].path).absoluteFilePath();
    const QString executable = validationExecutable_;
    const quint64 generation = connectionGeneration_;
    if (manual && consent.isEmpty() && capabilities_.value("ssconfRedirectConsent") == QJsonValue(1)
        && !instance_.isEmpty()) {
        quint32 random[8];
        QRandomGenerator::system()->fillRange(random);
        ssconfOperation_ = QString::fromLatin1(QByteArray(reinterpret_cast<const char *>(random), sizeof(random)).toHex());
        ssconfInstance_ = instance_;
        ssconfPath_ = path;
    }
    const QString operation = ssconfOperation_;
    operation_ = "validate";
    updateConnectionButton();
    auto *process = new QProcess(this);
    validationProcess_ = process;
    process->setProgram(executable);
    const bool geoValidation = !GeoDataSelection::requiredKinds(profileText).isEmpty();
    process->setArguments(geoValidation ? QStringList{"validate", "--json", path} : QStringList{"validate", path});
    connect(process, &QProcess::readyReadStandardOutput, this, [process, geoValidation] {
        const QByteArray chunk = process->readAllStandardOutput();
        if (!geoValidation) return;
        const QByteArray output = process->property("validationOutput").toByteArray() + chunk;
        if (output.size() > 65536) { process->setProperty("outputLimit", true); process->kill(); }
        else process->setProperty("validationOutput", output);
    });
    connect(process, &QProcess::readyReadStandardError, this, [process] { process->readAllStandardError(); });
    const auto sharedPaths = GeoDataSelection::instance()->paths();
    const auto finished = [this, process, path, generation, profileBytes, geoValidation, sharedPaths,
                           wireGuardFile, wireGuardData, keyReference, resume, operation, consent](int code, QProcess::ExitStatus status) {
        if (validationProcess_ != process || generation != connectionGeneration_) return;
        validationProcess_ = nullptr;
        process->deleteLater();
        operation_.clear();
        QFile current(path);
        QByteArray currentKey;
        const bool unchanged = current.open(QIODevice::ReadOnly) && current.read(64 * 1024 + 1) == profileBytes
            && (!wireGuardFile || (ProfileStore::readKeyFile(path, keyReference, &currentKey) && currentKey == wireGuardData));
        const QString geoError = geoValidation && sharedPaths != GeoDataSelection::instance()->paths()
            ? tr("Shared databases changed during validation. Start the connection again.")
            : geoValidation ? geoDataValidationError(process->property("validationOutput").toByteArray() + process->readAllStandardOutput()) : QString();
        if (status != QProcess::NormalExit || code != 0 || process->property("outputLimit").toBool() || !geoError.isEmpty()) {
            appendLog(geoError.isEmpty() ? tr("Core rejected the configuration. Check the key and profile settings.") : geoError);
            if (!reconnectResultProfileId_.isEmpty())
                reportCoreUpdateResult(tr("Core was updated, but profile validation failed; reconnection was canceled"));
            reconnectResultProfileId_.clear();
        } else if (ExternalProbe::requiresUpgrade(QString::fromUtf8(profileBytes), capabilities_, validationExecutable_)) {
            appendLog(tr("Update Core to use external internet check settings."));
        } else if (unchanged && operation == ssconfOperation_ && !controlBlocked() && helloReady_ && !statusNeeded_ && !sessionActive_
                   && (resume.isEmpty() ? !cleanupBlocked_ : resume == updateResidual_)
                   && (state_ == "disconnected" || state_ == "failed")) {
            for (const auto &profile : profiles_) {
                if (QFileInfo(profile.path).absoluteFilePath() == path && QFileInfo::exists(path)) {
                    startReadyPath_ = path;
                    ssconfReadyConsent_ = consent;
                    startWireGuardData_ = wireGuardFile ? wireGuardData : QByteArray();
                    startReadyResume_ = resume;
                    startReadyXray_ = false;
                    startUsesGeoData_ = geoValidation; startSharedPaths_ = sharedPaths;
                    operation_ = "start";
                    break;
                }
            }
        }
        if (startReadyPath_.isEmpty() && !reconnectResultProfileId_.isEmpty()) {
            reconnectResultProfileId_.clear();
            reportCoreUpdateResult(tr("Core was updated, but reconnection was canceled"));
        }
        if (startReadyPath_.isEmpty()) {
            clearSSConf();
            finishGeoDataReconnect(tr("GeoData reconnection failed during profile validation"));
        }
        updateConnectionButton();
        poll();
    };
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, finished);
    connect(process, &QProcess::errorOccurred, this, [finished](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finished(-1, QProcess::CrashExit);
    });
    QTimer::singleShot(20000, process, [this, process, generation] {
        if (validationProcess_ == process && generation == connectionGeneration_) process->kill();
    });
    process->start();
    return true;
}

void MainWindow::poll() {
    if (!pendingRestoreId_.isEmpty()) return;
    advanceStartupPreparation();
    updateCoreAvailability();
    if (!helloReady_ && pollClock_.elapsed() >= nextServiceInspection_) {
        nextServiceInspection_ = pollClock_.elapsed() + 10000;
        refreshServiceStatus();
    }
    if (development_->busy() || development_->failed() || coreUpdateCommand_
        || serviceCommandProcess_ || linuxServiceProcess_ || quitRequested_) return;
    if (nativeOwnerBlocked_) return;
    if (availabilityIpcCheckQueued_) {
        availabilityIpcCheckQueued_ = false;
        statusNeeded_ = true;
        if (helloReady_) requestStatus();
        else requestHello();
        return;
    }
    const qint64 now = pollClock_.elapsed();
#ifdef Q_OS_WIN
    // Status can hold the engine lifecycle lock during a residual probe.
    const bool deferPoll = repairConsentPending_ && serviceProofEnabled() && updateResidual_.isEmpty();
    if (deferPoll && !helloReady_) return;
    const bool pauseOptional = proofRestoreAction() && settingsRetry_->isVisible()
        && (proofClientsBusy() || now < proofPollResumeAt_);
    if (!deferPoll && !pauseOptional) pollWintunReset(now);
#endif
    if (core_.busy()) return;
    if (!helloReady_) {
        if (now >= retryAt_) requestHello();
        return;
    }
    if (stopRequested_ && !nativeSession_) {
        if (!geoDataStopSessionId_.isEmpty() && statusNeeded_) {
            requestStatus();
            return;
        }
        endSSHOperation();
        stopRequested_ = false;
        QJsonObject guard;
        if (!geoDataStopSessionId_.isEmpty()) {
            if (!sessionActive_ || sessionId_ != geoDataStopSessionId_ || activeProfileId_ != geoDataReconnectProfileId_) {
                pendingStartPath_.clear();
                operation_.clear();
                finishGeoDataReconnect(tr("GeoData reconnection canceled because the VPN session changed"));
                updateConnectionButton();
                return;
            }
            if (capabilities_.value("daemon_session_guards").toBool())
                guard = {{"instance", instance_}, {"session", geoDataStopSessionId_}};
            geoDataStopSessionId_.clear();
        }
        core_.request("stop", guard, 120000);
        return;
    }
#ifdef Q_OS_WIN
    if (!pendingWintunMode_.isEmpty()) {
        core_.request("set_wintun_adapter_mode", {{"wintun_adapter_mode", pendingWintunMode_}});
        return;
    }
    if (!deferPoll && !pauseOptional && nextWintunModeRead_ >= 0 && now >= nextWintunModeRead_) {
        nextWintunModeRead_ = -1;
        core_.request("get_wintun_adapter_mode");
        return;
    }
#endif
    if (retryNowRequested_) {
        retryNowRequested_ = false;
#ifdef Q_OS_WIN
        const auto target = std::exchange(retryNowTarget_, {});
        if (target.first != instance_ || target.second != sessionId_) {
            updateConnectionButton();
            return;
        }
#endif
        // The pause may have ended while the request waited for the client.
        if (reconnectView_.retryNow) {
            // Guarded like stop: Core rejects it for another instance or session.
            QJsonObject guard;
            if (!instance_.isEmpty() && !sessionId_.isEmpty())
                guard = {{"instance", instance_}, {"session", sessionId_}};
            core_.request(ReconnectPolicy::Ipc::reconnectNowCommand, guard);
            return;
        }
    }
    if (statusNeeded_) { requestStatus(); return; }
    if (!startReadyPath_.isEmpty()) {
        const QString path = startReadyPath_;
        startReadyPath_.clear();
        QJsonObject resume;
        resume.swap(startReadyResume_);
        const bool xray = startReadyXray_;
        startReadyXray_ = false;
        QFile file(path);
        const QString profileText = file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.read(64 * 1024 + 1)) : QString();
        const auto info = ProfileStore::connectionInfo(profileText);
        QByteArray currentKey;
        const auto wireGuardData = std::exchange(startWireGuardData_, QByteArray());
        const bool sameKey = wireGuardData.isEmpty()
            || (ProfileStore::readKeyFile(path, ProfileStore::keyFileReference(profileText), &currentKey) && currentKey == wireGuardData);
        if (!controlBlocked() && (resume.isEmpty() ? !cleanupBlocked_ : resume == updateResidual_) && !sessionActive_ && !nativeSession_
            && sameKey
            && (!startUsesGeoData_ || startSharedPaths_ == GeoDataSelection::instance()->paths())
            && (state_ == "disconnected" || state_ == "failed")
            && QFileInfo::exists(path) && (xray ? xrayConnectionSupported()
                : info.backend == ProfileConnectionInfo::Backend::Packet && info.connectable)) {
            if (!QSettings().value("logs/keepPrevious", true).toBool()) log_->clear();
            // With the kill switch, start returns after protection is installed and a
            // handover waits for the previous cleanup; Core recommends 2 minutes.
            QJsonObject request{{"config", path}};
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
            if (!xray && info.interfaceMode == "proxy") {
                DesktopSocksAuthBackend backend;
                auto binding = profileAuthBinding(ProfileStore::identity(path), backend);
                if (!prepareLocalSocksStart(binding, secureSocksStart && resume.isEmpty()
                        && !ProfileEditorDialog::hasManualSocksAuth(profileText), request)) {
                    operation_.clear();
                    const auto error = tr("Local SOCKS5 authentication is unavailable. Check the profile credentials before reconnecting.");
                    appendLog(error);
                    finishGeoDataReconnect(error);
                    if (!reconnectResultProfileId_.isEmpty()) reportCoreUpdateResult(error);
                    reconnectResultProfileId_.clear();
                    updateConnectionButton();
                    return;
                }
            }
#endif
            if (resume.isEmpty()) {
                if (request.contains("socks_auth") || xray || (!wireGuardData.isEmpty() && daemonSessionGuards_ && !instance_.isEmpty()))
                    request.insert("instance", instance_);
                if (!xray && !ssconfOperation_.isEmpty() && ssconfPath_ == path && ssconfInstance_ == instance_) {
                    request.insert("instance", instance_);
                    ssconfSent_ = true;
                    request.insert("ssconf_operation", ssconfOperation_);
                    if (!ssconfReadyConsent_.isEmpty())
                        request.insert("ssconf_consent_id", std::exchange(ssconfReadyConsent_, QString()));
                }
                beginSSHOperation(request);
                core_.request("start", request, 120000);
            } else {
                attemptedResumeProfile_ = resume.value("residual_profile").toString();
                resume.insert("config", path);
                beginSSHOperation(resume);
                core_.request("resume_update", resume, 120000);
            }
        } else {
            operation_.clear();
            clearSSConf();
            finishGeoDataReconnect(tr("GeoData reconnection canceled before starting the updated profile"));
            if (!reconnectResultProfileId_.isEmpty()) {
                reconnectResultProfileId_.clear();
                reportCoreUpdateResult(tr("Core was updated, but reconnection was canceled"));
            }
        }
        return;
    }
    if (sshReplyReady_ && !sshOperation_.isEmpty() && !nativeSession_) {
        sshReplyReady_ = false;
        const QJsonObject arguments{{"ssh_operation", sshOperation_}, {"challenge_id", sshChallenge_}, {"answers", sshAnswers_}};
        sshAnswers_ = {};
        sshRequestGeneration_ = sshGeneration_;
        core_.request("auth_reply", arguments);
        return;
    }
    // Prefer the oldest due read so delayed status/events cannot starve authentication.
    if (!nativeSession_ && sshAttemptActive_ && sshAuthSupported_ && now >= nextSSHAuth_
        && nextSSHAuth_ <= nextStatus_ && nextSSHAuth_ <= nextEvents_
        && (state_ == "connecting" || state_ == "reconnecting")) {
        nextSSHAuth_ = now + 1000;
        QJsonObject request;
        if (!sshOperation_.isEmpty()) request.insert("ssh_operation", sshOperation_);
        sshRequestGeneration_ = sshGeneration_;
        core_.request("auth_pending", request);
        return;
    }
#ifdef Q_OS_WIN
    if (deferPoll) return;
#endif
    if (pollDiagnostics(now)) return;
#ifdef Q_OS_WIN
    if (pauseOptional) return;
#endif
    if (now >= nextStatus_) {
        nextStatus_ = now + 2000;
        requestStatus();
    } else if (now >= nextEvents_) {
        nextEvents_ = now + 1000;
        core_.request("events", {{"after", static_cast<qint64>(eventCursor_)}});
    } else if (state_ == "connected" && !nativeSession_ && now >= nextStats_) {
        nextStats_ = now + 1000;
        core_.request(sessionBoundStats_ ? "stats_snapshot" : "stats");
    }
}

void MainWindow::renderEndpointPing() {
    endpointPingRefresh_->setText(endpointPingResult_.isEmpty() ? tr("Ping —") : endpointPingResult_);
    endpointPingRefresh_->setEnabled(!endpointPingBinding_.isEmpty() && !endpointPingClient_.busy());
}

void MainWindow::syncEndpointPing(bool refresh) {
    const bool connected = helloReady_ && !statusNeeded_ && state_ == "connected" && sessionActive_
        && sessionMode_ == "vpn" && !nativeSession_ && !nativeOwnerBlocked_
        && !instance_.isEmpty() && !sessionId_.isEmpty() && !activeProfileId_.isEmpty();
    QJsonObject binding;
    if (connected && endpointPingSupported_ && !controlBlocked() && operation_.isEmpty()) {
        binding = {{"instance", instance_}, {"session", sessionId_}, {"attempt", statsAttempt_},
                   {"profile_id", activeProfileId_}};
    }
    const bool bindingChanged = binding != endpointPingBinding_;
    if (bindingChanged) {
        endpointPingTimer_->stop();
        endpointPingClient_.cancel();
        endpointPingResult_.clear();
        endpointPingBinding_ = binding;
    }
    if ((refresh || bindingChanged) && !binding.isEmpty() && !endpointPingClient_.busy()) {
        endpointPingTimer_->start();
        auto arguments = binding;
        arguments.remove("profile_id");
        endpointPingClient_.request("endpoint_ping", arguments);
    }
    endpointPingRefresh_->setVisible(!binding.isEmpty());
    renderEndpointPing();
}

void MainWindow::finishEndpointPing(const QJsonObject &response) {
    if (response.contains("id") && response.value("id") != endpointPingClient_.lastRequestId()) return;
    auto binding = endpointPingBinding_;
    syncEndpointPing();
    if (binding.isEmpty() || binding != endpointPingBinding_) return;
    endpointPingResult_.clear();
    const auto result = response.value("endpoint_ping").toObject();
    const auto status = response.value("status").toObject();
    const auto session = status.value("Session").toObject();
    const auto instance = response.value("instance");
    if (response.value("error").toString().isEmpty() && instance == binding.value("instance")
        && result.value("instance") == instance && result.value("session") == binding.value("session")
        && result.value("attempt") == binding.value("attempt")
        && status.value("State") == "connected" && session.value("active").toBool()
        && session.value("mode") == "vpn" && session.value("profile_id") == binding.value("profile_id")
        && session.value("id") == binding.value("session") && status.value("Attempt") == binding.value("attempt")) {
        const auto outcome = result.value("outcome").toString();
        if (outcome == "measured") {
            const auto elapsed = result.value("elapsed_us").toInteger(-1);
            if (elapsed >= 1000) {
                endpointPingResult_ = tr("%1 ms").arg(elapsed / 1000 + (elapsed % 1000 >= 500));
            } else if (elapsed >= 995) {
                endpointPingResult_ = tr("%1 ms").arg(1);
            } else if (elapsed >= 0) {
                const auto hundredths = qMax<qint64>(1, (elapsed + 5) / 10);
                QString fraction = QStringLiteral("%1").arg(hundredths, 2, 10, QLatin1Char('0'));
                if (fraction.endsWith(QLatin1Char('0'))) fraction.chop(1);
                endpointPingResult_ = tr("0.%1 ms").arg(fraction);
            }
        }
    }
    renderEndpointPing();
}

void MainWindow::handleDiagnosticGeneration(const QString &command, const QJsonObject &status, const QJsonObject &response) {
    if (!diagnosticDialog_) return;
    const auto binding = VpnDiagnostics::generation(instance_, status);
    const bool eligible = !development_->local() && !nativeSession_ && sessionActive_ && sessionMode_ == "vpn"
        && state_ == "connected";
    const bool becameEligible = eligible && !diagnosticEligible_;
    diagnosticEligible_ = eligible;
    if (binding != diagnostics_.binding) {
        const bool interrupted = diagnostics_.active();
        diagnostics_ = {};
        diagnostics_.binding = binding;
        diagnosticArguments_ = {};
        diagnosticCommand_.clear();
        diagnosticSent_ = false;
        diagnosticMessage_ = interrupted ? tr("The connection changed. The previous check was interrupted.") : QString();
        diagnosticHelloNeeded_ = command != "hello" && eligible;
        diagnosticSample_ = {};
        nextDiagnostic_ = 0;
    }
    if (becameEligible && command != "hello") diagnosticHelloNeeded_ = true;
    if (!eligible) diagnostics_.advertise({});
    if (command == "hello") {
        diagnosticHelloNeeded_ = false;
        diagnostics_.archivedJob = !development_->local() && response.value("diagnostic_report_available").toBool()
            ? response.value("diagnostic_report_job_id").toString() : QString();
        diagnostics_.advertise(eligible ? response.value("diagnostics").toObject() : QJsonObject());
    }
    if (diagnostics_.available && !response.value("diagnostic").toObject().isEmpty())
        diagnostics_.acceptJob(response.value("diagnostic").toObject());
    if (command == "diagnostic_snapshot" && response.value("error").toString().isEmpty()) {
        diagnostics_.acceptWarning(response.value("diagnostic_warning").toObject());
    }
    measureDiagnosticSlot();
    refreshDiagnostics();
}

void MainWindow::measureDiagnosticSlot() {
    if (!diagnostics_.available || !diagnostics_.active()) return;
    const auto job = diagnostics_.job;
    const auto slot = job.value("slot").toObject();
    const auto slotId = slot.value("slot_id").toString();
    const auto id = job.value("job_id").toString();
    const auto deadline = QDateTime::fromString(slot.value("deadline").toString(), Qt::ISODateWithMs).toMSecsSinceEpoch();
    if (id.isEmpty() || id.size() > 128 || slotId.isEmpty() || slotId.size() > 64
        || deadline <= QDateTime::currentMSecsSinceEpoch() || slot.value("record_type").toString() != "A") return;
    if (deadline > QDateTime::currentMSecsSinceEpoch() + 5000) return;
    QSettings settings;
    settings.beginGroup("diagnostics/probe");
    const QString token = instance_ + "/" + id;
    auto claimed = settings.value("job").toString() == token ? settings.value("slots").toStringList() : QStringList();
    if (claimed.contains(slotId) || claimed.size() >= 16) return;
    claimed.append(slotId);
    settings.setValue("job", token);
    settings.setValue("slots", claimed);
    settings.sync();
    if (settings.status() != QSettings::NoError) return;
    const auto binding = diagnostics_.binding;
    QPointer<MainWindow> self(this);
    // Each slot has an exclusive catalogue pair. Claim before lookup so reopening cannot repeat the first query.
    QThreadPool::globalInstance()->start([self, slot, id, deadline, binding] {
        const auto result = DiagnosticDns::measure(slot, {});
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, result, id, deadline, binding] {
            if (!self || !self->diagnostics_.active() || self->diagnostics_.binding != binding
                || self->diagnostics_.job.value("job_id").toString() != id
                || QDateTime::currentMSecsSinceEpoch() >= deadline) return;
            self->diagnosticSample_ = result;
            self->diagnosticSample_.insert("job_id", id);
            self->diagnosticSample_.insert("instance", self->instance_);
            self->diagnosticSampleDeadline_ = deadline;
            self->poll();
        }, Qt::QueuedConnection);
    });
}

void MainWindow::queueDiagnostic(const QString &command, const QString &kind) {
    const bool archivedReport = command == "diagnostic_report" && !diagnostics_.archivedJob.isEmpty();
    if ((!diagnostics_.available && !archivedReport) || !diagnosticCommand_.isEmpty()) return;
    QJsonObject arguments{{"instance", instance_}};
    if (command == "diagnostic_start") {
        if (!diagnostics_.actions.contains(kind) || diagnostics_.active()) return;
        arguments = diagnostics_.binding;
        arguments.insert("kind", kind);
        arguments.insert("retry_key", QUuid::createUuid().toString(QUuid::Id128));
    } else if (command == "diagnostic_ping") {
        if (!diagnostics_.actions.contains("ping")) return;
        arguments = diagnostics_.binding;
    } else if (command == "diagnostic_stop") {
        if (!diagnostics_.active()) return;
        arguments.insert("job_id", diagnostics_.job.value("job_id"));
    } else if (command == "diagnostic_report") {
        diagnostics_.resetPages();
        if (diagnostics_.available && diagnostics_.job.contains("job_id")
            && !(archivedReport && diagnostics_.job.value("phase").toString() == "interrupted"))
            arguments.insert("job_id", diagnostics_.job.value("job_id"));
    } else return;
    diagnosticArguments_ = arguments;
    diagnosticCommand_ = command;
    diagnosticMessage_.clear();
    refreshDiagnostics();
    poll();
}

bool MainWindow::pollDiagnostics(qint64 now) {
    if (!diagnosticDialog_) return false;
    if (diagnosticHelloNeeded_) {
        diagnosticHelloNeeded_ = false;
        return requestHello();
    }
    if (!diagnostics_.available && (diagnosticCommand_ != "diagnostic_report" || diagnostics_.archivedJob.isEmpty())) return false;
    if (!diagnosticSample_.isEmpty()) {
        const auto arguments = std::exchange(diagnosticSample_, QJsonObject());
        if (QDateTime::currentMSecsSinceEpoch() < diagnosticSampleDeadline_
            && core_.request("diagnostic_sample", arguments)) return true;
    }
    if (!diagnosticCommand_.isEmpty() && !diagnosticSent_) {
        diagnosticSent_ = true;
        if (core_.request(diagnosticCommand_, diagnosticArguments_)) return true;
        diagnosticSent_ = false;
    }
    if (now >= nextDiagnostic_ && now < nextStatus_ && now < nextEvents_ && now < nextStats_) {
        nextDiagnostic_ = now + (diagnostics_.active() ? 500 : 3000);
        return core_.request("diagnostic_snapshot", {{"instance", instance_}});
    }
    return false;
}

void MainWindow::diagnosticReply(const QString &command, const QJsonObject &response) {
    const auto error = response.value("error").toString();
    const bool requested = command == diagnosticCommand_;
    if (requested) {
        diagnosticSent_ = false;
        diagnosticCommand_.clear();
        diagnosticArguments_ = {};
    }
    if (!error.isEmpty()) {
        if (error == "owner_denied") {
            diagnostics_ = {};
            diagnosticMessage_ = tr("Access to Core was denied");
        } else if (error == "stale_binding" || error == "stale_instance") {
            statusNeeded_ = true;
            diagnosticMessage_ = tr("The connection changed. The previous check was interrupted.");
        } else if (error == "stale_cursor" && !diagnostics_.reportCursor.isEmpty()) {
            queueDiagnostic("diagnostic_report");
        } else if (error == "unknown_command") {
            diagnostics_.advertise({});
        } else {
            diagnosticMessage_ = tr("The requested action could not be completed.");
        }
    } else if (command == "diagnostic_ping") {
        diagnostics_.acceptPing(response.value("ping").toObject());
    } else if (command == "diagnostic_report") {
        if (!diagnostics_.acceptPage(response.value("report").toObject())) {
            diagnostics_.resetPages();
            diagnosticMessage_ = tr("The report could not be read.");
        } else if (diagnostics_.reportCursor.isEmpty()) {
            const QString header = tr("Desktop %1 · %2 · %3").arg(QCoreApplication::applicationVersion(),
                QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture());
            diagnostics_.report.prepend(header + "\n");
        } else {
            diagnosticCommand_ = command;
            diagnosticArguments_ = {{"instance", instance_}, {"job_id", diagnostics_.reportJob},
                                    {"cursor", diagnostics_.reportCursor}};
        }
    }
    refreshDiagnostics();
}

void MainWindow::refreshDiagnostics() {
    if (!diagnosticStatus_) return;
    const auto &job = diagnostics_.job;
    const QString phase = job.value("phase").toString();
    const QString step = job.value("step").toString();
    const bool active = diagnostics_.available && diagnostics_.active();
    const bool pending = !diagnosticCommand_.isEmpty();
    const QMap<QString, QString> steps{
        {"quick", tr("Checking the connection…")}, {"dns_series", tr("Checking DNS over five minutes…")},
        {"dns_nodata", tr("DNS returned no IPv4 address.")}, {"dns_nxdomain", tr("The DNS name does not exist.")},
        {"dns_timeout", tr("The DNS request timed out.")}, {"dns_error", tr("The DNS request failed.")},
        {"check_incomplete", tr("The DNS check is incomplete.")},
        {"system_address_received", tr("Windows received an IPv4 address.")},
        {"no_applicable_repair", tr("No applicable repair was found.")},
        {"bind_10055_confirmed", tr("Windows could not allocate a local port.")},
        {"owner_unconfirmed", tr("The service responsible could not be confirmed.")},
        {"udp_only_timeout", tr("The UDP DNS query timed out.")}, {"site_tls_failure", tr("The TLS connection failed.")},
        {"repair", tr("Repair in progress…")}, {"service_start_failed", tr("The service could not be restarted.")},
        {"interval_passed", tr("The DNS check passed for the full interval.")},
        {"slots_missed", tr("The DNS check is incomplete.")}, {"dns_failure", tr("Some DNS requests failed.")},
        {"interval_with_nodata", tr("The interval completed with addressless DNS replies.")},
        {"profile_changed", tr("The active profile changed.")}, {"service_restarted", tr("Core restarted.")}};
    QString summary = steps.value(step);
    if (phase == "stopping") summary = tr("Stopping…");
    if (phase == "stopped") summary = tr("Stopped");
    if (!job.isEmpty() && summary.isEmpty()) summary = tr("Diagnostic details are unavailable.");
    diagnosticSummary_->setText(summary);
    diagnosticSummary_->setVisible(!summary.isEmpty());
    diagnosticStatus_->setText(!diagnosticMessage_.isEmpty() ? diagnosticMessage_ : !summary.isEmpty() ? summary :
        diagnostics_.available ? tr("Ready to check the connection.") : tr("Diagnostics are unavailable for this connection."));
    const auto outcomes = job.value("outcomes").toObject();
    if (!outcomes.isEmpty()) {
        const auto count = [&](const char *key) {
            const auto n = outcomes.value(key).toInteger(-1);
            return n >= 0 ? QString::number(n) : tr("Unavailable");
        };
        diagnosticStatus_->setText(diagnosticStatus_->text() + "\n"
            + tr("Address %1 · No address %2 · NXDOMAIN %3 · Timeout %4 · Error %5 · Missed %6")
                .arg(count("address"), count("nodata"), count("nxdomain"), count("timeout"), count("error"), count("missed")));
    }
    if (auto *close = diagnosticDialog_->findChild<QDialogButtonBox *>())
        close->button(QDialogButtonBox::Close)->setText(active ? tr("Run in background") : tr("Close"));
    for (auto it = diagnosticButtons_.begin(); it != diagnosticButtons_.end(); ++it) {
        const bool visible = it.key() == "stop" ? active : diagnostics_.actions.contains(it.key()) && !active;
        it.value()->setVisible(visible);
        it.value()->setEnabled(!pending && phase != "stopping");
    }
    if (diagnostics_.bindWarning)
        diagnosticStatus_->setText(diagnosticStatus_->text() + "\n" + steps.value("bind_10055_confirmed"));
    const bool confirmed = diagnostics_.bindWarning || step == "bind_10055_confirmed";
    diagnosticFix_->setVisible(confirmed && !active && diagnostics_.actions.contains("repair"));
    diagnosticFix_->setEnabled(!pending);
    const int total = job.value("total_slots").toInt();
    diagnosticProgress_->setVisible(active || diagnosticCommand_ == "diagnostic_start");
    diagnosticProgress_->setRange(0, qMax(0, total));
    diagnosticProgress_->setValue(job.value("completed_slots").toInt());
    diagnosticPing_->setVisible(diagnostics_.actions.contains("ping"));
    diagnosticPing_->setEnabled(!pending);
    const QString outcome = diagnostics_.ping.value("outcome").toString();
    const QString ping = diagnosticCommand_ == "diagnostic_ping" ? tr("Measuring…")
        : outcome == "measured" ? tr("Ping %1 ms").arg(diagnostics_.ping.value("elapsed_ms").toInteger())
        : outcome == "timeout" ? tr("Ping timed out") : outcome == "unavailable" ? tr("Ping unavailable") : tr("Ping");
    diagnosticPing_->setText(ping);
    const QString target = diagnostics_.ping.value("node").toString();
    const QString method = diagnostics_.ping.value("method").toString();
    const QString description = outcome == "unavailable" && method.isEmpty() ? tr("TCP latency measurement is unavailable for this transport.")
        : target.isEmpty() && !diagnosticEndpoint_.isEmpty() ? tr("Measure TCP connection time to %1").arg(diagnosticEndpoint_)
        : target.isEmpty() ? tr("Measure latency to the active VPN endpoint")
        : tr("Latency to %1 using %2").arg(target, method);
    diagnosticPing_->setAccessibleName(description);
    diagnosticPing_->setToolTip(description);
    if (diagnosticReport_->toPlainText() != diagnostics_.report) diagnosticReport_->setPlainText(diagnostics_.report);
    copyReport_->setEnabled(!diagnostics_.report.isEmpty());
    saveReport_->setEnabled(!diagnostics_.report.isEmpty());
}

void MainWindow::handleReply(const QString &command, const QJsonObject &response) {
    if (nativeOwnerBlocked_ || !pendingRestoreId_.isEmpty()) return;
    if ((command == "auth_pending" || command == "auth_reply")
        && (!sshAttemptActive_ || sshRequestGeneration_ != sshGeneration_)) return;
    const bool wasReady = helloReady_ && !statusNeeded_ && operation_.isEmpty();
    const QString previousSession = sessionId_;
    const QString newInstance = response.value("instance").toString();
    if (newInstance.isEmpty()) {
        connectionFailure(command, CoreClient::Failure::InvalidResponse, tr("Incompatible response from core"));
        return;
    }
    if (!instance_.isEmpty() && newInstance != instance_ && command.startsWith("diagnostic_")) {
        diagnosticSent_ = false;
        statusNeeded_ = true;
        return;
    }
    if (!instance_.isEmpty() && newInstance != instance_) {
        const bool checkingAvailability = availabilityIpcCheckPending_;
        const bool queuedAvailability = availabilityIpcCheckQueued_;
        invalidateConnection();
        availabilityIpcCheckPending_ = checkingAvailability;
        availabilityIpcCheckQueued_ = queuedAvailability;
        autoConnectAttempted_ = true;
        retryAt_ = 0;
        appendLog(tr("Core was restarted"));
    }
    instance_ = newInstance;
    sshAuthSupported_ = sshUnsupportedInstance_ != instance_;
    if (recoveryVerified_ && recoveredInstance_ != instance_) recoveryVerified_ = false;
    if (command != "hello" && !helloReady_) {
        if (quitRequested_) connectionFailure(command, CoreClient::Failure::InvalidResponse,
            tr("Core cleanup could not be confirmed; check Core before quitting"));
        else poll();
        return;
    }
    const QString error = response.value("error").toString();
    if (error == "unsupported_protocol") {
        connectionFailure(command, CoreClient::Failure::Incompatible, tr("The GUI and core protocol versions are incompatible"));
        return;
    }
    bool checkingService = availabilityIpcCheckPending_;
#ifdef Q_OS_WIN
    checkingService = checkingService || availabilityVerificationDeadline_ || awaitingRepairStatus_;
#endif
    if (checkingService && !error.isEmpty() && (command == "hello" || command == "status")) {
        connectionFailure(command, CoreClient::Failure::InvalidResponse, tr("Incompatible response from core"));
        return;
    }
    const auto status = response.value("status").toObject();
    if (!QStringList{"disconnected", "connecting", "connected", "reconnecting", "stopping", "failed"}
            .contains(status.value("State").toString())) {
        connectionFailure(command, CoreClient::Failure::InvalidResponse, tr("Incompatible response from core"));
        return;
    }
    if (command == "hello" && error.isEmpty()) {
        helloReady_ = true;
        endpointPingSupported_ = response.value("endpoint_ping_version") == QJsonValue(1);
        availabilityFailure_ = CoreClient::Failure::Transport;
        statusNeeded_ = true;
        retryCount_ = 0;
        capabilities_ = response.value("capabilities").toObject();
#ifdef Q_OS_WIN
        nextWintunModeRead_ = !development_->local() && capabilities_.value("wintun_adapter_modes") == QJsonValue(1) ? 0 : -1;
        renderWintunMode();
        nextWintunResetRead_ = 0;
        renderWintunReset();
        msiCoordinator_ = MsiCoordinatorLaunch::descriptor(response);
        const auto launchArgs = QCoreApplication::arguments();
        const int rejoin = launchArgs.indexOf("--msi-origin-rejoin");
        if (!msiRejoinAttempted_ && !development_->local() && !msiCoordinator_.isEmpty() &&
            rejoin > 0 && launchArgs.count("--msi-origin-rejoin") == 1) {
            msiRejoinAttempted_ = true;
            const auto op = launchArgs.value(rejoin + 1);
            auto association = std::make_unique<QLocalSocket>(this);
            if (MsiGuiConsent::restartOrigin(op, newInstance, true, association.get())) {
                msiOriginAssociation_ = association.release();
                msiEnrolledOperation_ = op;
                msiEnrolledInstance_ = newInstance;
            }
        }
#endif
        sessionBoundStats_ = response.value("session_bound_stats").toBool();
        daemonSessionGuards_ = response.value("daemon_session_guards").toBool();
        runtimeIdentity_ = coreIdentity(response.value("core").toObject());
        ipcObservedAt_ = QDateTime::currentMSecsSinceEpoch();
        runningCoreVersion_ = runtimeIdentity_.value("version").toString();
        const QString version = runningCoreVersion_;
        updateCoreIdentity();
        // A staged update applies only to the service instance and Core version it was prepared for.
        if (!runningCoreVersion_.isEmpty())
            updater_.discardStagedUnless(runningCoreVersion_, instance_, betaUpdatesCheck_->isChecked());
        if (!coreUpdateCheckStarted_ && !version.isEmpty() && updater_.available()) {
            coreUpdateCheckStarted_ = true;
            QTimer::singleShot(3000, this, [this] {
                checkCoreUpdate();
            });
            auto *updateTimer = new QTimer(this);
            updateTimer->setInterval(24 * 60 * 60 * 1000);
            connect(updateTimer, &QTimer::timeout, this, [this] {
                checkCoreUpdate();
            });
            updateTimer->start();
        }
    }
    if (command.startsWith("diagnostic_") && !diagnostics_.binding.isEmpty()
        && diagnostics_.binding != VpnDiagnostics::generation(instance_, status)) {
        diagnosticCommand_.clear();
        diagnosticArguments_ = {};
        diagnosticSent_ = false;
        statusNeeded_ = true;
        refreshDiagnostics();
        return;
    }
    if ((command == "start" || command == "resume_update") && !error.isEmpty()) {
        endSSHOperation();
        if (error == "ssh_client_update_required") appendLog(tr("Update Bimeron Desktop to use interactive SSH authentication."));
    }
    handleStatus(status);
#ifdef Q_OS_WIN
    // Events also carry state. Only a successful status renews this evidence for one IPC timeout.
    if (command == "hello" || !reconnect_.residualProtection) residualResponseUntil_ = 0;
    else if (command == "status")
        residualResponseUntil_ = error.isEmpty() && !availabilityIpcCheckQueued_ ? pollClock_.elapsed() + 5000 : 0;
#endif
    if (state_ == "connected" || state_ == "reconnecting" || state_ == "stopping") clearSSConf();
    handleDiagnosticGeneration(command, status, response);
#ifdef Q_OS_WIN
    if (command == "get_wintun_adapter_mode" || command == "set_wintun_adapter_mode") {
        const bool saving = command == "set_wintun_adapter_mode";
        const QString mode = response.value("wintun_adapter_mode").toString();
        const auto buttons = wintunModeButtons_->buttons();
        const bool valid = error.isEmpty() && std::any_of(buttons.cbegin(), buttons.cend(),
            [&](const QAbstractButton *button) { return button->objectName() == mode; })
            && (!saving || mode == pendingWintunMode_);
        wintunMode_ = valid ? mode : QString();
        if (saving) {
            pendingWintunMode_.clear();
            wintunModeSaveFailed_ = !valid;
        }
        nextWintunModeRead_ = valid ? -1 : saving ? 0 : pollClock_.elapsed() + 5000;
        renderWintunMode();
        QTimer::singleShot(0, this, &MainWindow::poll);
        return;
    }
#endif
    if (command.startsWith("diagnostic_")) {
        diagnosticReply(command, response);
        return;
    }
    const bool rejectedStart = (command == "start" || command == "resume_update")
        && (error == "session_start_failed" || error == "kill_switch_held");
    QStringList startDetails;
    bool recoveryRequired = (command == "stop" && !error.isEmpty()) || (command == "start" && error.endsWith("_run_recover"));
    if (rejectedStart) {
        const QString reason = ReconnectPolicy::startFailureReason(response);
        if (!reason.isEmpty()) {
            const QString cause = coreCodeText(errorCatalog(), reason);
            startDetails << (cause.isEmpty() ? reason : cause);
        }
        const QString protection = status.value(ReconnectPolicy::Ipc::killSwitch).toString();
        if (protection == ReconnectPolicy::Ipc::holding) startDetails << tr("Protection is held by the current VPN session");
        else if (protection == ReconnectPolicy::Ipc::active) startDetails << tr("VPN protection is active");
        else if (protection == ReconnectPolicy::Ipc::residual) startDetails << ReconnectPolicy::residualProtectionText();
        recoveryRequired = reason.endsWith("_run_recover") || protection == ReconnectPolicy::Ipc::residual;
    }
    if (command == "resume_update") {
        operation_.clear();
        statusNeeded_ = true;
        if (recoveryRequired) {
            cleanupBlocked_ = true;
            autoConnectAttempted_ = true;
            if (serviceRecoveryButton_) serviceRecoveryButton_->show();
        }
        if (!error.isEmpty()) appendLog(tr("Core did not accept the protected VPN resume. Checking service state."));
        if (!startDetails.isEmpty()) appendLog(startDetails.join('\n'));
        updateConnectionButton();
        QTimer::singleShot(0, this, &MainWindow::poll);
        return;
    }
    if (command == "auth_pending" || command == "auth_reply") {
        if (error == "unknown_command") {
            sshAuthSupported_ = false;
            sshUnsupportedInstance_ = instance_;
            clearSSHAuthentication();
        } else if (!error.isEmpty()) {
            clearSSHAuthentication();
            statusNeeded_ = true;
            appendLog(tr("SSH authentication could not be completed. Check the connection state."));
        } else if (command == "auth_pending" && sshAttemptActive_ && sshOperation_.isEmpty()) {
            if (!response.value("auth").toObject().isEmpty()) {
                endSSHOperation();
                appendLog(tr("Update Bimeron Core to use interactive SSH authentication."));
            }
        } else if (command == "auth_pending" && sshAttemptActive_) {
            handleSSHAuthentication(response.value("auth").toObject());
        }
        return;
    }
    if (command == "status") {
        availabilityIpcCheckPending_ = availabilityIpcCheckQueued_;
#ifdef Q_OS_WIN
        // A confirmed residual ends an ordinary start as unavailable, even if the shorter dialog check timed out.
        if (verifyingServiceStart_ && availabilityVerificationDeadline_ > pollClock_.elapsed()
            && !availabilityIpcCheckQueued_ && cleanupBlocked_ && reconnect_.residualProtection && updateResidual_.isEmpty()) {
            availabilityVerificationDeadline_ = 0;
            availabilityVerificationFailed_ = true;
            if (coreManagementResult_ == ServiceWindowResult::Timeout && coreManagement_->isVisible())
                coreManagementResult_ = ServiceWindowResult::Current;
        }
        // A timeout ends the progress indicator. Only a fresh status can clear the failure.
        if (awaitingRepairStatus_) {
            repairStatusSeen_ = true;
            if (awaitingRecoveryInstance_.isEmpty()) {
                if (!cleanupBlocked_ && serviceReadyState(status)) awaitingRepairStatus_ = false;
            } else if (instance_ == awaitingRecoveryInstance_ && !development_->local()
                       && !availabilityIpcCheckQueued_ && pendingRestoreId_.isEmpty()
                       && !development_->interruptedCleanupRequired() && cleanRecoveryStatus(status)) {
                // A stale cleanup failure in hello can have rearmed the block.
                cleanupBlocked_ = false;
                awaitingRepairStatus_ = false;
                awaitingRecoveryInstance_.clear();
                serviceRecoveryButton_->hide();
                proofMark("readiness", "clean", proofStageStarted_);
            }
        }
#endif
        statusNeeded_ = false;
        nextStatus_ = pollClock_.elapsed() + 2000;
    }
    if (!error.isEmpty()) {
        if (command == "stats" || command == "stats_snapshot") {
            resetMeasurements();
            if (error == "unknown_command") sessionBoundStats_ = false;
            return;
        }
        if (command == "start" || command == "stop") {
            const bool geoDataReconnect = !geoDataReconnectProfileId_.isEmpty();
            const bool staleGeoDataStop = geoDataReconnect && command == "stop"
                && (error == "stale_session" || error == "stale_instance");
            finishGeoDataReconnect(command == "stop" ? tr("GeoData reconnection failed while stopping the VPN")
                                                       : tr("GeoData reconnection failed while starting the VPN"));
            operation_.clear();
            startReadyPath_.clear();
            startWireGuardData_.clear();
            pendingStartPath_.clear();
            if (!reconnectResultProfileId_.isEmpty())
                reportCoreUpdateResult(tr("Core was updated, but reconnection failed"));
            reconnectResultProfileId_.clear();
            if (staleGeoDataStop) {
                statusNeeded_ = true;
                updateConnectionButton();
                QTimer::singleShot(0, this, &MainWindow::poll);
                return;
            }
        }
        if (recoveryRequired) {
            cleanupBlocked_ = true;
            autoConnectAttempted_ = true;
            if (serviceRecoveryButton_) serviceRecoveryButton_->show();
        }
        if (command == "events" && error == "invalid_cursor") {
            eventCursor_ = 0;
            statusNeeded_ = true;
        } else {
            if (command == "hello") {
                connectionFailure(command, CoreClient::Failure::InvalidResponse, tr("Incompatible response from core"));
                return;
            }
            if (command == "start" && error == "session_already_running") {
                // A repeated start of the running profile: Core keeps that session; reread status.
                const QString text = coreCodeText(errorCatalog(), error);
                appendLog(tr("Core: %1 (%2)").arg(text.isEmpty() ? tr("A session is already running") : text, error));
            } else if (command == "start" || command == "stop" || command == "shutdown") showCoreError(response, startDetails);
            else if (command == ReconnectPolicy::Ipc::reconnectNowCommand || lastCoreError_ != error) {
                appendLog(coreConnectionProblemText(errorCatalog(), error));
                if (command != ReconnectPolicy::Ipc::reconnectNowCommand) lastCoreError_ = error;
            }
            if (command != "status") statusNeeded_ = true;
            if (command == "shutdown") { quitRequested_ = false; if (tray_) tray_->show(); showWindow(); }
        }
    } else if (command == "shutdown") {
        if (cleanDisconnected()) {
            if (tray_) tray_->hide();
            QApplication::quit();
        } else {
            quitRequested_ = false;
            if (tray_) tray_->show();
            showWindow();
            appendLog(tr("Core cleanup could not be confirmed; check Core before quitting"));
        }
    } else if (command == "start") {
        operation_.clear();
        statusNeeded_ = true;
        finishGeoDataReconnect(tr("Core accepted the VPN start with the updated GeoData selection"));
    } else if (command == ReconnectPolicy::Ipc::reconnectNowCommand) {
        statusNeeded_ = true;
    } else if (command == "stop") {
        operation_.clear();
        stopRequested_ = false;
        const QString path = pendingStartPath_;
        pendingStartPath_.clear();
        bool starting = false;
        if (cleanDisconnected() && !path.isEmpty()) {
            for (int row = 0; row < profiles_.size(); ++row) {
                if (profiles_[row].path == path && (geoDataReconnectProfileId_.isEmpty()
                    || profiles_[row].id == geoDataReconnectProfileId_)) {
                    profileList_->setCurrentRow(row);
                    starting = startProfile(row, {}, geoDataReconnectProfileId_.isEmpty());
                    break;
                }
            }
        }
        if (!starting) finishGeoDataReconnect(cleanDisconnected()
            ? tr("GeoData reconnection failed while preparing the updated profile")
            : tr("GeoData reconnection canceled because VPN cleanup was not confirmed"));
    } else if ((command == "stats" || command == "stats_snapshot") && state_ == "connected" && !nativeSession_) {
        if (sessionId_ != previousSession) { resetMeasurements(); return; }
        const auto snapshot = response.value("stats_snapshot").toObject();
        if (command == "stats_snapshot" && (sessionId_.isEmpty() || snapshot.value("status").toObject() != status)) {
            resetMeasurements();
            return;
        }
        const auto stats = command == "stats_snapshot" ? snapshot.value("counters").toObject()
                                                      : response.value("stats").toObject();
        if (stats.isEmpty() || stats.value("unavailable").toBool()) { resetMeasurements(); return; }
        const qint64 up = stats.value("bytes_up").toInteger(-1);
        const qint64 down = stats.value("bytes_down").toInteger(-1);
        const bool complete = up >= 0 && down >= 0;
        const bool baseline = complete && statsClock_.isValid() && up >= previousUp_ && down >= previousDown_;
        const double seconds = baseline ? statsClock_.elapsed() / 1000.0 : 0;
        QString speed = tr("Unavailable");
        if (seconds > 0) {
            const double rate = ((double(up) - previousUp_) + (double(down) - previousDown_)) / seconds;
            speed = humanBytes(static_cast<qint64>(qMin(rate, double(std::numeric_limits<qint64>::max() / 2)))) + "/s";
        }
        if (complete) statsClock_.start();
        else statsClock_.invalidate();
        previousUp_ = up;
        previousDown_ = down;
        trayTraffic_ = tr("Traffic: ↑ %1  ↓ %2  ·  %3").arg(up >= 0 ? humanBytes(up) : tr("Unavailable"),
            down >= 0 ? humanBytes(down) : tr("Unavailable"), speed);
        trafficLabel_->setText(trayTraffic_);
        const auto count = [&stats, this](const char *key) {
            const qint64 value = stats.value(key).toInteger(-1);
            return value < 0 ? tr("Unavailable") : QString::number(value);
        };
        const auto row = [&](const QString &protocol, const char *active, const char *total, const char *failed) {
            return QStringLiteral("<tr><th>%1</th><td>%2</td><td>%3</td><td>%4</td></tr>")
                .arg(protocol, count(active), count(total), count(failed));
        };
        const auto profile = status.value("Session").toObject().value("profile_name").toString(tr("Unavailable")).toHtmlEscaped();
        sessionStatsLabel_->setText(tr("Current session: %1").arg(profile)
            + QStringLiteral("<table cellspacing='6'><tr><th></th><th>%1</th><th>%2</th><th>%3</th></tr>")
                  .arg(tr("Active now"), tr("Total"), tr("Errors"))
            + row("TCP", "tcp_active", "tcp_total", "tcp_failed")
            + row("UDP", "udp_active", "udp_total", "udp_failed") + QStringLiteral("</table>")
            + tr("DNS: %1 requests / %2 errors").arg(count("dns_queries"), count("dns_failed"))
            + QStringLiteral("<br>") + (activeProxyMode()
                ? tr("Routes: proxy %1, direct %2, blocked %3")
                : tr("Routes: VPN %1, direct %2, blocked %3"))
                .arg(count("routed_proxy"), count("routed_direct"), count("routed_block")));
        if (trayTrafficAction_)
            trayTrafficAction_->setText(trayTraffic_);
    } else if (command == "events") {
        const qint64 cursor = response.value("cursor").toInteger();
        if (cursor >= 0) eventCursor_ = static_cast<quint64>(cursor);
        if (response.value("dropped").toBool()) {
            nextDiagnostic_ = 0;
            appendLog(tr("Some events were missed; reloading state from Core"));
            statusNeeded_ = true;
        }
        for (const auto &item : response.value("events").toArray()) {
            const auto event = item.toObject().value("event").toObject();
            if (event.value("Code").toString() == "diagnostic_changed") nextDiagnostic_ = 0;
            appendLog(safeCoreEvent(event.value("Code").toString(), event.value("Message").toString()));
        }
    }
    if (command == "status" && error.isEmpty()) {
        if (operation_.isEmpty()) handleSSConfStatus(status);
        completeSynchronization();
    }
    updateConnectionButton();
    if (trayMenu_ && wasReady != (helloReady_ && !statusNeeded_ && operation_.isEmpty())) rebuildTrayMenu();
    if (statusNeeded_ || availabilityIpcCheckQueued_ || stopRequested_ || !startReadyPath_.isEmpty())
        QTimer::singleShot(0, this, &MainWindow::poll);
}

void MainWindow::completeSynchronization() {
#ifdef Q_OS_WIN
    if (!attemptedResumeProfile_.isEmpty() && sessionActive_ && activeProfileId_ == attemptedResumeProfile_
        && reconnect_.sessionProtected && !reconnect_.recoveryRequired) {
        cleanupBlocked_ = false;
        attemptedResumeProfile_.clear();
        if (serviceRecoveryButton_) serviceRecoveryButton_->hide();
    }
#endif
    if (coreUpdateAwaitingResult_ && !coreUpdateCommand_ && !expectedCoreVersionAfterUpdate_.isEmpty()) {
        const QString profileId = reconnectProfileAfterUpdate_;
        const QString version = expectedCoreVersionAfterUpdate_;
        reconnectResultProfileId_.clear();
        const bool verified = runningCoreVersion_ == expectedCoreVersionAfterUpdate_ && cleanDisconnected();
        coreUpdateAwaitingResult_ = false;
        expectedCoreVersionAfterUpdate_.clear();
        reconnectProfileAfterUpdate_.clear();
        if (!updateResidual_.isEmpty()) {
            reportCoreUpdateResult(runningCoreVersion_ == version
                ? tr("Core %1 installed and verified; checking protected VPN resume").arg(runningCoreVersion_)
                : tr("Core update could not be verified; checking protected VPN resume"));
        } else if (!verified) {
            reportCoreUpdateResult(activeProxyMode() ? tr("Core update could not be verified; proxy was not reconnected") : tr("Core update could not be verified; VPN was not reconnected"));
        } else if (profileId.isEmpty()) {
            reportCoreUpdateResult(tr("Core %1 installed and verified; connection remains disconnected").arg(runningCoreVersion_));
        } else {
            bool found = false;
            for (int row = 0; row < profiles_.size(); ++row) {
                if (profiles_[row].id == profileId && packetProfile(row)) {
                    found = true;
                    reconnectResultProfileId_ = profileId;
                    coreUpdateLabel_->setText((activeProxyMode() ? tr("Core %1 installed and verified; reconnecting proxy…") : tr("Core %1 installed and verified; reconnecting VPN…")).arg(runningCoreVersion_));
                    profileList_->setCurrentRow(row);
                    if (!startProfile(row)) {
                        reconnectResultProfileId_.clear();
                        reportCoreUpdateResult(tr("Core was updated, but reconnection was canceled"));
                    }
                    break;
                }
            }
            if (!found)
                reportCoreUpdateResult(tr("Core %1 installed, but the previous profile is unavailable").arg(runningCoreVersion_));
        }
    }
    if (startupPreparationPending_) advanceStartupPreparation();
#ifdef Q_OS_WIN
    if (!updateResidual_.isEmpty() && !controlBlocked() && operation_.isEmpty() && !sessionActive_) {
        const QString profile = updateResidual_.value("residual_profile").toString();
        int match = -1;
        for (int row = 0; row < profiles_.size(); ++row) {
            if (!packetProfile(row) || CoreUpdateResume::windowsProfileIdentity(profiles_[row].path) != profile) continue;
            if (match >= 0) { match = -1; break; }
            match = row;
        }
        if (match >= 0 && CoreUpdateResume::claim(
                QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation), updateResidual_))
            startProfile(match, updateResidual_);
    }
#endif
    if (!autoConnectAttempted_ && !startupPreparationPending_) {
        autoConnectAttempted_ = true;
        if (cleanDisconnected() && QSettings().value("app/autoConnect", false).toBool()) {
            const QString wanted = QSettings().value("app/autoConnectProfile").toString();
            for (int row = 0; row < profiles_.size(); ++row)
                if (profiles_[row].id == wanted && packetProfile(row)) {
                    profileList_->setCurrentRow(row);
                    automaticStart_ = true;
                    startProfile(row);
                    automaticStart_ = false;
                    break;
                }
        }
    }
}

void MainWindow::handleStatus(const QJsonObject &status) {
    if (nativeOwnerBlocked_) return;
    QString dnsWarning;
    QStringList networkHints;
    if (status.value("NetworkHint").toString() == "captive_portal")
        networkHints << tr("Disconnect the VPN, sign in to Wi-Fi in your browser, then connect the VPN again.");
    if (status.value("LastError").toString() == "dns_restore_unconfirmed") {
        dnsWarning = coreCodeText(errorCatalog(), QStringLiteral("dns_restore_unconfirmed"));
        if (dnsWarning.isEmpty())
            dnsWarning = tr("Bimeron could not verify the previous DNS change. Automatic recovery left the current settings in place. Check the tunnel adapter’s DNS settings before reconnecting.");
        networkHints << dnsWarning;
    } else if (status.value("LastError") == QJsonValue("dns_journal_pending_run_recover")) {
        dnsWarning = coreCodeText(errorCatalog(), QStringLiteral("dns_journal_pending_run_recover"));
        if (dnsWarning.isEmpty())
            dnsWarning = tr("A previous session left an adapter DNS change pending. Run network recovery before reconnecting.");
        networkHints << dnsWarning;
    }
    networkHintLabel_->setText(networkHints.join(QLatin1Char('\n')));
    networkHintLabel_->setVisible(!networkHints.isEmpty());
    const QString previousState = state_;
    const QString previousProfileId = activeProfileId_;
    lastProxyMode_ = activeProxyMode();
    state_ = status.value("State").toString("unknown");
    if (state_ != "connected" && state_ != "connecting" && state_ != "reconnecting") activeFileProtocol_.clear();
    if (state_ == "connecting" || state_ == "connected" || state_ == "reconnecting")
        connectionAttempted_ = true;
    else if (state_ == "disconnected")
        connectionAttempted_ = false;
    const int attempt = status.value("Attempt").toInt();
    if (statsAttempt_ != attempt) statsClock_.invalidate();
    statsAttempt_ = attempt;
    const auto session = status.value("Session").toObject();
    const bool active = session.value("active").toBool();
    if (sessionActive_ && !active) xrayStartIdentity_ = {};
    sessionActive_ = active;
    sessionMode_ = session.value("mode").toString();
    if (recoveryVerified_ && session.value("id").toString() != recoveredSession_) recoveryVerified_ = false;
    nativeSession_ = session.value("backend").toString() == "ikev2";
    if (sessionActive_ && !startReadyPath_.isEmpty()) {
        startReadyPath_.clear();
        startWireGuardData_.clear();
        operation_.clear();
    }
    // Any *_run_recover code and leftover protection route to emergency network recovery.
    reconnect_ = ReconnectPolicy::fromIpc(status, capabilities_);
#ifdef Q_OS_WIN
    if (reconnect_.residualProtection) residualIdentityRequired_ = true;
#endif
    if (reconnect_.recoveryRequired && !recoveryVerified_) {
        cleanupBlocked_ = true;
        autoConnectAttempted_ = true;
        pendingStartPath_.clear();
        if (serviceRecoveryButton_) serviceRecoveryButton_->show();
    }
    activeProfileId_ = session.value("profile_id").toString();
    internetWarningLabel_->setVisible(state_ == "connected" && !activeProxyMode()
        && status.value("InternetReachability").toString() == "unconfirmed");
    updateResidual_ = {};
#ifdef Q_OS_WIN
    if (helloReady_ && !development_->local())
        updateResidual_ = CoreUpdateResume::guard(status, capabilities_, instance_);
#endif
    if (!reconnectResultProfileId_.isEmpty()) {
        if (state_ == "connected" && activeProfileId_ == reconnectResultProfileId_) {
            reconnectResultProfileId_.clear();
            reportCoreUpdateResult((activeProxyMode() ? tr("Core %1 installed and verified; proxy reconnected") : tr("Core %1 installed and verified; VPN reconnected")).arg(runningCoreVersion_));
        } else if (state_ == "failed" || (state_ == "connected" && activeProfileId_ != reconnectResultProfileId_)) {
            reconnectResultProfileId_.clear();
            reportCoreUpdateResult((activeProxyMode() ? tr("Core %1 installed, but proxy reconnection failed") : tr("Core %1 installed, but VPN reconnection failed")).arg(runningCoreVersion_));
        }
    }
    if (trayMenu_ && (state_ != previousState || activeProfileId_ != previousProfileId))
        rebuildTrayMenu();
    const QString newSession = session.value("id").toString();
    if (newSession != sessionId_) {
        if (!sshSession_.isEmpty() && newSession != sshSession_) endSSHOperation();
        else clearSSHAuthentication();
        sshSeen_.clear();
        sessionId_ = newSession;
        resetMeasurements();
    }
    if (sshAttemptActive_ && sshSession_.isEmpty()) sshSession_ = newSession;
    if (state_ == "failed" || state_ == "disconnected" || state_ == "stopping" || nativeSession_) endSSHOperation();
    else if (state_ != "connecting" && state_ != "reconnecting") clearSSHAuthentication();
    const QHash<QString, QString> labels{{"disconnected", tr("Disconnected")}, {"connecting", tr("Connecting…")}, {"connected", tr("Connected")}, {"reconnecting", tr("Reconnecting…")}, {"stopping", tr("Disconnecting…")}, {"failed", tr("Connection failed")}};
    QString connectionText = labels.value(state_, tr("Unknown state"));
    if (state_ == "reconnecting") {
        const double attempt = status.value("ReconnectAttempt").toDouble();
        const double limit = status.value("ReconnectLimit").toDouble();
        if (status.value("ReconnectAttempt").isDouble() && status.value("ReconnectLimit").isDouble()
            && attempt >= 1 && attempt <= limit && limit <= 2147483647
            && attempt == static_cast<int>(attempt) && limit == static_cast<int>(limit))
            connectionText = tr("Reconnecting… (%1/%2)").arg(static_cast<int>(attempt)).arg(static_cast<int>(limit));
    }
    // A Core without the reconnect policy fields keeps the Desktop 0.3.0 view above.
    reconnectCause_ = reconnect_.phase == ReconnectPolicy::Phase::Waiting
        ? coreCodeText(errorCatalog(), status.value("LastError").toString()) : QString();
    reconnectView_ = ReconnectPolicy::present(state_, reconnect_, reconnectCause_, activeProxyMode(),
                                              QDateTime::currentMSecsSinceEpoch());
    if (!reconnectView_.title.isEmpty()) connectionText = reconnectView_.title;
    connectionLabel_->setToolTip((state_ == "reconnecting" || state_ == "failed")
        ? coreConnectionProblemText(errorCatalog(), status.value("LastError").toString()) : QString());

    diagnosticEndpoint_.clear();
    if (state_ != "connected" || nativeSession_) resetMeasurements();
    if (state_ == "connected") {
        const auto displayEndpoint = [](QString endpoint) {
            static const QRegularExpression mappedIpv4(QStringLiteral(R"(^\[::ffff:(\d{1,3}(?:\.\d{1,3}){3})\]:(\d+)$)"), QRegularExpression::CaseInsensitiveOption);
            const auto match = mappedIpv4.match(endpoint);
            return match.hasMatch() ? QString("%1:%2").arg(match.captured(1), match.captured(2)) : endpoint;
        };
        const QString tcp = displayEndpoint(session.value("server_tcp").toString());
        const QString udp = displayEndpoint(session.value("server_udp").toString());
        const QString tcpName = session.value("server_tcp_name").toString();
        const QString udpName = session.value("server_udp_name").toString();
        diagnosticEndpoint_ = tcp;
        if (!tcp.isEmpty()) {
            connectionText += " · " + tcp;
            if (!tcpName.isEmpty()) connectionText += " (" + tcpName + ")";
            if (!udp.isEmpty() && udp != tcp)
                connectionText += tr(" (TCP) · %1%2 (UDP)").arg(udp, udpName.isEmpty() ? QString() : " (" + udpName + ")");
        } else if (!udp.isEmpty()) {
            connectionText += tr(" · %1 (UDP)").arg(udp);
        }
    }
    connectionLabel_->setTextFormat(Qt::PlainText);
    connectionLabel_->setWordWrap(true);
    connectionLabel_->setText(connectionText);
    if (state_ == "connected")
        connectionLabel_->setStyleSheet(themedStyle("color: #16803c; font-weight: 500"));
    else if (reconnectView_.problem)
        connectionLabel_->setStyleSheet(themedStyle("color: #c62828; font-weight: 500"));
    else if (state_ == "connecting" || state_ == "reconnecting" || state_ == "stopping")
        connectionLabel_->setStyleSheet(themedStyle("color: #d69200; font-weight: 500"));
    else if (state_ == "failed")
        connectionLabel_->setStyleSheet(themedStyle("color: #c62828; font-weight: 500"));
    else
        connectionLabel_->setStyleSheet(themedStyle("color: #66768a"));
    renderReconnectView();
    updateProfileAppearance();
    updateConnectionButton();
    const QString reconnectMessage = reconnectNotifications_.update(state_, reconnect_, activeProxyMode());
    if (tray_) {
        tray_->setIcon(trayIcon(state_ == "connected"));
        tray_->setToolTip(tr("Bimeron — %1").arg(connectionLabel_->text()));
        if (trayStatusAction_)
            trayStatusAction_->setText(tr("Status: %1").arg(connectionLabel_->text()));
        const bool notifications = QSettings().value("app/notifications", true).toBool();
        if (notifications && !reconnectMessage.isEmpty())
            tray_->showMessage(tr("Bimeron"), reconnectMessage,
                state_ == "connected" ? QSystemTrayIcon::Information : QSystemTrayIcon::Warning, 4000);
        else if (notifications && state_ == "connected" && previousState != "connected")
            tray_->showMessage(tr("Bimeron"), activeProxyMode() ? tr("Proxy connected") : tr("VPN connected"), QSystemTrayIcon::Information, 3000);
        else if (notifications && state_ == "failed" && connectionAttempted_ && previousState != "failed")
            tray_->showMessage(tr("Bimeron"), activeProxyMode() ? tr("Failed to connect the proxy") : tr("Failed to connect the VPN"), QSystemTrayIcon::Critical, 4000);
        else if (notifications && state_ == "disconnected" && previousState != "disconnected" && previousState != "unknown")
            tray_->showMessage(tr("Bimeron"), activeProxyMode() ? tr("Proxy disconnected") : tr("VPN disconnected"), QSystemTrayIcon::Information, 3000);
    }
    const QString lastError = status.value("LastError").toString();
    if (lastError != lastCoreError_) {
        lastCoreError_ = lastError;
        if (!dnsWarning.isEmpty()) appendLog(dnsWarning);
        else if (lastError == "ssh_client_update_required")
            appendLog(tr("Update Bimeron Desktop to use interactive SSH authentication."));
        else if (!lastError.isEmpty()) appendLog(coreConnectionProblemText(errorCatalog(), lastError));
    }
    if (state_ == "failed" && previousState != "failed" && lastError == "access_key_unavailable")
        QMessageBox::warning(this, tr("Key unavailable"),
            tr("Access with this key is no longer available: it has been exhausted or revoked. Replace the key in the profile and reconnect."));
}

void MainWindow::renderReconnectView() {
    if (!connectionLabel_ || !reconnectDetailLabel_) return;
    if (reconnectView_.countdown) {
        reconnectView_ = ReconnectPolicy::present(state_, reconnect_, reconnectCause_, activeProxyMode(),
                                                  QDateTime::currentMSecsSinceEpoch());
        connectionLabel_->setText(reconnectView_.title);
        if (tray_) tray_->setToolTip(tr("Bimeron — %1").arg(connectionLabel_->text()));
        if (trayStatusAction_) trayStatusAction_->setText(tr("Status: %1").arg(connectionLabel_->text()));
    }
    reconnectDetailLabel_->setText(reconnectView_.detail);
    reconnectDetailLabel_->setStyleSheet(themedStyle(reconnectView_.problem ? "color: #c62828" : "color: #66768a"));
    reconnectDetailLabel_->setVisible(!reconnectView_.detail.isEmpty());
    retryNowButton_->setVisible(reconnectView_.retryNow);
    if (!reconnectView_.countdown) reconnectCountdown_->stop();
    else if (!reconnectCountdown_->isActive()) reconnectCountdown_->start();
}

void MainWindow::retryReconnectNow() {
    if (!reconnectView_.retryNow || !helloReady_ || statusNeeded_ || controlBlocked() || !operation_.isEmpty()
        || retryNowRequested_) return;
    retryNowRequested_ = true;
#ifdef Q_OS_WIN
    retryNowTarget_ = {instance_, sessionId_};
#endif
    updateConnectionButton();
    poll();
}

void MainWindow::updateConnectedProfileSelection() {
    const auto setHighlight = [](QListWidget *list, bool connected) {
        if (!list || list->property("connectedSelection").toBool() == connected) return;
        list->setProperty("connectedSelection", connected);
        list->style()->unpolish(list);
        list->style()->polish(list);
        list->viewport()->update();
    };
    const bool connected = helloReady_ && !statusNeeded_ && !nativeOwnerBlocked_ && state_ == "connected"
        && sessionActive_ && !activeProfileId_.isEmpty();
    const auto matchesXray = [&](int sourceIndex, int entryIndex) {
        if (!connected || xrayStartIdentity_.profileId != activeProfileId_
            || xrayStartIdentity_.instance != instance_ || sourceIndex < 0 || entryIndex < 0) return false;
        const auto &source = subscriptions_.at(sourceIndex);
        if (source.runtimeId != xrayStartIdentity_.sourceId || entryIndex >= source.entries.size()
            || !source.diagnostics.value(entryIndex).isEmpty()) return false;
        return source.payload == xrayStartIdentity_.payload ? entryIndex == xrayStartIdentity_.index
            : XraySubscription::uniqueMatch(source.entries, xrayStartIdentity_.entry) == entryIndex;
    };
    const auto *item = profileList_->currentItem();
    const int row = profileList_->currentRow();
    const int sourceIndex = selectedSubscription();
    const bool mainMatch = connected && item && item->isSelected()
        && (row < profiles_.size() ? profiles_.at(row).id == activeProfileId_
            : sourceIndex >= 0 && matchesXray(sourceIndex, subscriptions_.at(sourceIndex).selected));
    const auto *entry = subscriptionList_->currentItem();
    const bool nestedMatch = entry && entry->isSelected()
        && matchesXray(openSubscription_, subscriptionList_->currentRow());
    setHighlight(profileList_, mainMatch);
    setHighlight(subscriptionList_, nestedMatch);
}

void MainWindow::updateConnectionButton() {
    updateConnectedProfileSelection();
    updateCoreAvailability();
    syncEndpointPing();
    const int row = profileList_->currentRow();
    // While Core holds protection the only way out is an explicit stop.
    const bool held = reconnectView_.holdDisconnect;
    const bool active = held || sessionActive_ || state_ == "connecting" || state_ == "connected" || state_ == "reconnecting";
    const bool selected = row >= 0 && row < profiles_.size() && profileList_->currentItem()->isSelected();
    const bool nativeSelected = selected && profileInfo(row).backend == ProfileConnectionInfo::Backend::NativeIKEv2;
    if (nativeStatusLabel_ && !nativeOwnerBlocked_) {
        nativeStatusLabel_->setVisible(nativeSelected);
        if (nativeSelected) nativeStatusLabel_->setText(nativeUnavailableReason());
    }
    const bool switchProfile = !held && active && selected && profiles_[row].id != activeProfileId_
        && packetProfile(row) && !cleanupBlocked_;
    const bool warnDisconnect = reconnectView_.warnDisconnect && active && !switchProfile;
    connectButton_->setToolTip(nativeSelected ? nativeUnavailableReason()
        : warnDisconnect ? tr("Internet will work without VPN protection.") : QString{});
    connectButton_->setText(!operation_.isEmpty() ? tr("Please wait…")
        : state_ == "stopping" ? tr("Disconnecting…")
        : active && !switchProfile ? tr("Disconnect") : tr("Connect"));
    const QString mode = active && !switchProfile ? "disconnect" : "connect";
    if (connectButton_->property("mode").toString() != mode) {
        connectButton_->setProperty("mode", mode);
        connectButton_->style()->unpolish(connectButton_);
        connectButton_->style()->polish(connectButton_);
    }
    if (retryNowButton_)
        retryNowButton_->setEnabled(helloReady_ && !statusNeeded_ && !controlBlocked() && operation_.isEmpty() && !retryNowRequested_);
    const bool subscriptionSelected = selectedSubscription() >= 0;
    const auto updateSubscriptionButton = [&](QPushButton *button, int index) {
        if (index < 0 || !button) return;
        const bool requiresSourceSyntax = !subscriptions_[index].normalized.isEmpty();
        const bool supported = xrayConnectionSupported()
            && (active || !requiresSourceSyntax || xraySourceSyntaxSupported());
        const bool choice = subscriptions_[index].selected >= 0;
        const bool enabled = supported && helloReady_ && !statusNeeded_ && !controlBlocked() && !nativeSession_
            && operation_.isEmpty() && state_ != "stopping" && state_ != "unknown"
            && (active || (choice && !cleanupBlocked_ && (state_ == "disconnected" || state_ == "failed")));
        const bool warnDisconnect = supported && active && reconnectView_.warnDisconnect;
        const QString hint = !supported ? tr("This build lacks the Core interface required to connect Xray JSON profiles.")
            : !active && !choice ? tr("Choose a profile before connecting again.")
            : warnDisconnect ? tr("Internet will work without VPN protection.") : QString();
        button->setText(!operation_.isEmpty() ? tr("Please wait…")
            : state_ == "stopping" ? tr("Disconnecting…")
            : supported && active ? tr("Disconnect") : tr("Connect"));
        button->setToolTip(hint);
        button->parentWidget()->setToolTip(enabled ? QString{} : hint);
        button->setAttribute(Qt::WA_TransparentForMouseEvents, !enabled && !hint.isEmpty());
        button->setEnabled(enabled);
    };
    connectButton_->parentWidget()->setToolTip({});
    connectButton_->setAttribute(Qt::WA_TransparentForMouseEvents, false);
    connectButton_->setEnabled(!subscriptionSelected && helloReady_ && !statusNeeded_ && !controlBlocked() && !nativeSession_
        && operation_.isEmpty() && state_ != "stopping" && state_ != "unknown"
        && ((active && !switchProfile) || (selected && canActivateProfile(row))));
    updateSubscriptionButton(connectButton_, selectedSubscription());
    updateSubscriptionButton(subscriptionConnectButton_, openSubscription_);
    if (trayMenu_) {
        for (auto *action : trayMenu_->actions())
            if (action->data().isValid()) action->setEnabled(canActivateProfile(action->data().toInt()));
    }
}

void MainWindow::updateProfileAppearance() {
    for (int row = 0; row < profileList_->count() && row < profiles_.size(); ++row) {
        auto *item = profileList_->item(row);
        const auto info = profileInfo(row);
        const QString detail = profileDetail(row, info);
        setProfileRowText(item, profiles_[row].name, detail, true);
        item->setBackground(QColor(appDarkMode() ? "#202937" : "#ffffff"));
        QString color = appDarkMode() ? "#e8edf5" : "#152238";
        QString dotColor = "#94a3b8";
        if (helloReady_ && profiles_[row].id == activeProfileId_ && state_ == "connected") {
            color = appDarkMode() ? "#76d49a" : "#16803c";
            dotColor = "#19c15f";
        } else if (helloReady_ && profiles_[row].id == activeProfileId_ && !reconnectView_.problem
                   && (state_ == "connecting" || state_ == "reconnecting" || state_ == "stopping")) {
            color = appDarkMode() ? "#f3cf72" : "#d69200";
            dotColor = "#f4c20d";
            item->setBackground(QColor(appDarkMode() ? "#493e23" : "#fff4bf"));
        } else if (helloReady_ && profiles_[row].id == activeProfileId_ && (state_ == "failed" || reconnectView_.problem)) {
            color = appDarkMode() ? "#ff9a92" : "#c62828";
            dotColor = "#dc3545";
            item->setBackground(QColor(appDarkMode() ? "#492d35" : "#fdecec"));
        }
        item->setIcon(statusDot(QColor(dotColor)));
        item->setForeground(QColor(color));
        item->setData(Qt::UserRole + 1, !info.connectable && info.backend != ProfileConnectionInfo::Backend::NativeIKEv2);
    }
}

void MainWindow::showCoreError(const QJsonObject &response, const QStringList &startDetails) {
    const QString code = response.value("error").toString();
    const QHash<QString, QString> messages{{"unsupported_protocol", tr("The GUI and core protocol versions are incompatible")}, {"absolute_config_path_required", tr("Core requires an absolute profile path")}, {"invalid_configuration", tr("The profile configuration is invalid")}, {"session_already_running", tr("A session is already running")}, {"session_start_failed", tr("Failed to start the session")}, {"session_stop_failed", tr("Failed to fully clean up network settings")}, {"daemon_shutting_down", tr("Core is shutting down")}};
    const CoreErrorCatalog catalog = errorCatalog();
    const QString catalogText = coreCodeText(catalog, code);
    const QString fallback = tr("The requested action could not be completed.");
    QString message = catalogText.isEmpty() ? messages.value(code, fallback) : catalogText;
    if (!startDetails.isEmpty()) message += "\n\n" + startDetails.join("\n\n");
    QStringList details;
    if (catalog.contains(code) || messages.contains(code)) details << code;
    for (const auto &problem : parseCoreProblems(response.value("problems"))) {
        const bool known = catalog.contains(problem.code);
        QString text = coreCodeText(catalog, problem.code);
        if (text.isEmpty() || text.contains('{')) text = coreCodeText(catalog, QStringLiteral("unclassified"));
        message += "\n\n" + (text.isEmpty() ? fallback : text);
        if (known) details << problem.code;
        if (problem.rule > 0) details << QCoreApplication::translate("CoreProblems", "rule %1").arg(problem.rule);
        if (problem.line > 0) details << QCoreApplication::translate("CoreProblems", "line %1").arg(problem.line);
    }
    appendLog((QStringList{message} + details).join('\n'));
    QMessageBox box(QMessageBox::Warning, tr("Error"), message, QMessageBox::Ok, this);
    box.setTextFormat(Qt::PlainText);
    if (!details.isEmpty()) box.setDetailedText(details.join('\n'));
    box.exec();
}

void MainWindow::appendLog(const QString &message) {
    if (log_) log_->append(QString("[%1] %2").arg(QTime::currentTime().toString("HH:mm:ss"), safeLogMessage(message).toHtmlEscaped()));
}

bool MainWindow::prepareSharedGeoData(const QString &path, QString *error, QStringList *skipped) {
    QFile input(path);
    if (!input.open(QIODevice::ReadOnly)) { *error = input.errorString(); return false; }
    const QByteArray original = input.read(64 * 1024 + 1); input.close();
    if (original.size() > 64 * 1024) { *error = tr("The profile exceeds the 64 KiB limit."); return false; }
    if (ExternalProbe::requiresUpgrade(QString::fromUtf8(original), capabilities_, validationExecutable_)) {
        *error = tr("Update Core to use external internet check settings.");
        return false;
    }
    QByteArray normalized = original;
    if (!ProfileStore::normalizeImport(normalized)) { *error = tr("The profile must be valid UTF-8 and at most 64 KiB."); return false; }
    const QString prepared = GeoDataSelection::materialize(QString::fromUtf8(normalized), path,
        validationExecutable_.isEmpty() ? (development_->local() ? development_->path() : coreExecutablePath()) : validationExecutable_,
        GeoDataSelection::instance()->paths(), error, {}, skipped);
    if (!error->isEmpty()) return false;
    if (prepared.toUtf8() == original) return true;
    const QString conflict = routingCompatibilityError(prepared, capabilities_);
    if (!conflict.isEmpty()) { *error = conflict; return false; }
    QFile current(path);
    if (!current.open(QIODevice::ReadOnly) || current.read(65537) != original) {
        *error = tr("The profile changed during validation. Retry with the current file."); return false;
    }
    current.close();
    return ProfileStore::writeConfig(path, prepared.toUtf8(), error);
}

bool MainWindow::validateWithout(const QString &path, const QStringList &kinds, QString *error) const {
    if (kinds.isEmpty()) return validateConfig(path, error);
    QFile input(path);
    if (!input.open(QIODevice::ReadOnly)) { if (error) *error = input.errorString(); return false; }
    const QString text = QString::fromUtf8(input.read(64 * 1024 + 1));
    input.close();
    const QString temporary = QFileInfo(path).absoluteDir().filePath(
        QString(".bimeron-validate-%1.conf").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
    if (!ProfileStore::writeConfig(temporary, GeoDataSelection::withoutRules(text, kinds).toUtf8(), error)) return false;
    const bool valid = validateConfig(temporary, error);
    if (!QFile::remove(temporary)) {
        if (error) *error = tr("Cannot remove the protected validation draft; the original profile was retained.");
        return false;
    }
    return valid;
}

bool MainWindow::validateConfig(const QString &path, QString *error) const {
    CoreFailure failure;
    const bool valid = validateConfig(path, &failure);
    if (error) *error = failure.text;
    return valid;
}

CoreErrorCatalog MainWindow::errorCatalog() const {
    return CoreErrorCatalog::forExecutable(validationExecutable_);
}

// GeoData preparation reports only that some rule is invalid. When it rejects a
// draft, ask Core about the unprepared draft; its located problem (rule, field
// and line) replaces the generic message. Other failures keep the message.
void MainWindow::explainRejectedDraft(const QString &text, const QString &directory, CoreFailure *failure) const {
    if (!failure || !failure->problems.isEmpty() || !errorCatalog().available() || !QFileInfo(directory).isDir()) return;
    const QString temporary = QDir(directory).filePath(QString(".bimeron-validate-%1.conf").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
    QString error;
    if (!ProfileStore::writeConfig(temporary, text.toUtf8(), &error)) return;
    CoreFailure core;
    validateConfig(temporary, &core, false);
    const bool removed = QFile::remove(temporary);
    if (removed && !core.problems.isEmpty()) *failure = core;
}

bool MainWindow::validateConfig(const QString &path, CoreFailure *failure, bool hostChecks) const {
    CoreFailure local;
    if (!failure) failure = &local;
    failure->clear();
    QString *error = &failure->text;
    QFile profile(path);
    if (!profile.open(QIODevice::ReadOnly)) { if (error) *error = profile.errorString(); return false; }
    const QByteArray bytes = profile.read(64 * 1024 + 1);
    if (bytes.size() > 64 * 1024) { if (error) *error = tr("The profile exceeds the 64 KiB limit."); return false; }
    if (hostChecks && ExternalProbe::requiresUpgrade(QString::fromUtf8(bytes), capabilities_, validationExecutable_)) {
        *error = tr("Update Core to use external internet check settings.");
        return false;
    }
    // hostChecks compares the profile with the running service's capabilities;
    // locating a Core problem in a rejected draft does not need it.
    const QString conflict = hostChecks ? routingCompatibilityError(QString::fromUtf8(bytes), capabilities_) : QString();
    if (!conflict.isEmpty()) { if (error) *error = conflict; return false; }
    const QString executable = validationExecutable_;
    if (!QFileInfo::exists(executable)) {
        if (error) *error = tr("The core CLI was not found next to the application; the profile cannot be validated");
        return false;
    }
    QProcess process;
    process.setProgram(executable);
    // Cores that publish an error catalog return structured problems from
    // validate --json for every profile; older cores keep the previous flow.
    const CoreErrorCatalog catalog = errorCatalog();
    const bool geoValidation = !GeoDataSelection::requiredKinds(QString::fromUtf8(bytes)).isEmpty();
    const bool structured = catalog.available();
    process.setArguments(geoValidation || structured ? QStringList{"validate", "--json", QFileInfo(path).absoluteFilePath()}
                                                     : QStringList{"validate", QFileInfo(path).absoluteFilePath()});
    process.setProcessChannelMode(QProcess::SeparateChannels);
    process.start();
    if (!process.waitForStarted(5000) || !process.waitForFinished(20000)) {
        process.kill();
        if (error) *error = tr("Core did not finish validating the profile in time");
        return false;
    }
    if (structured && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0) {
        const QByteArray output = process.readAllStandardOutput();
        const auto result = QJsonDocument::fromJson(output.left(256 * 1024)).object();
        if (result.value("version").toInt() == 1 && result.contains("problems")) {
            failure->problems = parseCoreProblems(result.value("problems"));
            if (failure->problems.isEmpty() && result.value("error").toString().isEmpty()) return true;
            QStringList lines;
            for (const auto &problem : failure->problems) lines << describeCoreProblem(problem, catalog, coreFieldLabel(problem));
            *error = lines.isEmpty() ? tr("Core rejected the configuration. Check the key and profile settings.") : lines.join('\n');
            return false;
        }
        const QString conflict = geoDataValidationError(output);
        if (!conflict.isEmpty()) { *error = conflict; return false; }
    } else if (geoValidation && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0) {
        const QString conflict = geoDataValidationError(process.readAllStandardOutput());
        if (!conflict.isEmpty()) { if (error) *error = conflict; return false; }
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        const QString details = safeCoreDiagnostic(process.readAllStandardError() + '\n' + process.readAllStandardOutput());
        if (error) *error = details.isEmpty()
            ? tr("Core rejected the configuration. Check the key and profile settings.")
            : tr("Core rejected the configuration:\n%1").arg(details);
        return false;
    }
    return true;
}

QString MainWindow::humanBytes(qint64 bytes) const {
    const QStringList units{tr("B"), tr("KB"), tr("MB"), tr("GB")};
    double value = bytes;
    int unit = 0;
    while (value >= 1024 && unit < units.size() - 1) { value /= 1024; ++unit; }
    return QString::number(value, 'f', unit ? 1 : 0) + " " + units[unit];
}

QIcon MainWindow::trayIcon(bool connected) const {
#ifdef Q_OS_WIN
    DWORD systemUsesLightTheme = 1;
    DWORD valueSize = sizeof(systemUsesLightTheme);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &systemUsesLightTheme, &valueSize);
    const bool darkPanel = systemUsesLightTheme == 0;
#else
    const QString desktop = qEnvironmentVariable("XDG_CURRENT_DESKTOP") + ':'
        + qEnvironmentVariable("XDG_SESSION_DESKTOP") + ':' + qEnvironmentVariable("DESKTOP_SESSION");
    const bool gnomePanel = desktop.contains("GNOME", Qt::CaseInsensitive)
        || desktop.contains("ubuntu", Qt::CaseInsensitive)
        || (desktop == "::" && QSysInfo::productType() == "ubuntu");
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    const bool darkPanel = gnomePanel || QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
#else
    const bool darkPanel = gnomePanel || QApplication::palette().color(QPalette::Window).lightness() < 128;
#endif
#endif
    const QString theme = darkPanel ? "dark" : "light";
    const QString state = connected ? "connected" : "disconnected";
    QIcon icon;
    for (const int size : {16, 20, 22, 24, 32, 40, 48, 64}) {
        const QPixmap source(QString(":/icons/tray/png/%1-%2-%3.png").arg(theme, state).arg(size));
        if (source.isNull())
            continue;
        QPixmap canvas(size, size);
        canvas.fill(Qt::transparent);
#ifdef Q_OS_WIN
        const int visibleSize = qRound(size * 0.82);
#else
        const int visibleSize = size;
#endif
        QPainter painter(&canvas);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        const QPixmap visible = source.scaled(visibleSize, visibleSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        painter.drawPixmap((size - visible.width()) / 2, (size - visible.height()) / 2, visible);
        icon.addPixmap(canvas);
    }
    return icon;
}

void MainWindow::initTray() {
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;
    trayMenu_ = new QMenu(this);
    tray_ = new QSystemTrayIcon(trayIcon(false), this);
    rebuildTrayMenu();
    tray_->setContextMenu(trayMenu_);
    tray_->setToolTip(tr("Bimeron — retrieving status…"));
    connect(tray_, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
            showWindow();
    });
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] {
        tray_->setIcon(trayIcon(state_ == "connected"));
    });
#endif
    tray_->show();
}

#ifdef BIMERON_MSI_HANDOFF_LAB_DIRECTIVE
bool beginDesktopHandoffLab(bool tray);
#endif

void MainWindow::rebuildTrayMenu() {
#ifdef Q_OS_WIN
    if (updatesMenu_) {
        updatesMenu_->clear();
        updatesMenu_->menuAction()->setVisible(false);
    }
#endif
    trayMenu_->clear();
    const QHash<QString, QString> labels{{"disconnected", tr("Disconnected")}, {"connecting", tr("Connecting…")}, {"connected", tr("Connected")}, {"reconnecting", tr("Reconnecting…")}, {"stopping", tr("Disconnecting…")}, {"failed", tr("Connection failed")}};
    trayStatusAction_ = trayMenu_->addAction(tr("Status: %1").arg(nativeOwnerBlocked_ ? nativeStatusLabel_->text() : helloReady_
        ? labels.value(state_, tr("Unknown state")) : connectionLabel_->text()));
    trayStatusAction_->setEnabled(false);
    trayTrafficAction_ = trayMenu_->addAction(trayTraffic_);
    trayTrafficAction_->setEnabled(false);
    trayMenu_->addSeparator();
    for (int row = 0; row < profiles_.size(); ++row) {
        auto *profile = trayMenu_->addAction(profiles_[row].name);
        profile->setData(row);
        profile->setEnabled(canActivateProfile(row));
        profile->setCheckable(true);
        profile->setChecked(helloReady_ && profiles_[row].id == activeProfileId_
            && (state_ == "connected" || state_ == "reconnecting" || state_ == "stopping"));
        connect(profile, &QAction::triggered, this, [this, row] {
            profileList_->setCurrentRow(row, QItemSelectionModel::ClearAndSelect);
            toggleConnection();
        });
    }
    trayMenu_->addSeparator();
    auto *open = trayMenu_->addAction(tr("Open Bimeron"));
    connect(open, &QAction::triggered, this, &MainWindow::showWindow);
#ifdef Q_OS_WIN
    if (helloReady_ && !development_->local()) {
        auto *history = trayMenu_->addAction(tr("Check Desktop update history..."));
        connect(history, &QAction::triggered, this, [this] {
            const auto args = QCoreApplication::arguments();
            const int index = args.indexOf("--msi-core-operation");
            const QString operation = QInputDialog::getText(this, tr("Desktop update history"),
                tr("Operation ID"), QLineEdit::Normal, index > 0 ? args.value(index + 1) : QString());
            if (!operation.isEmpty() && helloReady_ && !development_->local())
                QMessageBox::information(this, tr("Desktop update history"), MsiGuiConsent::history(operation, instance_));
        });
    }
    if (helloReady_ && !development_->local() && !msiCoordinator_.isEmpty()) {
        const auto args = QCoreApplication::arguments();
        if (!updatesMenu_) updatesMenu_ = menuBar()->addMenu(tr("&Updates"));
        updatesMenu_->menuAction()->setVisible(true);
        const int opIndex = args.indexOf("--msi-core-operation");
        if (opIndex > 0 && args.count("--msi-core-operation") == 1 &&
            ControlServerIdentity::lowerHex(args.value(opIndex + 1), 32)) {
            auto *review = trayMenu_->addAction(tr("Review pending Core update"));
            updatesMenu_->addAction(review);
            connect(review, &QAction::triggered, this, [this, operation = args.value(opIndex + 1)] {
                if (helloReady_ && !development_->local() && !controlBlocked())
                    appendLog(MsiGuiConsent::prompt(this, operation, instance_));
            });
        }
        auto *update = trayMenu_->addAction(tr("Update Desktop from MSI..."));
        updatesMenu_->addAction(update);
        connect(update, &QAction::triggered, this, [this] {
            const auto instance = instance_;
            const auto slot = msiCoordinator_;
            if (development_->busy() || development_->needsCleanup() || nativeOwnerBlocked_ || nativeSession_ ||
                controlBlocked() || statusNeeded_ || !operation_.isEmpty() || cleanupBlocked_ ||
                repairSession_ || coreUpdateCommand_ || coreUpdateAwaitingResult_ || serviceCommandProcess_ || linuxServiceProcess_)
                return;
            if (msiEnrolledOperation_.isEmpty() || msiEnrolledInstance_ != instance) {
                if (!msiRejoinAttempted_ && MsiGuiConsent::restartOrigin(QUuid::createUuid().toString(QUuid::Id128), instance, false))
                    exitForManagedUpdate();
                else
                    appendLog(tr("Desktop update: source service verification failed"));
                return;
            }
            const auto path = QFileDialog::getOpenFileName(this, tr("Select Desktop update"), {}, tr("Windows Installer (*.msi)"));
            if (path.isEmpty()) return;
            auto *client = new CoreClient(this);
            connect(client, &CoreClient::failed, this, [this, client] {
                client->deleteLater();
                appendLog(tr("Desktop update: source service verification failed"));
            });
            connect(client, &CoreClient::replied, this, [this, client, path, instance, slot](const QString &, const QJsonObject &reply) {
                client->deleteLater();
                std::unique_ptr<QLocalSocket> association(msiOriginAssociation_);
                msiOriginAssociation_ = nullptr;
                if (!association || development_->local() || development_->busy() || development_->needsCleanup() || nativeOwnerBlocked_ ||
                    nativeSession_ || repairSession_ || coreUpdateCommand_ || coreUpdateAwaitingResult_ ||
                    serviceCommandProcess_ || linuxServiceProcess_ || controlBlocked() || statusNeeded_ || !operation_.isEmpty() ||
                    cleanupBlocked_ || !helloReady_ || instance_ != instance ||
                    reply.value("instance").toString() != instance || !reply.value("error").toString().isEmpty() ||
                    !MsiCoordinatorLaunch::start(path, msiEnrolledOperation_, reply, slot, *association))
                    appendLog(tr("Desktop update: verified coordinator unavailable"));
                else
                    exitForManagedUpdate();
            });
            client->request("hello");
        });
    }
#endif
#ifdef BIMERON_MSI_HANDOFF_LAB_DIRECTIVE
    auto *labUpdate = trayMenu_->addAction(tr("Update Desktop (lab)"));
    connect(labUpdate, &QAction::triggered, this, [this] {
        if (!controlBlocked() && !development_->local() && !nativeSession_
            && helloReady_ && !statusNeeded_ && operation_.isEmpty() && !cleanupBlocked_
            && beginDesktopHandoffLab(!isVisible())) {
            core_.cancel();
            QCoreApplication::exit(0); // The service owns the VPN session.
        } else {
            QMessageBox::warning(this, tr("Desktop update"), tr("The verified lab handoff is unavailable."));
        }
    });
#endif
    auto *quit = trayMenu_->addAction(tr("Quit Bimeron"));
    connect(quit, &QAction::triggered, this, &MainWindow::requestShutdown);
}

void MainWindow::showWindow() {
    if (quitRequested_)
        return;
    if (subscriptionRefreshTimer_ && !subscriptionRefreshTimer_->isActive()) scheduleSubscriptionRefresh();
    showNormal();
    raise();
    activateWindow();
}

void MainWindow::exitForManagedUpdate() {
    quitRequested_ = true;
    subscriptionRefreshTimer_->stop();
    finishSubscriptionUpdate();
    core_.cancel();
    QCoreApplication::exit(0);
}

void MainWindow::requestShutdown() {
    if (nativeOwnerBlocked_ || nativeSession_) {
        quitRequested_ = false;
        if (tray_) tray_->show();
        const QString message = tr("Native owner cleanup is unconfirmed; exit was canceled. Use the verified native owner to stop, clean up and close it.");
        nativeStatusLabel_->setText(message);
        nativeStatusLabel_->show();
        appendLog(message);
        showWindow();
        return;
    }
    // Recovery owns development/network cleanup, including pending authorization
    // before an elevated process handle has been assigned.
    if (repairSession_ || coreUpdateCommand_ || coreUpdateAwaitingResult_
        || serviceCommandProcess_ || linuxServiceProcess_) {
        QTimer::singleShot(250, this, &MainWindow::requestShutdown);
        return;
    }
    endSSHOperation();
    if (development_->busy()) {
        QTimer::singleShot(250, this, &MainWindow::requestShutdown);
        return;
    }
    if (development_->needsCleanup()) {
        developmentExit_ = true;
        development_->select({});
        return;
    }
    if (!quitRequested_) {
        const bool compatible = helloReady_ && !statusNeeded_;
        const QString currentInstance = instance_;
        invalidateConnection();
        helloReady_ = compatible;
        instance_ = currentInstance;
        autoConnectAttempted_ = true;
        quitRequested_ = true;
        subscriptionRefreshTimer_->stop();
        finishSubscriptionUpdate();
        hide();
        if (tray_)
            tray_->hide();
    }
    if (!QSettings().value("app/stopCoreOnExit", false).toBool()) {
        QApplication::quit();
        return;
    }
    if (!helloReady_ || nativeSession_) {
        quitRequested_ = false;
        if (tray_) tray_->show();
        showWindow();
        appendLog(tr("Core cleanup could not be confirmed; check Core before quitting"));
        return;
    }
    if (core_.busy()) {
        QTimer::singleShot(100, this, &MainWindow::requestShutdown);
        return;
    }
    core_.request("shutdown", {}, 120000);
}

QJsonObject MainWindow::repairReport() const {
    // Include the bounded diagnostic text shown in Details, as requested.
    QJsonArray history;
    for (const auto &entry : repairHistory_) history.append(entry);
    return{{"schema", 1}, {"exportedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
        {"failedProbe", failedProbe_}, {"operationStillRunning", repairWatchdogExpired_},
        {"probeCategory", probeCategory_}, {"probeExitCode", probeExitCode_},
        {"probeDetails", probeDiagnostic_}, {"repairDetails", repairFailure_},
        {"startupDetails", startupDiagnostic_}, {"coreDetails", lastCoreError_},
        {"probeDurationMs", probeDurationMs_}, {"probeObservedAt", probeObservedAt_},
        {"ipcFailureCategory", int(availabilityFailure_)}, {"ipcObservedAt", ipcObservedAt_},
        {"applicationVersion", QCoreApplication::applicationVersion()},
        {"coreVersion", QRegularExpression("^[0-9A-Za-z.+_-]{1,64}$").match(runningCoreVersion_).hasMatch() ? runningCoreVersion_ : QString{}}, {"serviceState", int(serviceObservation_)},
        {"startBlock", int(serviceStartBlock_)}, {"helloReady", helloReady_},
        {"statusPending", statusNeeded_}, {"cleanupUnconfirmed", cleanupBlocked_ || repairWatchdogExpired_},
        {"helperPresent", QFileInfo(coreExecutablePath()).isFile()},
        {"helperTrusted", repairSnapshot_.helperTrusted}, {"failedSteps", history}};
}

void MainWindow::saveRepairReport() {
    QString path = QFileDialog::getSaveFileName(coreManagement_, tr("Save diagnostic report"),
        QDir::homePath() + "/bimeron-repair.json", tr("JSON (*.json)"));
    if (path.isEmpty()) return;
    if (!path.endsWith(".json", Qt::CaseInsensitive)) path += ".json";
    const QJsonObject report = repairReport();
    const QByteArray bytes = QJsonDocument(report).toJson();
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        QMessageBox::warning(coreManagement_, tr("Diagnostics"), tr("Cannot create a new diagnostic report."));
        return;
    }
    if (!file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        || file.write(bytes) != bytes.size() || !file.flush()) {
        file.close(); file.remove();
        QMessageBox::warning(coreManagement_, tr("Diagnostics"), tr("Cannot save the diagnostic report."));
    }
}

void MainWindow::saveDiagnostics() {
    if (development_->local() || development_->busy() || development_->failed()) {
        QMessageBox::information(this, tr("Diagnostics"), tr("Diagnostics are unavailable while using a local core"));
        return;
    }
    const QString executable = coreExecutablePath();
    if (!QFileInfo::exists(executable)) {
        QMessageBox::warning(this, tr("Diagnostics"), tr("The core CLI was not found next to the application."));
        return;
    }
    QString path = QFileDialog::getSaveFileName(this, tr("Save diagnostic report"),
        QDir::homePath() + "/bimeron-diagnostics.json", tr("JSON (*.json)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(".json", Qt::CaseInsensitive))
        path += ".json";
    if (QFileInfo::exists(path)) {
        QMessageBox::warning(this, tr("File already exists"), tr("The diagnostic report does not overwrite existing files. Choose another name."));
        return;
    }

    QProcess process;
    process.setProgram(executable);
    process.setArguments({"doctor"});
    process.setProcessChannelMode(QProcess::SeparateChannels);
    process.start();
    if (!process.waitForStarted(5000) || !process.waitForFinished(30000)) {
        process.kill();
        QMessageBox::warning(this, tr("Diagnostics"), tr("Core did not finish diagnostics in time."));
        return;
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        const QString details = safeCoreDiagnostic(process.readAllStandardError() + '\n' + process.readAllStandardOutput());
        QMessageBox::warning(this, tr("Diagnostics"), details.isEmpty() ? tr("Failed to create the report.") : details);
        return;
    }
    const QByteArray report = safeDiagnosticReport(process.readAllStandardOutput());
    if (report.isEmpty()) {
        QMessageBox::warning(this, tr("Diagnostics"), tr("Core returned an invalid diagnostic report; no report was saved."));
        return;
    }
    QFile output(path);
    if (!output.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        QMessageBox::warning(this, tr("Diagnostics"), tr("Cannot create a new diagnostic report."));
        return;
    }
    if (!output.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        || output.write(report) != report.size() || !output.flush()) {
        output.close();
        output.remove();
        QMessageBox::warning(this, tr("Diagnostics"), tr("Cannot save the diagnostic report."));
        return;
    }
    output.close();
    appendLog(tr("Diagnostic report saved: %1").arg(QDir::toNativeSeparators(path)));
    QMessageBox::information(this, tr("Diagnostics"), tr("The report has been saved. It contains no keys, IP addresses, or profile paths."));
}

MainWindow::CoreUpdateGate MainWindow::coreUpdateGate() {
    if (nativeSession_ || nativeOwnerBlocked_ || development_->local() || development_->busy() || development_->failed())
        return CoreUpdateGate::Busy;
    if (!updater_.available()) {
        coreUpdateLabel_->setText(tr("Signed updates are not available yet"));
        return CoreUpdateGate::Unsupported;
    }
    const QString bundled = coreExecutablePath();
    if (!TrustedCore::protectedExecutable(QCoreApplication::applicationFilePath()) ||
        !TrustedCore::protectedExecutable(bundled)) {
        coreUpdateLabel_->setText(tr("Core updates require a protected system installation of the GUI package"));
        return CoreUpdateGate::Unsupported;
    }
    if (!TrustedCore::supportsSourceUpdate(bundled)) {
        coreUpdateLabel_->setText(tr("Update the GUI package to enable safe core updates"));
        return CoreUpdateGate::Unsupported;
    }
    return CoreUpdateGate::Allowed;
}

bool MainWindow::coreUpdatePrerequisite() { return coreUpdateGate() == CoreUpdateGate::Allowed; }

void MainWindow::checkCoreUpdate() {
    // The confirmation dialog runs a nested event loop; a check must not replace
    // the staged file it describes.
    if (coreUpdatePrompting_ || !coreUpdatePrerequisite()) return;
    updater_.check(runningCoreVersion_, 1, betaUpdatesCheck_->isChecked(), instance_);
}

QString MainWindow::withStagedCoreUpdate(const QString &message) const {
    if (!updater_.hasStaged()) return message;
    return message + QLatin1Char('\n') + tr("Core %1 is ready to install").arg(updater_.stagedVersion());
}

// Offers the staged Core update. Answering No or any temporary block postpones it:
// the verified file stays staged and About offers "Install Core <version>".
// CoreUpdateStaging decides each step; the file is discarded only when it no
// longer applies or fails its re-check.
void MainWindow::offerCoreUpdate() {
    using CoreUpdateStaging::Action;
    if (!updater_.hasStaged() || updater_.busy() || coreUpdatePrompting_ || coreUpdateCommand_ || coreUpdateAwaitingResult_)
        return;
    const QString version = updater_.stagedVersion();
    const auto connectionBusy = [this] {
        return !helloReady_ || statusNeeded_ || !operation_.isEmpty() || state_ == "stopping" || cleanupBlocked_;
    };
    const auto applies = [this] {
        return updater_.stagedApplies(runningCoreVersion_, instance_, betaUpdatesCheck_->isChecked());
    };
    const auto discard = [this] {
        if (!updater_.discardStagedUnless(runningCoreVersion_, instance_, betaUpdatesCheck_->isChecked()))
            updater_.discardStaged();
    };
    // Prerequisites can fail only temporarily here (a staged file implies they held
    // for its check, and the -source probe can time out); keep the file either way.
    const CoreUpdateGate gate = coreUpdateGate();
    switch (CoreUpdateStaging::beforePrompt(gate == CoreUpdateGate::Allowed, connectionBusy(), applies())) {
    case Action::Discard:
        discard();
        return;
    case Action::Postpone:
        coreUpdateLabel_->setText(gate == CoreUpdateGate::Unsupported ? withStagedCoreUpdate(coreUpdateLabel_->text())
            : tr("Core %1 is ready to install, but it cannot be installed right now. Try again later").arg(version));
        return;
    case Action::Proceed:
        break;
    }
    const auto supportsHold = [this] {
#ifdef BIMERON_PINNED_CORE_UPDATE_HELPER_SHA256
        return updater_.stagedSupportsUpdateHold()
            && CoreUpdateResume::supported(capabilities_)
            && TrustedCore::supportsUpdateHold(coreExecutablePath(), BIMERON_PINNED_CORE_UPDATE_HELPER_SHA256);
#else
        return false;
#endif
    };
    const bool keepProtection = supportsHold();
    const QString confirmedInstance = instance_;
    const QString confirmedSession = sessionId_;
    const bool confirmedProtected = reconnect_.sessionProtected;
    // A held failed run counts as active: the update stops it and the profile starts again.
    const auto prompt = CoreUpdatePrompt::prompt(version, state_, reconnect_, activeProxyMode(), keepProtection);
    const bool sessionActive = prompt.reconnect;
    coreUpdatePrompting_ = true;
    const bool confirmed = QMessageBox::question(this, tr("Core update ready"), prompt.text,
                                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
    coreUpdatePrompting_ = false;
    // The staged file may have been discarded while the dialog was open; the updater reported why.
    if (!updater_.hasStaged() || updater_.stagedVersion() != version) return;
    const bool busy = connectionBusy();
    switch (CoreUpdateStaging::afterPrompt(confirmed, busy, !busy && applies(),
                                           instance_ == confirmedInstance && sessionId_ == confirmedSession
                                           && reconnect_.sessionProtected == confirmedProtected
                                           && (!confirmed || keepProtection == supportsHold()))) {
    case Action::Discard:
        discard();
        return;
    case Action::Postpone:
        coreUpdateLabel_->setText(confirmed
            ? tr("The connection changed during confirmation. Core %1 is still ready to install").arg(version)
            : tr("Core %1 is ready to install").arg(version));
        return;
    case Action::Proceed:
        break;
    }
    QString path, digest;
    if (!updater_.verifyStaged(&path, &digest)) return;
    autoConnectAttempted_ = true;
    reconnectProfileAfterUpdate_ = sessionActive ? activeProfileId_ : QString{};
    expectedCoreVersionAfterUpdate_ = version;
    updater_.setInstalling(true);
    coreUpdateCommand_ = true;
    // runServiceCommand repeats the prerequisite and busy checks before elevating.
    QStringList arguments = TrustedCore::updateArguments(path, version, digest);
    if (keepProtection && !arguments.isEmpty()) arguments.append("-keep-kill-switch");
    if (arguments.isEmpty() || !runServiceCommand(arguments, tr("Updating service"))) {
        coreUpdateCommand_ = false;
        reconnectProfileAfterUpdate_.clear();
        expectedCoreVersionAfterUpdate_.clear();
        updater_.setInstalling(false);
        if (CoreUpdateStaging::afterStartFailure(!arguments.isEmpty()) == Action::Discard) updater_.discardStaged();
        const QString label = coreUpdateLabel_->text();
        coreUpdateLabel_->setText(withStagedCoreUpdate(
            label == tr("Update the GUI package to enable safe core updates") ||
            label == tr("Core updates require a protected system installation of the GUI package")
                ? label : tr("Core update canceled or could not start")));
    }
}

#ifdef Q_OS_WIN
void MainWindow::reloadPendingRestore() {
    QSettings journal(restoreJournalPath(), QSettings::IniFormat);
    pendingRestoreId_ = journal.value("operation").toString();
    if (journal.status() != QSettings::NoError) pendingRestoreId_ = "unreadable";
}

bool MainWindow::reconcileSavedRefusal(const QString &id) {
    const QString path = restoreJournalPath();
    if (!GuardedRestore::hasRefusal(path, id)) return false;
    QSettings journal(path, QSettings::IniFormat);
    const auto current = journal.value("operation").toString();
    if (GuardedRestore::changePending(path, id, {}) || (journal.status() == QSettings::NoError && current != id)) {
        reloadPendingRestore();
        QFile::remove(GuardedRestore::refusalPath(path, id));
        return true;
    }
    if (refusalRetryId_ != id) {
        refusalRetryId_ = id;
        QTimer::singleShot(250, this, [this, id] {
            if (refusalRetryId_ != id) return;
            refusalRetryId_.clear();
            reconcileSavedRefusal(id);
        });
    }
    return true;
}

bool MainWindow::stoppedRepairAllowed() const {
    return (serviceObservation_ == ServiceObservation::Stopped || serviceObservation_ == ServiceObservation::Missing)
        && !helloReady_ && !residualIdentityRequired_ && !reconnect_.residualProtection && updateResidual_.isEmpty()
        && !development_->local() && !development_->interruptedRecovery() && pendingRestoreId_.isEmpty();
}

bool MainWindow::serviceProofEnabled() const {
#if defined(BIMERON_CONTROL_FIXTURE_ENDPOINTS)
    return bool(repairProofTest_);
#elif defined(BIMERON_EXPERIMENTAL_RECOVERY_PROOF)
    return true;
#else
    return false;
#endif
}

bool MainWindow::proofRestoreAction() const {
    return serviceProofEnabled() && settingsRetry_ && !settingsRetry_->isHidden()
        && !settingsRetry_->property("plainServiceStart").toBool() && !development_->local()
        && reconnect_.residualProtection && updateResidual_.isEmpty();
}

bool MainWindow::proofClientsBusy() const {
    return core_.busy() || wintunResetClient_.busy();
}

bool MainWindow::sendVerifiedRecovery(QLocalSocket *socket) {
    const auto reject = [this](const char *why) {
        proofMark("dispatch", why, proofStageStarted_);
        return false;
    };
    if (!proofRequired_ || !serviceProofEnabled() || !pinnedServiceImage_ || !pinnedRepairImage_
        || !approvedRepairIdentity_.contains("recovery_identity") || !guardedRestoreRequest_.isEmpty()
        || proofWriteAttempted_ || socket->property("proofStarted").toBool()) return reject("not_armed");
    socket->setProperty("proofStarted", true);
    const QPointer<QLocalSocket> alive(socket);
    const auto serviceFile = pinnedServiceImage_.get();
    const auto state = [this] {
        DWORD session = 0;
        if (!ProcessIdToSessionId(GetCurrentProcessId(), &session)) session = 0;
        return BrokerProof::State{approvedRepairIdentity_.value("recovery_identity").toObject(),
            approvedRepairIdentity_.value("instance").toString(), repairNonce_, repairSocket_, reinterpret_cast<HANDLE>(serviceCommandProcess_),
            pinnedRepairImage_.get(), proofService_, session,
            repairSession_ && proofConnectionGeneration_ == connectionGeneration_
                && instance_.isEmpty() && !helloReady_ && statusNeeded_ && !development_->local()
                && !development_->interruptedCleanupRequired() && !development_->interruptedRecovery()
                && pendingRestoreId_.isEmpty() && guardedRestoreRequest_.isEmpty(),
            repairMutationWrites_, true};
    };
    BrokerProof::Attempt attempt(state(), QUuid::createUuid().toString(QUuid::Id128));
    const auto request = attempt.begin(beforeConsent_, afterConsent_);
    if (request.isEmpty()) return reject("peer_or_consent");
    proofMark("peer", "verified", proofStageStarted_);
    proofStageStarted_ = pollClock_.elapsed();
    auto service = proofService_;
#ifdef BIMERON_CONTROL_FIXTURE_ENDPOINTS
    if (!repairProofTest_) return false;
    const auto reply = repairProofTest_(request);
#else
    const auto reply = CoreClient::recoveryEvidence(service, request);
    ControlServerIdentity::queryService(&service);
#endif
    if (!alive || repairSocket_ != alive || !proofRequired_ || serviceFile != pinnedServiceImage_.get()) return reject("session_changed");
    const auto path = restoreJournalPath();
    QLockFile claim(path + ".claim");
    if (!QDir().mkpath(QFileInfo(path).absolutePath()) || !claim.tryLock(0)) return reject("journal_lock");
    QSettings journal(path, QSettings::IniFormat);
    auto current = state();
    current.service = service;
    if (!attempt.finish(current, reply, claim, journal)) return reject(attempt.failureReason());
    const auto sendStarted = pollClock_.elapsed();
    const auto line = QJsonDocument(repairRequest()).toJson(QJsonDocument::Compact) + '\n';
    proofWriteAttempted_ = true;
#ifdef BIMERON_CONTROL_FIXTURE_ENDPOINTS
    const auto written = proofWriteTest_ ? proofWriteTest_(line) : socket->write(line);
#else
    const auto written = socket->write(line);
#endif
    const auto proofStarted = proofStageStarted_;
    proofStageStarted_ = pollClock_.elapsed();
    if (written == line.size()) {
        ++repairMutationWrites_;
        socket->setProperty("authenticated", true);
    }
    proofMark("service_and_journal", "verified", proofStarted);
    proofMark("write", written == line.size() ? "complete" : "incomplete", sendStarted);
    return written == line.size();
}

void MainWindow::proofMark(const char *stage, const char *reason, qint64 started) {
    if (serviceProofEnabled())
        appendLog(QStringLiteral("Recovery check %1 %2 %3 ms").arg(stage, reason).arg(pollClock_.elapsed() - started));
}

QJsonObject MainWindow::readRepairIdentity(const QString &expectedInstance, const char **failure) {
    const auto reject = [failure](const char *why) {
        if (failure) *failure = why;
        return QJsonObject{};
    };
    if (expectedInstance.isEmpty() || development_->local() || development_->interruptedCleanupRequired()) return reject("owner");
    constexpr int repairHelloTimeoutMs = 6000;
    QDeadlineTimer deadline(repairHelloTimeoutMs, Qt::PreciseTimer);
    QJsonObject reply;
#ifdef BIMERON_CONTROL_FIXTURE_ENDPOINTS
    if (repairHelloTest_) reply = repairHelloTest_(deadline);
    else
#endif
    if (serviceProofEnabled()) {
        reply = BrokerProof::frame(CoreClient::recoveryEvidence(proofService_));
    } else {
        CoreClient client;
        QEventLoop wait;
        connect(&client, &CoreClient::replied, &wait, [&](const QString &, const QJsonObject &result) {
            reply = result;
            wait.quit();
        });
        connect(&client, &CoreClient::failed, &wait, &QEventLoop::quit);
        if (client.request("hello", {}, repairHelloTimeoutMs, Qt::PreciseTimer) && client.busy()) wait.exec(QEventLoop::ExcludeUserInputEvents);
    }
    if (deadline.hasExpired()) return reject("deadline");
    if (reply.isEmpty()) return reject("no_verified_reply");
    const auto status = reply.value("status").toObject();
    if (development_->local() || development_->interruptedCleanupRequired()) return reject("owner");
    if (reply.contains("error") && reply.value("error") != QJsonValue("")) return reject("service_error");
    if (reply.value("instance") != expectedInstance) return reject("instance");
    const auto reason = status.value("ResidualReason");
    if (!reason.isUndefined() && !reason.isString()) return {};
    if (reason != QJsonValue("update") && (!reason.toString().isEmpty()
        || status.contains("ResidualProfile") || status.contains("ResidualGeneration"))) return {};
    const auto guard = CoreUpdateResume::guard(status, reply.value("capabilities").toObject(), expectedInstance);
    if (reason == QJsonValue("update")) {
        if (guard.isEmpty() || reply.value("capabilities").toObject().value("guarded_restore_contract") != QJsonValue(1))
            return {};
        return {{"instance", expectedInstance}, {"guard", guard}};
    }
    static const QRegularExpression instanceFormat(QStringLiteral(R"(\A[0-9a-f]{32}\z)"));
    static const QRegularExpression generationFormat(QStringLiteral(R"(\A[0-9a-f]{64}\z)"));
    if (!reply.contains("recovery_identity")) return reject("identity_missing");
    const auto token = reply.value("recovery_identity").toObject();
    if (status.value("KillSwitch") != QJsonValue("residual")) return reject("no_residual");
    if (status.value("LastError") == QJsonValue("dns_restore_unconfirmed")
        || status.value("LastError") == QJsonValue("dns_journal_pending_run_recover")) return reject("dns_blocked");
    if (status.contains("Session") && status.value("Session").toObject().value("active") != QJsonValue(false))
        return reject("session");
    if (reply.value("capabilities").toObject().value("conditional_recovery_contract") != QJsonValue(1))
        return reject("contract");
    if (token.size() != 3 || token.value("owner") != QJsonValue("system")
        || token.value("instance") != expectedInstance || !instanceFormat.match(expectedInstance).hasMatch()
        || !generationFormat.match(token.value("generation").toString()).hasMatch()) return {};
    if (serviceProofEnabled()) {
        if (!BrokerProof::eligible(reply, token)) return reject("proof_ineligible");
        if (beforeConsent_.isEmpty()) beforeConsent_ = reply;
        else afterConsent_ = reply;
    }
    return {{"instance", expectedInstance}, {"recovery_identity", token}};
}
#endif

QJsonObject MainWindow::repairRequest() const {
    if (!guardedRestoreRequest_.isEmpty()) return guardedRestoreRequest_;
#ifdef Q_OS_WIN
    if (approvedRepairIdentity_.contains("recovery_identity"))
        return {{"version", 3}, {"command", "conditional_recovery"},
                {"recovery_identity", approvedRepairIdentity_.value("recovery_identity")}};
#endif
    return {{"version", 1}, {"disruption", repairDisruption_}, {"networkRecovery", repairNetworkRecovery_}};
}

void MainWindow::startRepairSession() {
    if (nativeSession_ || nativeOwnerBlocked_) return;
#ifdef Q_OS_WIN
    if (repairConsentPending_) return;
    QScopedValueRollback<bool> preparing(repairConsentPending_, true);
#endif
    if (QCoreApplication::arguments().contains("--visual-check") && !repairCommandTest_) return;
    updateCoreAvailability();
    if (repairSession_ || !guardedRestoreRequest_.isEmpty()) return;
#ifdef Q_OS_WIN
    if (settingsRetry_->property("plainServiceStart").toBool()) return;
    const QString pending = QSettings(restoreJournalPath(), QSettings::IniFormat).value("operation").toString();
    if (!pending.isEmpty()) {
        if (!reconcileSavedRefusal(pending)) queryGuardedRestore(pending);
        return;
    }
    if (development_->interruptedRecovery()) {
        repairFailure_ = tr("Recovery required. The interrupted developer backend has no verified clean exit.");
        repairHistory_.append(repairFailure_);
        appendLog(repairFailure_);
        updateCoreAvailability();
        if (repairFindings_) repairFindings_->setText(repairFailure_);
        return;
    }
#endif
    if (!settingsRetry_->isEnabled()) return;
    repairNetworkRecovery_ = repairSnapshot_.cleanup;
#ifdef Q_OS_WIN
    if (stoppedRepairAllowed()) repairNetworkRecovery_ = false;
    const bool checkIdentity = repairNetworkRecovery_ || !updateResidual_.isEmpty() || reconnect_.residualProtection;
    approvedRepairIdentity_ = {};
    proofRequired_ = false;
    beforeConsent_ = {};
    afterConsent_ = {};
    proofService_ = {};
    proofWriteAttempted_ = false;
    repairMutationWrites_ = 0;
    const auto expectedInstance = instance_;
    const auto expectedConnection = connectionGeneration_;
    const bool checkProof = serviceProofEnabled() && updateResidual_.isEmpty();
    const auto freshIdentity = [&](const char *stage, const QJsonObject &prior = {}) {
        const auto started = pollClock_.elapsed();
        const auto blocked = [&]() -> const char * {
            if (!helloReady_) return "not_ready";
            if (statusNeeded_) return "status_needed";
            if (instance_ != expectedInstance) return "instance";
            if (checkProof && connectionGeneration_ != expectedConnection) return "connection_reset";
            if (checkProof && proofClientsBusy()) return "busy";
            return nullptr;
        };
        if (const auto why = blocked()) {
            proofMark(stage, why, started);
            return QJsonObject{};
        }
        const char *reason = "invalid_identity";
        auto identity = readRepairIdentity(expectedInstance, &reason);
        // Incoming state changes still invalidate the nested read.
        if (const auto why = blocked()) {
            proofMark(stage, "invalidated", started);
            proofMark("state", why, started);
            return QJsonObject{};
        }
        if (!identity.isEmpty()) reason = prior.isEmpty() || prior == identity ? "ok" : "identity_changed";
        proofMark(stage, reason, started);
        return identity;
    };
    const auto requested = checkIdentity ? freshIdentity("before") : QJsonObject{};
    const bool trackProof = serviceProofEnabled() && requested.contains("recovery_identity");
    if (trackProof) appendLog(QStringLiteral("Conditional recovery consent requested"));
    const auto declined = qScopeGuard([&] {
        if (trackProof && !repairSession_) {
            appendLog(QStringLiteral("Conditional recovery write attempts: 0"));
            appendLog(tr("Restore broker mutating requests sent: %1").arg(0));
        }
    });
    if (checkIdentity && requested.isEmpty()) {
        repairFailure_ = tr("Recovery is required. The current owner and protection identity could not be verified.");
        appendLog(repairFailure_);
        return;
    }
#endif
    repairDisruption_ = repairNetworkRecovery_ || repairSnapshot_.interrupted || repairSnapshot_.localFailed
        || repairSnapshot_.service == ServiceObservation::Running;
#ifdef Q_OS_WIN
    if (repairDisruption_ && requested.isEmpty()) {
        repairFailure_ = tr("Disruptive repair requires a verified recovery identity.");
        appendLog(repairFailure_);
        return;
    }
#endif
    QString consentText = repairNetworkRecovery_
        ? tr("Recovery removes leftover routes, DNS settings, and the kill switch. Direct network access may be restored. Continue?")
        : tr("Repair may stop the owned service and interrupt VPN or proxy traffic. Continue?");
#ifdef Q_OS_WIN
    if (requested.contains("recovery_identity"))
        consentText = tr("Remove the verified protection rules owned by this service? Direct network access may be restored.");
#endif
    if (repairDisruption_ && QMessageBox::warning(coreManagement_, tr("Restore service"), consentText,
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    guardedRestoreRequest_ = {};
#ifdef Q_OS_WIN
    if (checkIdentity || (cleanupBlocked_ && helloReady_) || !updateResidual_.isEmpty() || reconnect_.residualProtection) {
        if (!repairNetworkRecovery_ || requested.isEmpty())
            proofMark("after", !repairNetworkRecovery_ ? "cleanup_not_requested" : "no_consent", pollClock_.elapsed());
        if (!repairNetworkRecovery_ || requested.isEmpty() || freshIdentity("after", requested) != requested) {
            repairFailure_ = tr("Recovery is required. The current owner and protection identity could not be verified.");
            appendLog(repairFailure_);
            return;
        }
        const auto guard = requested.value("guard").toObject();
        if (!guard.isEmpty()) {
#ifdef BIMERON_RESTORE_TARGET_SHA256
            guardedRestoreRequest_ = GuardedRestore::request(guard, BIMERON_RESTORE_TARGET_VERSION,
                BIMERON_RESTORE_TARGET_SHA256, repairDisruption_, repairNetworkRecovery_);
#else
            appendLog(tr("Guarded Restore is unavailable for this update hold."));
            return;
#endif
        }
        approvedRepairIdentity_ = requested;
        proofRequired_ = serviceProofEnabled() && requested.contains("recovery_identity");
    }
#endif
    repairSession_ = true;
    repairVerificationPending_ = false;
    repairSessionDone_ = repairSessionOK_ = false;
    repairEventCount_ = 0;
    repairConsentRequests_.clear();
    repairInput_.clear();
    repairFailure_.clear();
    repairNonce_ = QUuid::createUuid().toString(QUuid::Id128);
    startServiceAfterInstall_ = startAfterRecovery_ = restoreAndStart_ = false;
    autoConnectAttempted_ = true;
    QStringList arguments{"repair-session", repairNonce_, QString::number(QCoreApplication::applicationPid())};
#ifdef Q_OS_WIN
    if (proofRequired_) {
        arguments[0] = "repair-session-v3";
        arguments.append(expectedInstance);
    }
#endif
    if (!runServiceCommand(arguments, tr("Inspecting service"))) {
        repairSession_ = false;
        guardedRestoreRequest_ = {};
        appendLog(repairFailure_.isEmpty() ? tr("Service repair could not be started.")
            : tr("Service repair failed: %1").arg(repairFailure_));
        updateCoreAvailability();
        return;
    }
    if (!repairCommandTest_) connectRepairSession();
    updateCoreAvailability();
}

void MainWindow::connectRepairSession() {
    if (!repairSession_ || repairSocket_) return;
    // Authorization can remain open longer than the broker's connection window.
    // The process stays tracked; the broker owns bounded accept/repair deadlines.
    auto *socket = new QLocalSocket(this);
    const QString nonce = repairNonce_;
    repairSocket_ = socket;
    connect(socket, &QLocalSocket::connected, this, [this, socket] {
        bool authenticated = false;
#ifdef Q_OS_WIN
        if (proofRequired_) {
            const QPointer<QLocalSocket> alive(socket);
            const auto launch = repairNonce_;
            if (!sendVerifiedRecovery(socket) && alive && repairSocket_ == alive && repairNonce_ == launch) {
                repairFailure_ = proofWriteAttempted_ ? tr("Conditional recovery outcome is unknown.")
                    : tr("The repair broker identity could not be verified.");
                repairHistory_.append(repairFailure_);
                socket->abort();
                updateCoreAvailability();
            }
            return;
        }
        ULONG peer = 0;
        // The retained broker handle must show the process still running.
        if (serviceCommandProcess_ && WaitForSingleObject(reinterpret_cast<HANDLE>(serviceCommandProcess_), 0) == WAIT_TIMEOUT
            && GetNamedPipeServerProcessId(reinterpret_cast<HANDLE>(socket->socketDescriptor()), &peer)) {
            authenticated = peer == GetProcessId(reinterpret_cast<HANDLE>(serviceCommandProcess_));
            if (!approvedRepairIdentity_.isEmpty()) {
                authenticated = PinnedRepairImage::verifiesPeer(pinnedRepairImage_.get(),
                    reinterpret_cast<HANDLE>(serviceCommandProcess_), peer);
                appendLog(tr("Restore broker image and pipe verification: %1, launched PID %2, pipe peer PID %3")
                    .arg(authenticated ? "verified" : "refused").arg(GetProcessId(reinterpret_cast<HANDLE>(serviceCommandProcess_))).arg(peer));
            }
            if (!authenticated && approvedRepairIdentity_.isEmpty()) {
                const quintptr child = RepairBootstrap::authenticatedChild(serviceCommandProcess_, peer);
                authenticated = child != 0;
                RepairBootstrap::bindOwnedChild(socket, child);
            }
        }
#elif defined(Q_OS_LINUX)
        struct ucred peer{};
        socklen_t length = sizeof(peer);
        authenticated = linuxServiceProcess_ && linuxServiceProcess_->state() == QProcess::Running
            && getsockopt(int(socket->socketDescriptor()), SOL_SOCKET, SO_PEERCRED,
            &peer, &length) == 0 && peer.uid == 0 && peer.pid == linuxServiceProcess_->processId();
#endif
        if (!authenticated) {
            repairFailure_ = tr("The repair broker identity could not be verified.");
            repairHistory_.append(repairFailure_);
            socket->abort();
            updateCoreAvailability();
            return;
        }
        socket->setProperty("authenticated", true);
#ifdef Q_OS_WIN
        if (approvedRepairIdentity_.isEmpty()
            && (repairDisruption_ || repairNetworkRecovery_ || serviceObservation_ == ServiceObservation::Running
                || (cleanupBlocked_ && !stoppedRepairAllowed()) || development_->interruptedRecovery())) {
            repairFailure_ = tr("Disruptive repair requires a verified recovery identity.");
            socket->abort();
            return;
        }
        const auto approved = approvedRepairIdentity_;
        const auto nonce = repairNonce_;
        if (!approved.isEmpty()) {
            const QPointer<QLocalSocket> alive(socket);
            const auto observed = readRepairIdentity(approved.value("instance").toString());
            if (!alive || repairSocket_ != alive || !repairSession_ || repairNonce_ != nonce) return;
            if (observed != approved || approvedRepairIdentity_ != approved || repairMutationWrites_) {
                repairFailure_ = tr("Recovery identity changed or is unavailable; no request sent.");
                socket->abort();
                return;
            }
        }
        std::optional<QLockFile> pendingLock;
        if (approved.contains("recovery_identity")) {
            pendingLock.emplace(restoreJournalPath() + ".claim");
            QSettings journal(restoreJournalPath(), QSettings::IniFormat);
            if (!QDir().mkpath(QFileInfo(restoreJournalPath()).absolutePath()) || !pendingLock->tryLock(0)
                || !journal.value("operation").toString().isEmpty() || journal.status() != QSettings::NoError) {
                repairFailure_ = tr("Recovery is pending; no request sent.");
                socket->abort();
                return;
            }
        }
        if (!guardedRestoreRequest_.isEmpty()) {
            const auto id = guardedRestoreRequest_.value("operation_id").toString();
            if (id.isEmpty() || !GuardedRestore::changePending(restoreJournalPath(), {}, id)) {
                repairFailure_ = tr("The Restore operation could not be recorded.");
                socket->abort();
                return;
            }
            pendingRestoreId_ = id;
            socket->setProperty("dispatchedId", id);
        }
#endif
        const auto line = QJsonDocument(repairRequest()).toJson(QJsonDocument::Compact) + '\n';
        const auto written = socket->write(line);
#ifdef Q_OS_WIN
        if (!approved.isEmpty() && written == line.size()) ++repairMutationWrites_;
#endif
        if (written != line.size()) socket->abort();
    });
    connect(socket, &QLocalSocket::readyRead, this, &MainWindow::readRepairSession);
    connect(socket, &QLocalSocket::errorOccurred, this, [this, socket, nonce](QLocalSocket::LocalSocketError) {
        if (repairSocket_ != socket) return;
        const bool authenticated = socket->property("authenticated").toBool();
        repairSocket_ = nullptr;
        socket->deleteLater();
        if (!authenticated && !socket->property("proofStarted").toBool()
            && repairFailure_.isEmpty()) QTimer::singleShot(100, this, [this, nonce] {
            if (repairSession_ && repairNonce_ == nonce) connectRepairSession();
        });
    });
#ifdef Q_OS_WIN
    socket->connectToServer(QStringLiteral("Bimeron.Repair.") + repairNonce_);
#else
    const QString path = QStringLiteral("/run/bimeron-repair/") + repairNonce_ + QStringLiteral(".sock");
    // A missing socket is retried; an unsafe directory or path is an identity failure.
    if (ControlServerIdentity::pathState(ControlServerIdentity::observePath(QStringLiteral("/run/bimeron-repair"), path))
            == ControlServerIdentity::PathState::Untrusted) {
        repairSocket_ = nullptr;
        socket->deleteLater();
        repairFailure_ = tr("The repair broker identity could not be verified.");
        repairHistory_.append(repairFailure_);
        updateCoreAvailability();
        return;
    }
    socket->connectToServer(path);
#endif
}

bool MainWindow::requestRepairConsent(const QString &kind) {
    if ((kind != "network-recovery" && kind != "disruption") || repairConsentDialog_
        || repairConsentRequests_.contains(kind) || !repairSocket_
        || !repairSocket_->property("authenticated").toBool()) return false;
    repairConsentRequests_.insert(kind);
#ifdef Q_OS_WIN
    // Some leftovers first become visible after the broker stops or registers the service.
    if (kind == "network-recovery") cleanupBlocked_ = true;
    if (!stoppedRepairAllowed()) {
        const auto denial = QJsonDocument(QJsonObject{{"consent", kind}, {"approved", false}}).toJson(QJsonDocument::Compact) + '\n';
        repairFailure_ = tr("Recovery requires a verified protection identity.");
        return repairSocket_->write(denial) == denial.size();
    }
#endif
    auto *prompt = new QMessageBox(QMessageBox::Warning, tr("Restore service"),
        kind == "network-recovery"
            ? tr("Recovery removes leftover routes, DNS settings, and the kill switch. Direct network access may be restored. Continue?")
            : tr("Repair may stop the owned service and interrupt VPN or proxy traffic. Continue?"),
        QMessageBox::Yes | QMessageBox::No, coreManagement_);
    prompt->setDefaultButton(QMessageBox::No);
    prompt->setAttribute(Qt::WA_DeleteOnClose);
    repairConsentDialog_ = prompt;
    const QString nonce = repairNonce_;
    const QPointer<QLocalSocket> socket = repairSocket_;
    connect(prompt, &QMessageBox::finished, this, [this, socket, nonce, kind, prompt](int result) {
        if (repairConsentDialog_ == prompt) repairConsentDialog_ = nullptr;
        if (!repairSession_ || repairSessionDone_ || repairNonce_ != nonce || !socket
            || repairSocket_ != socket || !socket->property("authenticated").toBool()) return;
        bool approved = result == QMessageBox::Yes;
#ifdef Q_OS_WIN
        approved = approved && stoppedRepairAllowed();
#endif
        socket->write(QJsonDocument(QJsonObject{{"consent", kind}, {"approved", approved}})
            .toJson(QJsonDocument::Compact) + '\n');
    });
    coreManagement_->show();
    coreManagement_->raise();
    prompt->open();
    return true;
}

void MainWindow::readRepairSession() {
    if (!repairSocket_ || !repairSocket_->property("authenticated").toBool()) return;
    repairInput_ += repairSocket_->readAll();
    const QHash<QString, QString> stages{{"inspect", tr("Inspecting service")}, {"stop", tr("Stopping service")},
        {"confirm-cleanup", tr("Confirming cleanup")}, {"recover", tr("Restoring network")},
        {"install", tr("Installing service")}, {"replace", tr("Replacing service component")}, {"start", tr("Starting service")},
        {"verify", tr("Verifying service readiness")}, {"rollback", tr("Rolling back repair")},
        {"ready", tr("Verifying service readiness")}};
    bool invalid = repairInput_.size() > 8192;
    while (!invalid && repairInput_.contains('\n')) {
        const int end = repairInput_.indexOf('\n');
        const QByteArray line = repairInput_.left(end);
        repairInput_.remove(0, end + 1);
        const auto document = QJsonDocument::fromJson(line);
        const auto event = document.object();
        if (!document.isObject() || repairSessionDone_ || ++repairEventCount_ > 32) { invalid = true; break; }
#ifdef Q_OS_WIN
        if (approvedRepairIdentity_.contains("recovery_identity")) {
            const auto disposition = event.value("disposition").toString();
            const bool known = QStringList{"recovered", "conflict", "unsupported", "unknown"}.contains(disposition);
            if (event.size() != 4 || BrokerProof::separators(line) != 4
                || event.value("version") != QJsonValue(3) || event.value("done") != QJsonValue(true)
                || !known || event.value("ok") != QJsonValue(disposition == "recovered")) { invalid = true; break; }
            repairSessionDone_ = true;
            repairSessionOK_ = disposition == "recovered";
            if (proofRequired_) appendLog(QStringLiteral("Conditional recovery disposition: ") + disposition);
            if (!repairSessionOK_) repairFailure_ = tr("Conditional recovery: %1").arg(disposition);
            continue;
        }
#endif
        if (!guardedRestoreRequest_.isEmpty()) {
            if (event.value("operation_id") != guardedRestoreRequest_.value("operation_id")
                || event.value("version") != QJsonValue(2) || !event.value("done").isBool()
                || !event.value("stage").isString()) { invalid = true; break; }
#ifdef Q_OS_WIN
            const auto dispatched = repairSocket_->property("dispatchedId").toString();
            if (repairEventCount_ == 1 && GuardedRestore::rejectedBeforeIntent(event, dispatched,
                    repairSocket_->property("authenticated").toBool())
                && GuardedRestore::saveRefusal(restoreJournalPath(), event, dispatched, true)) {
                reconcileSavedRefusal(dispatched);
                guardedRestoreRequest_ = {};
                repairSessionDone_ = true;
                repairFailure_ = tr("The broker declined Restore before changing the service.");
                continue;
            }
#endif
            if (event.value("done").toBool()) repairSessionDone_ = true;
            else if (stages.contains(event.value("stage").toString()))
                serviceCommandDescription_ = stages.value(event.value("stage").toString());
            continue;
        }
        if (event.value("done") == QJsonValue(true) && event.value("ok").isBool()) {
            if (repairConsentDialog_ && event.value("ok").toBool()) { invalid = true; break; }
            repairSessionDone_ = true;
            if (repairConsentDialog_) repairConsentDialog_->reject();
            repairSessionOK_ = event.value("ok").toBool();
            if (!repairSessionOK_) {
                const QHash<QString, QString> errors{{"timeout", tr("Repair timed out")},
                    {"permission-denied", tr("Permission was not granted")},
                    {"component-missing", tr("A required service component is missing")},
                    {"identity-mismatch", tr("Service identity could not be verified")},
                    {"consent-required", tr("Repair requires confirmation of network disruption")},
                    {"consent-denied", tr("Permission was not granted")},
                    {"ownership-unproven", tr("Service ownership could not be established")},
                    {"cleanup-unconfirmed", tr("Network cleanup could not be confirmed")},
                    {"untrusted-component", tr("The service component is not trusted")},
                    {"transition-pending", tr("The service operation is still pending")},
                    {"readiness-failed", tr("Service readiness could not be verified")},
                    {"component-unavailable", tr("No trusted compatible component is available")},
                    {"reconciliation-required", tr("The interrupted session requires reconciliation")},
                    {"operation-failed", tr("The service operation failed")}};
                const QString code = event.value("code").toString();
                if (!errors.contains(code)) { invalid = true; break; }
#ifdef Q_OS_WIN
                // Older brokers can report failed cleanup without ever requesting network consent.
                if (code == "cleanup-unconfirmed" && event.size() == 4 && stages.contains(event.value("stage").toString()))
                    cleanupBlocked_ = true;
#endif
                repairFailure_ = tr("%1: %2").arg(serviceCommandDescription_, errors.value(code));
            }
        } else if (event.contains("consent")) {
            if (event.size() != 1 || !requestRepairConsent(event.value("consent").toString())) { invalid = true; break; }
        } else if (!repairConsentDialog_ && stages.contains(event.value("stage").toString())) {
            serviceCommandDescription_ = stages.value(event.value("stage").toString());
            repairHistory_.append(serviceCommandDescription_);
            appendLog(tr("Service repair: %1").arg(serviceCommandDescription_));
            while (repairHistory_.size() > 64) repairHistory_.removeFirst();
        } else { invalid = true; break; }
    }
#ifdef Q_OS_WIN
    if (proofRequired_ && repairSessionDone_ && !repairInput_.isEmpty()) invalid = true;
#endif
    if (invalid) {
        repairSessionOK_ = false;
        repairSessionDone_ = true;
        if (repairConsentDialog_) repairConsentDialog_->reject();
        repairFailure_ = tr("The repair broker returned an invalid response.");
#ifdef Q_OS_WIN
        if (approvedRepairIdentity_.contains("recovery_identity") && (proofWriteAttempted_ || repairMutationWrites_))
            repairFailure_ = tr("Conditional recovery outcome is unknown.");
#endif
        repairSocket_->abort();
    }
    updateCoreAvailability();
}

bool MainWindow::runServiceCommand(const QStringList &arguments, const QString &description, bool startup) {
    if (nativeSession_ || nativeOwnerBlocked_ || !pendingRestoreId_.isEmpty()) return false;
    if (!startup && startupPreparationPending_) finishStartupPreparation(false);

    bool session = repairSession_ && arguments.size() == 3 && arguments[0] == "repair-session";
#ifdef Q_OS_WIN
    if (proofRequired_ && repairSession_) {
#ifdef BIMERON_CONTROL_FIXTURE_ENDPOINTS
        const bool paired = repairCommandTest_ && pinnedServiceImage_ && pinnedRepairImage_;
#else
        const bool paired = !BrokerProof::recoveryPairPin().isEmpty();
#endif
        if (arguments != QStringList{"repair-session-v3", repairNonce_, QString::number(QCoreApplication::applicationPid()), instance_}
            || !serviceProofEnabled() || !approvedRepairIdentity_.contains("recovery_identity")
            || !paired) {
            proofMark("pair", paired ? "arguments" : "missing_pin", pollClock_.elapsed());
            repairFailure_ = tr("The verified recovery broker is unavailable.");
            return false;
        }
        session = true;
    }
#endif
    if (development_->busy() || (!session && (development_->local() || development_->failed()))) return false;
    if (!operation_.isEmpty()) return false;
    if (serviceCommandProcess_ || linuxServiceProcess_ || repairCommandPending_)
        return false;
    repairCommandStarted_ = pollClock_.elapsed();
    repairWatchdogExpired_ = false;
    const auto prepareLaunch = [&] {
#ifdef Q_OS_WIN
        if (session && proofRequired_) {
            proofMark("pair", "verified", repairCommandStarted_);
            proofStageStarted_ = pollClock_.elapsed();
        }
#endif
        invalidateConnection();
#ifdef Q_OS_WIN
        // Normal connection state is deliberately cleared before elevation.
        if (session && proofRequired_) proofConnectionGeneration_ = connectionGeneration_;
#endif
    };
    if (repairCommandTest_) {
#if defined(Q_OS_WIN) && defined(BIMERON_CONTROL_FIXTURE_ENDPOINTS)
        if (session && proofRequired_) prepareLaunch();
#endif
        repairCommand_ = arguments;
        serviceCommandDescription_ = description;
        recoveryCommand_ = arguments == QStringList{"recover"};
        verifyServiceCommand_ = arguments == QStringList{"service", "start"};
        repairCommandPending_ = true;
        autoConnectAttempted_ = true;
        updateCoreAvailability();
        repairCommandTest_(arguments);
        return true;
    }
    const QString executable = session ? TrustedCore::repairExecutable() : coreExecutablePath();
#if defined(Q_OS_WIN) && !defined(BIMERON_GUARDED_BROKER_SHA256)
    if (session && !approvedRepairIdentity_.isEmpty()) {
        repairFailure_ = tr("The verified recovery broker is unavailable.");
        return false;
    }
#endif
#ifdef BIMERON_GUARDED_BROKER_SHA256
    PinnedRepairImage::Handle pinnedImage;
    if (session && !approvedRepairIdentity_.isEmpty()) {
        if (QFileInfo(executable).fileName().compare("bimeron-repair.exe", Qt::CaseInsensitive) != 0
            || !TrustedCore::protectedExecutable(executable)
            || !(pinnedImage = PinnedRepairImage::open(executable, QByteArray(BIMERON_GUARDED_BROKER_SHA256).toLower()))) {
            if (proofRequired_) proofMark("pair", "broker_image", repairCommandStarted_);
            repairFailure_ = tr("The verified Restore broker is unavailable.");
            return false;
        }
    }
#endif
#ifdef Q_OS_WIN
    PinnedRepairImage::Handle serviceImage;
    if (session && proofRequired_) {
#ifdef BIMERON_GUARDED_BROKER_SHA256
        const char *failure = nullptr;
        if (BrokerProof::registeredBroker() != executable) failure = "broker_registration";
        else if (BrokerProof::identify(pinnedImage.get()).file.isEmpty()) failure = "broker_file";
        else if (beforeConsent_.value("id") == afterConsent_.value("id")) failure = "duplicate_hello";
        else serviceImage = BrokerProof::verifiedService(proofService_, failure);
        if (!serviceImage) {
            proofMark("pair", failure, repairCommandStarted_);
            repairFailure_ = tr("The verified recovery broker is unavailable.");
            return false;
        }
#else
        return false;
#endif
    }
#endif
    repairCommand_ = arguments;
    if (session && executable.isEmpty()) {
        repairFailure_ = tr("The protected repair component is unavailable. No service changes were made.");
        repairHistory_.append(repairFailure_);
        return false;
    }
    if ((session || !developerMode_) && (!TrustedCore::protectedExecutable(executable)
        || (!session && !TrustedCore::protectedExecutable(QCoreApplication::applicationFilePath())))) {
        repairFailure_ = tr("Core updates require a protected system installation of the GUI package");
        repairHistory_.append(repairFailure_);
        updateCoreAvailability();
        return false;
    }
    if (arguments.size() >= 2 && arguments[0] == "service" && arguments[1] == "update" &&
        !coreUpdatePrerequisite()) {
        return false;
    }
    if (!QFileInfo::exists(executable)) {
        QMessageBox::warning(this, description, tr("The core CLI was not found next to the application."));
        return false;
    }
    if (arguments == QStringList{"recover"}) {
        recoveredSession_ = sessionId_;
        recoveredInstance_ = instance_;
    }
    servicePermissionCanceled_ = false;
    startupServiceCommand_ = startup;
    prepareLaunch();
    verifyServiceCommand_ = arguments.size() >= 2 && arguments[0] == "service"
        && (arguments[1] == "start" || arguments[1] == "install");
    availabilityVerificationDeadline_ = 0;
    availabilityVerificationFailed_ = false;
    if (!startup) autoConnectAttempted_ = true;
    retryAt_ = 0;
    recoveryCommand_ = arguments == QStringList{"recover"};
    updateConnectionButton();
#ifdef Q_OS_WIN
    const QString parameters = TrustedCore::windowsCommandLine(arguments);
    const std::wstring file = QDir::toNativeSeparators(executable).toStdWString();
    const std::wstring params = parameters.toStdWString();
    const std::wstring directory = QDir::toNativeSeparators(session ? QFileInfo(executable).absolutePath()
        : QCoreApplication::applicationDirPath()).toStdWString();
    HANDLE handle = nullptr;
    if (plainServiceStart(arguments) || (developerMode_ && !session)) {
        std::wstring commandLine = TrustedCore::windowsCommandLine(QStringList{executable} + arguments).toStdWString();
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        if (CreateProcessW(file.c_str(), commandLine.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                           nullptr, directory.c_str(), &startup, &process)) {
            CloseHandle(process.hThread);
            handle = process.hProcess;
        }
    } else {
        SHELLEXECUTEINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = SEE_MASK_NOCLOSEPROCESS;
        info.hwnd = elevationOwnerWindow();
        if (!info.hwnd) info.hwnd = reinterpret_cast<HWND>(winId());
        info.lpVerb = L"runas";
        info.lpFile = file.c_str();
        info.lpParameters = params.c_str();
        info.lpDirectory = directory.c_str();
        info.nShow = SW_HIDE;
        if (ShellExecuteExW(&info)) handle = info.hProcess;
    }
    if (!handle) {
        const DWORD error = GetLastError();
        servicePermissionCanceled_ = error == ERROR_CANCELLED;
        if (session && proofRequired_) proofMark("launch", servicePermissionCanceled_ ? "cancelled" : "failed", proofStageStarted_);
        repairFailure_ = servicePermissionCanceled_ ? tr("Permission was not granted")
            : tr("Failed step: %1 (code %2)").arg(description).arg(error);
        updateCoreAvailability();
        serviceStatusLabel_->setText(tr("Service: action canceled"));
        serviceStatusLabel_->setStyleSheet(themedStyle("color: #b54708"));
        return false;
    }

#ifdef BIMERON_GUARDED_BROKER_SHA256
    if (session && proofRequired_) {
        proofMark("launch", "started", proofStageStarted_);
        proofStageStarted_ = pollClock_.elapsed();
    }
    pinnedServiceImage_ = std::move(serviceImage);
    pinnedRepairImage_ = std::move(pinnedImage);
    if (pinnedRepairImage_) appendLog(tr("Restore broker locked and verified: SHA-256 %1").arg(BIMERON_GUARDED_BROKER_SHA256));
#endif
    serviceCommandProcess_ = reinterpret_cast<quintptr>(handle);
    serviceCommandDescription_ = description;
    serviceStatusLabel_->setText(description + QStringLiteral("…"));
    serviceStatusLabel_->setStyleSheet(themedStyle("color: #1267d6; font-weight: 600"));
    for (auto *button : {serviceInstallButton_, serviceStartButton_, serviceStopButton_, serviceUpdateButton_, serviceUninstallButton_, serviceRecoveryButton_})
        button->setEnabled(false);
    serviceAutomaticCheck_->setEnabled(false);
    appendLog(description + tr(": in progress"));
    QTimer::singleShot(250, this, &MainWindow::pollServiceCommand);
    return true;
#elif defined(Q_OS_LINUX)
    QString elevationProgram;
    QStringList elevationArguments;
    const QString distro = qEnvironmentVariable("WSL_DISTRO_NAME");
    if (!session && !distro.isEmpty()) {
        elevationProgram = QStandardPaths::findExecutable(QStringLiteral("wsl.exe"));
        if (!elevationProgram.isEmpty())
            elevationArguments = {"-d", distro, "-u", "root", "--", executable};
    }
    if (elevationProgram.isEmpty()) {
        elevationProgram = session ? QStringLiteral("/usr/bin/pkexec")
            : QStandardPaths::findExecutable(QStringLiteral("pkexec"));
        if (session && !TrustedCore::protectedExecutable(elevationProgram)) elevationProgram.clear();
        elevationArguments = {executable};
    }
    if (elevationProgram.isEmpty()) {
        QMessageBox::warning(this, description, tr("pkexec was not found. Install polkit to manage the service."));
        return false;
    }
    auto *process = new QProcess(this);
    linuxServiceProcess_ = process;
    serviceCommandDescription_ = description;
    serviceStatusLabel_->setText(description + QStringLiteral("…"));
    serviceStatusLabel_->setStyleSheet(themedStyle("color: #1267d6; font-weight: 600"));
    for (auto *button : {serviceInstallButton_, serviceStartButton_, serviceStopButton_, serviceUpdateButton_, serviceUninstallButton_, serviceRecoveryButton_})
        button->setEnabled(false);
    serviceAutomaticCheck_->setEnabled(false);
    appendLog(description + tr(": in progress"));
    process->setProgram(elevationProgram);
    process->setArguments(elevationArguments + arguments);
    process->setProcessChannelMode(QProcess::SeparateChannels);
    connect(process, &QProcess::finished, this, [this, process](int exitCode, QProcess::ExitStatus exitStatus) {
        if (linuxServiceProcess_ != process) return;
        const QString details = safeCoreDiagnostic(process->readAllStandardError() + '\n' + process->readAllStandardOutput());
        linuxServiceProcess_ = nullptr;
        process->deleteLater();
        finishServiceCommand(exitStatus == QProcess::NormalExit ? exitCode : -1, details);
    });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || linuxServiceProcess_ != process) return;
        const QString details = process->errorString();
        linuxServiceProcess_ = nullptr;
        process->deleteLater();
        finishServiceCommand(-1, details);
    });
    process->start();
    return true;
#else
    Q_UNUSED(arguments); Q_UNUSED(description);
    return false;
#endif
}

void MainWindow::queryGuardedRestore(const QString &operationId) {
    pendingRestoreId_ = operationId;
    guardedRestoreRequest_.insert("operation_id", operationId);
    auto *client = new CoreClient(this);
#if defined(BIMERON_CONTROL_FIXTURE_ENDPOINTS) && defined(Q_OS_WIN)
    const auto endpoint = qEnvironmentVariable("BIMERON_TEST_RESTORE_ENDPOINT");
    if (!endpoint.isEmpty()) client->setEndpoint(endpoint);
#endif
    auto finish = [this, client, operationId](const QString &outcome) {
#ifdef Q_OS_WIN
        if (outcome != "unknown") GuardedRestore::changePending(restoreJournalPath(), operationId, {});
        reloadPendingRestore();
#endif
        client->deleteLater();
        guardedRestoreRequest_ = {};
        repairFailure_ = outcome == "held" ? tr("Protection remains active.")
            : outcome == "restored" ? QString() : tr("Restore outcome is unknown.");
        if (outcome == "restored") {
            cleanupBlocked_ = false;
            repairStopFailed_ = false;
            serviceStartBlock_ = DevelopmentCore::StartBlock::None;
        }
        availabilityVerificationFailed_ = outcome != "restored";
        appendLog(outcome == "restored" ? tr("Service restoration confirmed.") : repairFailure_);
        refreshServiceStatus();
        updateCoreAvailability();
    };
    connect(client, &CoreClient::failed, this, [finish] { finish("unknown"); });
    connect(client, &CoreClient::replied, this,
        [client, finish, operationId, expected = QString()](const QString &command, const QJsonObject &reply) mutable {
            if ((reply.contains("error") && reply.value("error") != QJsonValue(""))
                || reply.value("status").toObject().value("LastError") == QJsonValue("dns_restore_unconfirmed")
                || reply.value("status").toObject().value("LastError") == QJsonValue("dns_journal_pending_run_recover")) {
                finish("unknown");
                return;
            }
            if (command == "hello") {
                expected = reply.value("instance").toString();
                if (expected.isEmpty() || reply.value("capabilities").toObject().value("guarded_restore_contract") != QJsonValue(1)) {
                    finish("unknown"); return;
                }
                client->request("query_restore", {{"instance", expected}, {"operation_id", operationId}});
                return;
            }
            finish(command == "query_restore" && reply.value("instance") == expected
                ? GuardedRestore::outcome(reply.value("restore").toObject(), operationId) : QStringLiteral("unknown"));
        });
    client->request("hello");
}

void MainWindow::pollServiceCommand() {
#ifdef Q_OS_WIN
    if (!serviceCommandProcess_)
        return;
    auto process = reinterpret_cast<HANDLE>(serviceCommandProcess_);
    DWORD exitCode = STILL_ACTIVE;
    if (WaitForSingleObject(process, 0) != WAIT_OBJECT_0
        || !GetExitCodeProcess(process, &exitCode)) {
        updateCoreAvailability();
        QTimer::singleShot(250, this, &MainWindow::pollServiceCommand);
        return;
    }
    CloseHandle(process);
    serviceCommandProcess_ = 0;
    finishServiceCommand(static_cast<int>(exitCode));
#endif
}

void MainWindow::finishServiceCommand(int exitCode, const QString &details) {
    if (repairSession_) {
        readRepairSession();
        repairSessionDone_ = repairSessionDone_ || bool(repairConsentDialog_);
        if (repairConsentDialog_) repairConsentDialog_->reject();
        if (repairSocket_) {
            repairSocket_->disconnect(this);
            repairSocket_->abort();
            repairSocket_->deleteLater();
            repairSocket_ = nullptr;
        }
#ifdef Q_OS_WIN
        const auto recoveryInstance = proofRequired_ && proofWriteAttempted_ && repairMutationWrites_ == 1
            ? approvedRepairIdentity_.value("instance").toString() : QString{};
        if (!approvedRepairIdentity_.isEmpty()) {
            if (proofRequired_) {
                proofMark("result", !proofWriteAttempted_ ? "not_sent" : !repairSessionDone_ ? "unknown"
                    : repairSessionOK_ && exitCode == 0 ? "recovered" : "not_confirmed", proofStageStarted_);
                appendLog(QStringLiteral("Conditional recovery write attempts: %1").arg(int(proofWriteAttempted_)));
            }
            appendLog(tr("Restore broker mutating requests sent: %1").arg(repairMutationWrites_));
            if (approvedRepairIdentity_.contains("recovery_identity") && !repairSessionDone_ && (repairMutationWrites_ || proofWriteAttempted_))
                repairFailure_ = tr("Conditional recovery outcome is unknown.");
        }
        approvedRepairIdentity_ = {};
        proofRequired_ = false;
        pinnedServiceImage_.reset();
        pinnedRepairImage_.reset();
#endif
        repairSession_ = false;
        repairCommandPending_ = false;
        repairCommandStarted_ = -1;
        repairWatchdogExpired_ = false;
        servicePermissionCanceled_ = exitCode == 126;
        if (!guardedRestoreRequest_.isEmpty()) {
            queryGuardedRestore(guardedRestoreRequest_.value("operation_id").toString());
            return;
        }
        if (exitCode == 0 && repairSessionDone_ && repairSessionOK_) {
            if (!development_->brokerRestoredSystem()) {
                repairFailure_ = tr("The interrupted session could not be finalized safely.");
                repairHistory_.append(repairFailure_);
                availabilityVerificationFailed_ = true;
                appendLog(tr("Service repair failed: %1").arg(repairFailure_));
                updateCoreAvailability();
                return;
            }
#ifdef Q_OS_WIN
            cleanupBlocked_ = !recoveryInstance.isEmpty();
#else
            cleanupBlocked_ = false;
#endif
            serviceStartBlock_ = DevelopmentCore::StartBlock::None;
            repairStopFailed_ = false;
            repairVerificationPending_ = true;
#ifdef Q_OS_WIN
            awaitingRepairStatus_ = true;
            repairStatusSeen_ = false;
            awaitingRecoveryInstance_ = recoveryInstance;
            if (!recoveryInstance.isEmpty()) proofStageStarted_ = pollClock_.elapsed();
#endif
            appendLog(tr("Repair steps completed; verifying service readiness."));
            beginAvailabilityVerification();
        } else {
            if (servicePermissionCanceled_) repairFailure_ = tr("Permission was not granted");
            else if (repairFailure_.isEmpty()) repairFailure_ = tr("Failed step: %1 (code %2)")
                .arg(serviceCommandDescription_).arg(exitCode);
            repairHistory_.append(repairFailure_);
            if (!details.trimmed().isEmpty()) repairHistory_.append(safeCoreDiagnostic(details.toUtf8()));
            availabilityVerificationFailed_ = true;
            appendLog(tr("Service repair failed: %1").arg(repairFailure_));
        }
        refreshServiceStatus();
        updateCoreAvailability();
        return;
    }
    repairCommandPending_ = false;
    repairCommandStarted_ = -1;
    repairWatchdogExpired_ = false;
#ifdef Q_OS_WIN
    // Only the paired Core can diagnose a missing owner grant on a legacy service.
    if (plainServiceStart(repairCommand_)) serviceStartGrantRequired_ = exitCode == 78;
#endif
    if (repairCommand_ == QStringList{"service", "stop"}) repairStopFailed_ = exitCode != 0;
#ifdef Q_OS_WIN
    // Core reports command failure as 1. Permission and migration outcomes are separate.
    if (repairCommand_ == QStringList{"service", "start"}) serviceStartFailed_ = exitCode == 1;
#endif
    if (exitCode != 0) repairFailure_ = tr("Failed step: %1 (code %2)").arg(serviceCommandDescription_).arg(exitCode);
    if (exitCode != 0) {
        repairHistory_.append(repairFailure_);
        if (repairCommand_ == QStringList{"service", "start"}) manualServiceStartPending_ = false;
    }
    const bool continueRecovery = recoveryCommand_ && startAfterRecovery_ && exitCode == 0;
    startAfterRecovery_ = false;
    const bool startup = startupServiceCommand_;
    startupServiceCommand_ = false;
    if (startup && exitCode != 0) finishStartupPreparation(false,
        exitCode == 126 ? tr("Service launch permission was canceled.") : tr("The service could not be started."));
    const bool verifyAvailability = verifyServiceCommand_;
    verifyServiceCommand_ = false;
    if (recoveryCommand_ && exitCode == 0) {
        cleanupBlocked_ = false;
        serviceStartBlock_ = DevelopmentCore::StartBlock::None;
        startupDiagnostic_.clear();
        recoveryVerified_ = true;
    }
    recoveryCommand_ = false;
    const bool finishedCoreUpdate = coreUpdateCommand_;
    coreUpdateCommand_ = false;
    if (finishedCoreUpdate) {
        refreshCoreAfterUpdate();
        updater_.setInstalling(false);
#ifdef Q_OS_LINUX
        constexpr bool linuxHelper = true;
#else
        constexpr bool linuxHelper = false;
#endif
        if (CoreUpdateStaging::afterHelper(exitCode, linuxHelper) == CoreUpdateStaging::Action::Discard)
            updater_.discardStaged();
    }
    if (finishedCoreUpdate && exitCode != 0) {
        reconnectProfileAfterUpdate_.clear();
        expectedCoreVersionAfterUpdate_.clear();
    }
    for (auto *button : {serviceInstallButton_, serviceStartButton_, serviceStopButton_, serviceUpdateButton_, serviceUninstallButton_, serviceRecoveryButton_})
        button->setEnabled(true);
    serviceAutomaticCheck_->setEnabled(true);
#ifdef Q_OS_LINUX
    if (exitCode == 126) {
        servicePermissionCanceled_ = true;
        startServiceAfterInstall_ = false;
        serviceStatusLabel_->setText(tr("Service: action canceled"));
        serviceStatusLabel_->setStyleSheet(themedStyle("color: #b54708"));
        appendLog(serviceCommandDescription_ + tr(": action canceled"));
        if (finishedCoreUpdate) coreUpdateLabel_->setText(withStagedCoreUpdate(tr("Core update canceled")));
        refreshServiceStatus();
        return;
    }
#endif
    if (exitCode != 0) {
        startServiceAfterInstall_ = false;
        appendLog(details.isEmpty() ? serviceCommandDescription_ + tr(": error, code %1").arg(exitCode)
                                    : serviceCommandDescription_ + QStringLiteral(": ") + details);
        refreshServiceStatus();
        serviceRecoveryButton_->show();
        if (finishedCoreUpdate) {
            coreUpdateLabel_->setText(tr("Core service update failed; checking service state"));
            QMessageBox::warning(this, tr("Core update"), TrustedCore::failureMessage(exitCode, details));
        }
    } else {
        serviceRecoveryButton_->hide();
        appendLog(serviceCommandDescription_ + tr(": completed"));
        if (startServiceAfterInstall_ || continueRecovery) {
            startServiceAfterInstall_ = false;
            requestServiceStart();
            return;
        }
        refreshServiceStatus();
        if (verifyAvailability) {
            if (startup) startupDeadline_ = pollClock_.elapsed() + 30000;
            beginAvailabilityVerification(startup);
        }
        if (finishedCoreUpdate) {
            coreUpdateAwaitingResult_ = true;
            coreUpdateLabel_->setText(tr("Core service updated; verifying version and connection state…"));
        }
    }
}

void MainWindow::refreshCoreAfterUpdate() {
    if (nativeOwnerBlocked_) return;
    invalidateConnection();
    QTimer::singleShot(0, this, &MainWindow::poll);
}

void MainWindow::reportCoreUpdateResult(const QString &message) {
    coreUpdateLabel_->setText(message);
    appendLog(message);
}

#ifdef Q_OS_WIN
bool MainWindow::installedStoppedService() const {
#ifdef BIMERON_CONTROL_FIXTURE_ENDPOINTS
    if (!qEnvironmentVariableIsEmpty("BIMERON_TEST_EMERGENCY_ENDPOINT"))
        return property("emergencyFixtureStopped").toBool();
#endif
    auto manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!manager) return false;
    auto service = OpenServiceW(manager, L"BimeronCore", SERVICE_QUERY_CONFIG | SERVICE_QUERY_STATUS);
    CloseServiceHandle(manager);
    if (!service) return false;
    SERVICE_STATUS_PROCESS status{};
    DWORD bytes = 0;
    const bool stopped = QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO,
        reinterpret_cast<BYTE *>(&status), sizeof(status), &bytes) && status.dwCurrentState == SERVICE_STOPPED;
    if (stopped) QueryServiceConfigW(service, nullptr, 0, &bytes);
    std::vector<BYTE> buffer(stopped ? bytes : 0);
    auto *config = reinterpret_cast<QUERY_SERVICE_CONFIGW *>(buffer.data());
    const bool eligible = !buffer.empty() && QueryServiceConfigW(service, config, bytes, &bytes)
        && config->dwServiceType == SERVICE_WIN32_OWN_PROCESS && config->dwStartType != SERVICE_DISABLED
        && QString::fromWCharArray(config->lpServiceStartName).compare("LocalSystem", Qt::CaseInsensitive) == 0;
    CloseServiceHandle(service);
    if (!eligible) return false;
    int argc = 0;
    auto argv = CommandLineToArgvW(config->lpBinaryPathName, &argc);
    const QString image = argc == 4 ? QString::fromWCharArray(argv[0]) : QString{};
    const bool expected = argc == 4 && QFileInfo(image).fileName().compare("bimeron.exe", Qt::CaseInsensitive) == 0
        && QString::fromWCharArray(argv[1]) == "service" && QString::fromWCharArray(argv[2]) == "run"
        && QString::fromWCharArray(argv[3]).startsWith("S-1-");
    if (argv) LocalFree(argv);
    return expected && TrustedCore::protectedExecutable(image);
}
bool MainWindow::serviceStartLocationTrusted() const {
#ifdef BIMERON_CONTROL_FIXTURE_ENDPOINTS
    if (!qEnvironmentVariableIsEmpty("BIMERON_TEST_EMERGENCY_ENDPOINT")) return true;
#endif
    return developerMode_ || (TrustedCore::protectedExecutable(coreExecutablePath())
        && TrustedCore::protectedExecutable(QCoreApplication::applicationFilePath()));
}

bool MainWindow::canStartStoppedService() const {
    return !nativeSession_ && !nativeOwnerBlocked_ && !development_->local() && !development_->interruptedRecovery()
        && !cleanupBlocked_ && updateResidual_.isEmpty() && !repairStopFailed_ && !serviceStartFailed_ && !serviceStartGrantRequired_
        && !availabilityVerificationDeadline_ && !awaitingRepairStatus_
        && serviceStartBlock_ == DevelopmentCore::StartBlock::None && installedStoppedService() && serviceStartLocationTrusted();
}
#endif

void MainWindow::requestServiceStart() {
#ifdef Q_OS_WIN
    if (!repairCommandTest_ && !canStartStoppedService()) return;
#endif
    if (manualServiceStartPending_ || manualStartInspection_ || controlBlocked()
        || development_->local() || repairStopFailed_ || repairCommandPending_) return;
#ifdef Q_OS_WIN
    if (helloReady_) invalidateConnection(true);
    manualServiceStartPending_ = true;
    availabilityVerificationFailed_ = false;
    servicePermissionCanceled_ = false;
    repairFailure_.clear();
#endif
    autoConnectAttempted_ = true;
    startupDiagnostic_.clear();
    manualStartInspection_ = true;
    updateCoreAvailability();
    const quint64 generation = serviceProbeGeneration_;
    const auto inspect = [this](std::function<void(DevelopmentCore::StartInspection)> done) {
        if (repairInspectionTest_) repairInspectionTest_(std::move(done));
        else development_->inspectSystemStart(std::move(done));
    };
    inspect([this, generation](DevelopmentCore::StartInspection inspection) {
        const bool allowed = inspection.allowed();
        const QString diagnostic = inspection.diagnostic;
        manualStartInspection_ = false;
        if (generation != serviceProbeGeneration_ || quitRequested_
            || helloReady_ || controlBlocked() || !operation_.isEmpty()) {
            manualServiceStartPending_ = false;
            updateCoreAvailability();
            return;
        }
        if (!allowed) {
            manualServiceStartPending_ = false;
            serviceStartBlock_ = inspection.reason;
            startupDiagnostic_ = diagnostic;
            updateCoreAvailability();
            return;
        }
#ifdef Q_OS_WIN
        if (!repairCommandTest_ && !canStartStoppedService()) {
            manualServiceStartPending_ = false;
            updateCoreAvailability();
            return;
        }
#endif
        if (!runServiceCommand({"service", "start"}, tr("Starting service"))) {
            manualServiceStartPending_ = false;
            refreshServiceStatus();
        }
        updateCoreAvailability();
    });
}

void MainWindow::finishStartupPreparation(bool success, const QString &diagnostic) {
    startupPreparationPending_ = false;
    startupPreparationFailed_ = !success;
    startupDiagnostic_ = diagnostic;
    if (!success) autoConnectAttempted_ = true;
    updateCoreAvailability();
}

void MainWindow::advanceStartupPreparation(std::function<void()> start) {
    if (!startupPreparationPending_ || !pendingRestoreId_.isEmpty()) return;
    if (developerMode_ || development_->local() || development_->busy() || development_->failed()
        || development_->interruptedRecovery() || cleanupBlocked_ || quitRequested_) {
        finishStartupPreparation(false);
        return;
    }
    if (helloReady_ && !statusNeeded_) { finishStartupPreparation(true); return; }
    // A privileged helper remains tracked even while its authorization prompt is open.
    if (serviceCommandProcess_ || linuxServiceProcess_) return;
    if (pollClock_.elapsed() >= startupDeadline_) {
        finishStartupPreparation(false, tr("Core readiness could not be verified in time. Retry the check or save diagnostics."));
        return;
    }
    if (!startupIpcChecked_) return;
    // A service pipe without a running SCM process is untrusted and never
    // written, but startup still waits for the service like an absent pipe.
    if (availabilityFailure_ != CoreClient::Failure::Transport && availabilityFailure_ != CoreClient::Failure::Timeout
        && availabilityFailure_ != CoreClient::Failure::ServiceNotRunning) {
        finishStartupPreparation(false);
        return;
    }
    if (serviceObservation_ == ServiceObservation::Missing || serviceObservation_ == ServiceObservation::Failed
        || serviceObservation_ == ServiceObservation::Paused) {
        finishStartupPreparation(false);
        return;
    }
    if (serviceObservation_ != ServiceObservation::Stopped || startupStartAttempted_) return;
    startupStartAttempted_ = true;
    const quint64 generation = serviceProbeGeneration_;
    const auto inspected = [this, generation, start](DevelopmentCore::StartInspection inspection) {
        const bool allowed = inspection.allowed();
        const QString diagnostic = inspection.diagnostic;
        if (!startupPreparationPending_ || generation != serviceProbeGeneration_) return;
        if (!allowed) { serviceStartBlock_ = inspection.reason; finishStartupPreparation(false, diagnostic); return; }
        if (development_->busy() || development_->failed() || development_->local() || cleanupBlocked_
            || coreUpdateCommand_ || coreUpdateAwaitingResult_ || !operation_.isEmpty() || quitRequested_) {
            finishStartupPreparation(false);
            return;
        }
#ifdef Q_OS_WIN
        if (!canStartStoppedService()) {
            finishStartupPreparation(false, tr("Safe startup could not be verified."));
            return;
        }
#endif
        if (start) { start(); return; }
        if (!QFileInfo::exists(coreExecutablePath())) {
            finishStartupPreparation(false, tr("The core CLI was not found next to the application."));
            return;
        }
        if (!runServiceCommand({"service", "start"}, tr("Starting service"), true)) {
            startupServiceCommand_ = false;
            finishStartupPreparation(false, tr("The service could not be started."));
        }
    };
    if (start) inspected({}); // Isolated tests replace preflight and dispatch, but still check the registered image.
    else development_->inspectSystemStart(inspected);
}

void MainWindow::beginAvailabilityVerification(bool startup) {
    invalidateConnection(true);
#ifdef Q_OS_WIN
    verifyingServiceStart_ = (startup || manualServiceStartPending_) && repairCommand_ == QStringList{"service", "start"};
#endif
    if (!startup) autoConnectAttempted_ = true;
    retryAt_ = 0;
    availabilityVerificationFailed_ = false;
    availabilityVerificationDeadline_ = pollClock_.elapsed() + 30000;
    requestHello();
    updateCoreAvailability();
}

bool MainWindow::retryCoreAvailability() {
    if (development_->busy() || serviceCommandProcess_ || linuxServiceProcess_
        || coreUpdateCommand_ || quitRequested_ || repairCommandPending_) return false;
    coreManagementResult_ = ServiceWindowResult::Current;
    availabilityIpcCheckPending_ = !development_->failed() && !development_->interruptedRecovery()
        && !nativeOwnerBlocked_;
    availabilityIpcCheckQueued_ = availabilityIpcCheckPending_ && core_.busy();
    if (availabilityIpcCheckPending_) {
        autoConnectAttempted_ = true;
        statusNeeded_ = true;
        retryAt_ = 0;
    }
    availabilityVerificationFailed_ = false;
    serviceTransitionSince_ = -1;
    if (serviceStartBlock_ != DevelopmentCore::StartBlock::None && !manualStartInspection_ && !development_->local()) {
        manualStartInspection_ = true;
        const auto generation = serviceProbeGeneration_;
        auto done = [this, generation](DevelopmentCore::StartInspection inspection) {
            manualStartInspection_ = false;
            if (generation != serviceProbeGeneration_ || quitRequested_) return;
            serviceStartBlock_ = inspection.reason;
            startupDiagnostic_ = inspection.diagnostic;
            updateCoreAvailability();
        };
        if (repairInspectionTest_) repairInspectionTest_(done);
        else development_->inspectSystemStart(done);
    }
    if (serviceStatusProcess_) {
        discardProcess(serviceStatusProcess_, this);
        serviceStatusProcess_ = nullptr;
    }
    refreshServiceStatus();
    if (availabilityIpcCheckPending_ && !availabilityIpcCheckQueued_) {
        if (helloReady_) requestStatus();
        else requestHello();
    }
    updateCoreAvailability();
    return true;
}

void MainWindow::openCoreManagement() {
    if (!coreManagement_ || !isVisible() || coreManagementOpenTimer_->isActive()) return;
    if (coreManagement_->isVisible()) {
        coreManagement_->raise();
        coreManagement_->activateWindow();
        return;
    }
    coreManagementInitiator_ = qobject_cast<QPushButton *>(sender());
    if (coreManagementInitiator_) coreManagementInitiator_->setEnabled(false);
    if (!retryCoreAvailability()) {
        finishCoreManagementOpen(ServiceWindowResult::Busy);
        return;
    }
    coreManagementOpenTimer_->start(12000);
    updateCoreAvailability();
}

void MainWindow::cancelCoreManagementOpen() {
    if (!coreManagementOpenTimer_) return;
    coreManagementOpenTimer_->stop();
    if (coreManagementInitiator_) coreManagementInitiator_->setEnabled(true);
    coreManagementInitiator_.clear();
}

void MainWindow::finishCoreManagementOpen(ServiceWindowResult result) {
    cancelCoreManagementOpen();
    if (!isVisible() || quitRequested_ || !coreManagement_) return;
    coreManagementResult_ = result;
    if (result != ServiceWindowResult::Current) updateCoreAvailability();
    coreManagement_->show();
    coreManagement_->raise();
    coreManagement_->activateWindow();
}

void MainWindow::updateCoreAvailability() {
    if (!serviceStateLogged_ || loggedServiceState_ != serviceObservation_ || loggedServiceStateCode_ != serviceStateCode_) {
        const QHash<ServiceObservation, QString> labels{
            {ServiceObservation::Unknown, tr("unknown")}, {ServiceObservation::Missing, tr("Not installed")},
            {ServiceObservation::Stopped, tr("Stopped")}, {ServiceObservation::Running, tr("Running")},
            {ServiceObservation::Transitional, tr("Service is changing state")},
            {ServiceObservation::Paused, tr("paused")}, {ServiceObservation::Failed, tr("Unavailable")}};
        const QHash<QString, QString> transitions{{"2", tr("starting")}, {"3", tr("stopping")},
            {"5", tr("resuming")}, {"6", tr("pausing")}};
        const QString status = serviceObservation_ == ServiceObservation::Transitional
            ? transitions.value(serviceStateCode_, labels.value(serviceObservation_)) : labels.value(serviceObservation_);
        appendLog(tr("Service status: %1").arg(status));
        loggedServiceState_ = serviceObservation_;
        loggedServiceStateCode_ = serviceStateCode_;
        serviceStateLogged_ = true;
    }
    while (repairHistory_.size() > 64) repairHistory_.removeFirst();
    if ((serviceCommandProcess_ || linuxServiceProcess_ || repairCommandPending_)
        && repairCommandStarted_ >= 0 && pollClock_.elapsed() - repairCommandStarted_ >= repairWatchdogMs_
        && !repairWatchdogExpired_) {
        repairWatchdogExpired_ = true;
        repairFailure_ = tr("The service operation is still running after two minutes. Cleanup is unconfirmed. Keep this application open, inspect the operating system permission prompt and service status, and wait for completion. Do not start another Core or force termination.");
        repairHistory_.append(repairFailure_);
    }
    if (!connectionLabel_) return;
    bool ready = pendingRestoreId_.isEmpty() && !repairSession_ && helloReady_ && !statusNeeded_ && !cleanupBlocked_ && !availabilityIpcCheckPending_
        && !development_->failed() && !development_->busy();
#ifdef Q_OS_WIN
    if (awaitingRepairStatus_) ready = false;
    if (ready) serviceStartFailed_ = false;
#endif
    if (ready) { serviceStartBlock_ = DevelopmentCore::StartBlock::None; repairStopFailed_ = false; }
    const bool busy = development_->busy() || serviceCommandProcess_ || linuxServiceProcess_
        || coreUpdateCommand_ || coreUpdateAwaitingResult_ || quitRequested_ || startupPreparationPending_ || manualStartInspection_ || serviceStatusProcess_ || repairCommandPending_ || repairSession_
        || availabilityIpcCheckPending_;
    if (ready) availabilityVerificationFailed_ = false;
    if (availabilityVerificationDeadline_) {
        if (ready) availabilityVerificationDeadline_ = 0;
        else if (pollClock_.elapsed() >= availabilityVerificationDeadline_) {
            availabilityVerificationDeadline_ = 0;
            availabilityVerificationFailed_ = true;
#ifdef Q_OS_WIN
            residualResponseUntil_ = 0;
            if (repairCommand_ == QStringList{"service", "start"}) serviceStartFailed_ = true;
#endif
            repairFailure_ = tr("Failed step: waiting for service response (timeout)");
#ifdef Q_OS_WIN
            if (awaitingRepairStatus_ && repairStatusSeen_)
                repairFailure_ = tr("The service responded, but readiness could not be verified.");
            if (!awaitingRecoveryInstance_.isEmpty())
                proofMark("readiness", repairStatusSeen_ ? "unready" : "no_status", proofStageStarted_);
#endif
            repairHistory_.append(repairFailure_);
        }
    }
    if (repairVerificationPending_ && (ready || (!availabilityVerificationDeadline_ && availabilityVerificationFailed_))) {
        repairVerificationPending_ = false;
        appendLog(ready ? tr("Service repair completed: ready to connect.")
            : tr("Service repair failed: %1").arg(repairFailure_));
    }
    if (manualServiceStartPending_ && (ready || availabilityVerificationFailed_))
        manualServiceStartPending_ = false;
    repairSnapshot_ = {pollClock_.elapsed(), serviceProbeGeneration_, QFileInfo(coreExecutablePath()).isFile(),
        serviceObservation_, availabilityFailure_, serviceStartBlock_, ready,
        bool(serviceStatusProcess_) || manualStartInspection_ || startupPreparationPending_ || availabilityIpcCheckPending_,
        bool(serviceCommandProcess_) || bool(linuxServiceProcess_) || development_->busy() || repairCommandPending_ || repairSession_,
        availabilityVerificationDeadline_ != 0,
        cleanupBlocked_ || (development_->interruptedRecovery() && development_->interruptedCleanupRequired()),
        development_->interruptedRecovery(), development_->failed() || (development_->local() && !ready),
        availabilityVerificationFailed_ || !repairFailure_.isEmpty()};
    repairSnapshot_.stopFailed = repairStopFailed_;
    repairSnapshot_.helperTrusted = developerMode_ || !TrustedCore::repairExecutable().isEmpty()
        || (TrustedCore::protectedExecutable(coreExecutablePath())
        && TrustedCore::protectedExecutable(QCoreApplication::applicationFilePath()));
    if (repairSnapshotTest_) repairSnapshotTest_(repairSnapshot_);
    repairDiagnosis_ = ConnectionRepair::diagnose(repairSnapshot_);
    if (coreManagement_) {
        if (auto *progress = coreManagement_->findChild<QProgressBar *>("repairProgress"))
            progress->setVisible(repairSnapshot_.executing || repairSnapshot_.verifying);
    }
    QString title;
    QString message;
    QString action;
    recoveryAction_ = repairDiagnosis_.action;
    using Cause = ConnectionRepair::Cause;
#ifdef Q_OS_WIN
    const bool repairBrokerAvailable = repairCommandTest_ || !TrustedCore::repairExecutable().isEmpty();
#endif
    switch (repairDiagnosis_.cause) {
    case Cause::Checking:
        title = repairDiagnosis_.phase == ConnectionRepair::Phase::Executing
            ? serviceCommandDescription_ : tr("Checking what prevents connection");
        message = repairDiagnosis_.phase == ConnectionRepair::Phase::Verifying
            ? tr("Waiting for service response") : tr("Checking application components, system service and service response.");
        break;
    case Cause::ComponentsUntrusted:
        title = tr("Application location is not trusted");
        message = tr("Restore uses the protected repair broker to inspect and repair the service."); break;
    case Cause::ComponentsMissing:
        title = tr("Application components are missing");
        message = tr("Restore checks trusted components and repairs the service while preserving profiles and settings."); break;
    case Cause::Cleanup:
        title = tr("Network recovery required");
#ifdef Q_OS_WIN
        if (serviceObservation_ == ServiceObservation::Running) {
            message = tr("The service is running, but network cleanup from the previous session is unconfirmed.");
            break;
        }
#endif
        message = tr("The previous Core exited without confirmed network cleanup. Restore the network before starting the service."); break;
    case Cause::Interrupted:
        title = tr("Interrupted developer session");
        message = tr("Complete restoration, start the system service and verify its response."); break;
    case Cause::Local:
        title = tr("Previous developer session is still running");
        message = tr("Return to the system service. The local session must close safely before the service starts."); break;
    case Cause::Ready:
        title = tr("Ready to connect"); message = tr("The service is running and responding."); break;
    case Cause::Conflict:
        title = tr("Another process may be using the connection service");
        message = tr("Restore checks ownership and cleanup before making changes. Unknown processes will not be stopped."); break;
    case Cause::Permission:
        title = tr("Cannot inspect the service with current permissions");
        message = tr("Restore requests administrator permission and checks service access."); break;
    case Cause::Incompatible:
        title = tr("Application and service versions differ");
        message = tr("Restore checks for a trusted compatible service component and verifies readiness."); break;
    case Cause::Untrusted:
        title = tr("Service identity could not be verified");
        message = tr("Restore checks service identity before making changes."); break;
    case Cause::IdentityRejected:
        title = tr("The service needs to be updated or repaired");
        message = untrustedServerGuidance(errorCatalog()); break;
    case Cause::Missing:
        title = tr("Connection service is not installed");
        message = tr("Install and start the service. Administrator permission will be requested; profiles remain disconnected."); break;
    case Cause::Stopped:
        title = servicePermissionCanceled_ ? tr("Permission was not granted") : tr("Connection service is stopped");
        message = tr("Start the service and allow the operating system permission prompt. Readiness will be verified without connecting a profile."); break;
    case Cause::Unresponsive:
        title = tr("Service is running but not responding");
#ifdef Q_OS_WIN
        message = repairBrokerAvailable
            ? tr("Service repair checks ownership and asks for consent before stopping or changing the service.")
            : tr("The trusted repair component is unavailable. Ask an administrator to install the official Bimeron package with the repair component.");
#else
        message = tr("Restore verifies ownership, stops the service safely and checks cleanup before restarting.");
#endif
        break;
    case Cause::Transition:
        title = tr("Service is changing state");
        message = tr("Restore checks the pending operation within a bounded repair session."); break;
    case Cause::StopFailed:
        title = tr("Service could not be stopped");
        message = tr("Restore checks the failed stop and cleanup. Another service will start only when it is safe."); break;
    case Cause::Unknown:
        title = tr("Service state could not be determined");
        message = tr("Restore diagnoses the service and applies only a remedy supported by fresh evidence."); break;
    }
    const bool helperAvailable = repairSnapshot_.helperAvailable;
    action = repairSnapshot_.executing ? tr("Restoring") : tr("Restore");
    bool responding = ready;
#ifdef Q_OS_WIN
    if (repairDiagnosis_.cause == Cause::Cleanup && serviceObservation_ == ServiceObservation::Running
        && coreManagementResult_ == ServiceWindowResult::Current && !busy && helloReady_ && !statusNeeded_
        && pollClock_.elapsed() < residualResponseUntil_) responding = true;
#endif
    if (repairFindings_) repairFindings_->setText(tr("Application components: %1\nSystem service: %2\nConnection to service: %3")
        .arg(helperAvailable ? (repairSnapshot_.helperTrusted ? tr("Available") : tr("Untrusted location")) : tr("Missing"),
             serviceObservation_ == ServiceObservation::Running ? tr("Running") : serviceObservation_ == ServiceObservation::Stopped ? tr("Stopped") : serviceObservation_ == ServiceObservation::Missing ? tr("Not installed") : tr("Not established"),
             responding ? tr("Responding") : tr("Not established")));
    if (repairRefresh_) repairRefresh_->setEnabled(!busy);
    // A native owner snapshot is the authoritative connection presentation.
    // A pending status refresh blocks controls, but does not invalidate the
    // connection snapshot already received from an available Core.
    const bool connectionAvailable = !repairSession_ && helloReady_ && !cleanupBlocked_
        && !development_->failed() && !development_->busy();
    if (!connectionAvailable && !nativeOwnerBlocked_) {
        const bool residual = helloReady_ && cleanupBlocked_ && reconnect_.residualProtection;
        connectionLabel_->setText(residual ? ReconnectPolicy::residualProtectionText()
            : startupPreparationPending_ || availabilityVerificationDeadline_
            ? tr("Preparing connection…") : !startTimeoutMessage_.isEmpty() ? startTimeoutMessage_ : tr("Could not prepare connection"));
        connectionLabel_->setStyleSheet(themedStyle(startupPreparationPending_ || availabilityVerificationDeadline_
            ? "color: #66768a" : "color: #c62828"));
    }
    if (serviceStatusLabel_ && (development_->interruptedRecovery() || development_->failed())) serviceStatusLabel_->setText(tr("Recovery required"));
    else if (serviceStatusLabel_ && development_->local()) serviceStatusLabel_->setText(tr("Local Core"));
    if (coreManagementClose_) coreManagementClose_->setText(tr("Close"));
    if (repairWatchdogExpired_) {
        title = tr("Service operation is still running");
        message = repairFailure_;
    }
    QString failureDetail = repairFailure_;
    bool showFailure = !busy && !ready && !repairFailure_.isEmpty();
#ifdef Q_OS_WIN
    const bool failedStart = serviceStartFailed_ && repairCommand_ == QStringList{"service", "start"};
    // A fresh residual diagnosis explains a start timeout. Keep the timeout in Details.
    if (failedStart && repairDiagnosis_.cause == Cause::Cleanup && helloReady_ && !statusNeeded_
        && reconnect_.residualProtection) {
        showFailure = false;
        if (!failureDetail.isEmpty()) failureDetail.prepend(tr("Previous start attempt") + '\n');
    }
#endif
    if (showFailure) {
        title = tr("Service repair failed");
        message = repairFailure_;
    }
    if (coreManagementResult_ == ServiceWindowResult::Timeout) {
        title = tr("Service check timed out");
        message = tr("Close this window and open it again to check the current status.");
    } else if (coreManagementResult_ == ServiceWindowResult::Busy) {
        title = tr("Service operation is still running");
        message = tr("Open this window again after the operation finishes.");
    }
#ifdef Q_OS_WIN
    if (ready) {
        serviceStartGrantRequired_ = false;
        residualIdentityRequired_ = false;
    }
    const bool stoppedService = serviceObservation_ == ServiceObservation::Stopped;
    const bool canStartService = stoppedService && !busy && !controlBlocked() && canStartStoppedService();
    if (!updateResidual_.isEmpty()) {
#ifdef BIMERON_RESTORE_TARGET_SHA256
        if (capabilities_.value("guarded_restore_contract") != QJsonValue(1))
#endif
            recoveryAction_ = RecoveryAction::None;
        if (coreManagementResult_ == ServiceWindowResult::Current && !busy) {
            title = tr("Protection after an update is active");
            message = tr("Bimeron resumes protection through the existing update flow when the matching VPN profile is available.");
        }
    } else if (stoppedService && coreManagementResult_ == ServiceWindowResult::Current && !busy
               && recoveryAction_ == RecoveryAction::Restore) {
        if (canStartService) {
            title = servicePermissionCanceled_ ? tr("Permission was not granted") : tr("Connection service is stopped");
            action = tr("Start service");
            message = tr("Start Core and check that it is ready.");
        } else if (!repairBrokerAvailable) {
            message = tr("The trusted repair component is unavailable. Ask an administrator to install the official Bimeron package with the repair component.");
        } else {
            action = tr("Restore service");
            if (serviceStartGrantRequired_ && !cleanupBlocked_ && !servicePermissionCanceled_ && !repairStopFailed_
                && plainServiceStart(repairCommand_) && serviceStartBlock_ == DevelopmentCore::StartBlock::None) {
                title = tr("Connection service is stopped");
                message = tr("Restore the service once with administrator permission to let your account start Core.");
            } else if (failedStart && showFailure) title = tr("Could not start Bimeron Core");
            else if (repairDiagnosis_.cause == Cause::Stopped && (repairFailure_.isEmpty() || failedStart))
                message = tr("Restore checks trusted components and repairs the service while preserving profiles and settings.");
        }
    }
#endif
    if (coreManagementTitle_) coreManagementTitle_->setText(title);
    if (coreManagement_) coreManagement_->setWindowTitle(tr("Bimeron service"));
    if (settingsAvailability_) settingsAvailability_->setText(message);
    const auto probeDescription = [](const QString &category) {
        if (category == "timeout") return tr("Service check timed out");
        if (category == "process-failure") return tr("Service check process failed");
        if (category == "command-failure") return tr("Service check command failed");
        if (category == "malformed-response") return tr("Invalid service check response");
        if (category == "observed") return tr("Service state received");
        return tr("Unknown state");
    };
    const QString probeDiagnostic = QStringList{
        failedProbe_.isEmpty() ? QString{} : tr("Service check: %1; code %2; duration %3 ms; observed %4 UTC")
            .arg(probeDescription(failedProbe_.value("category").toString())).arg(failedProbe_.value("exitCode").toInt())
            .arg(failedProbe_.value("durationMs").toDouble()).arg(QDateTime::fromMSecsSinceEpoch(qint64(failedProbe_.value("observedAt").toDouble()), Qt::UTC).toString(Qt::ISODate)),
        failedProbe_.value("details").toString(),
        probeCategory_.isEmpty() ? QString{} : tr("Service check: %1; code %2; duration %3 ms; observed %4 UTC").arg(probeDescription(probeCategory_)).arg(probeExitCode_).arg(probeDurationMs_).arg(QDateTime::fromMSecsSinceEpoch(probeObservedAt_, Qt::UTC).toString(Qt::ISODate)),
    }.filter(QRegularExpression(".+")).join("\n");
    if (coreManagementDetails_) {
        // The report retains full diagnostics; keep this non-scrolling dialog bounded.
        QString summary = QStringList{failureDetail, startupDiagnostic_, development_->failed() ? development_->status() : QString{}, lastCoreError_}.filter(QRegularExpression(".+")).join("\n");
        summary = QStringList{probeDiagnostic, summary}.filter(QRegularExpression(".+")).join("\n");
        coreManagementDetails_->setText(summary.left(420) + (summary.size() > 420 ? QStringLiteral("…") : QString{}));
        coreManagementDetails_->setVisible(!summary.isEmpty());
    }
    if (settingsRetry_) {
        settingsRetry_->setText(action);
        const bool canRestore = coreManagementResult_ == ServiceWindowResult::Current
            && recoveryAction_ == RecoveryAction::Restore;
#ifdef Q_OS_WIN
        const bool available = canRestore && !nativeSession_ && !nativeOwnerBlocked_
            && (canStartService || repairBrokerAvailable);
        settingsRetry_->setProperty("plainServiceStart", canStartService || manualServiceStartPending_);
        if (!stoppedService && available && !repairCommandTest_)
            settingsRetry_->setText(tr("Restore service"));
#else
        const bool available = canRestore;
#endif
        if (manualServiceStartPending_) settingsRetry_->setText(tr("Start service"));
        settingsRetry_->setVisible(available || manualServiceStartPending_);
        bool enabled = available && !busy && !manualServiceStartPending_;
#ifdef Q_OS_WIN
        if (proofRestoreAction() && proofClientsBusy()) enabled = false;
#endif
        settingsRetry_->setEnabled(enabled);
    }
    if (availabilityDetails_) {
        availabilityDetails_->setVisible(!ready && !startupPreparationPending_);
        availabilityDetails_->setEnabled(!busy && coreManagementInitiator_ != availabilityDetails_);
    }
    if (interruptedRecoveryButton_) interruptedRecoveryButton_->hide();
    const bool systemControls = !busy && !development_->local() && !development_->failed();
    for (auto *button : {serviceInstallButton_, serviceStartButton_, serviceStopButton_, serviceUpdateButton_, serviceUninstallButton_})
        if (button) button->setEnabled(systemControls);
    if (serviceAutomaticCheck_) serviceAutomaticCheck_->setEnabled(systemControls);
    if (serviceRecoveryButton_) {
#ifdef Q_OS_WIN
        const bool useRecoveryLink = settingsRetry_ && !settingsRetry_->isHidden();
        if (serviceRecoveryButton_->property("inlineRecoveryLink").toBool() != useRecoveryLink) {
            auto *linkRow = coreManagement_->findChild<QHBoxLayout *>("coreManagementRecoveryLink");
            auto *leftActions = coreManagement_->findChild<QHBoxLayout *>("coreManagementLeftActions");
            if (linkRow && leftActions) {
                (useRecoveryLink ? linkRow : leftActions)->insertWidget(useRecoveryLink ? 0 : 1, serviceRecoveryButton_);
                serviceRecoveryButton_->setProperty("inlineRecoveryLink", useRecoveryLink);
                serviceRecoveryButton_->setStyleSheet(useRecoveryLink ? themedStyle(
                    "QPushButton { border: none; background: transparent; color: #1267d6; min-height: 0; padding: 3px 0; }"
                    "QPushButton:hover, QPushButton:focus { text-decoration: underline; }") : QString{});
                QWidget::setTabOrder(useRecoveryLink ? serviceRecoveryButton_
                    : coreManagement_->findChild<QPushButton *>("coreManagementDetailsToggle"),
                    useRecoveryLink ? coreManagement_->findChild<QPushButton *>("coreManagementDetailsToggle")
                    : serviceRecoveryButton_);
            }
        }
        const bool showNetworkRecovery = !development_->local()
            && repairDiagnosis_.cause != Cause::Unresponsive;
        serviceRecoveryButton_->setVisible(showNetworkRecovery);
        serviceRecoveryButton_->setEnabled(showNetworkRecovery);
#else
        serviceRecoveryButton_->setVisible(repairDiagnosis_.cause == ConnectionRepair::Cause::Cleanup);
        serviceRecoveryButton_->setEnabled(!busy);
#endif
    }
    if (coreManagementOpenTimer_ && coreManagementOpenTimer_->isActive() && !busy && repairDiagnosis_.cause != Cause::Checking)
        finishCoreManagementOpen(ServiceWindowResult::Current);
}

void MainWindow::refreshServiceStatus() {
    if (QCoreApplication::arguments().contains("--visual-check") && probeTestMode_.isEmpty()) return;
    if (development_->local() || development_->busy() || development_->failed()) return;
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    if (!serviceStatusLabel_ || serviceCommandProcess_ || linuxServiceProcess_ || serviceStatusProcess_) return;
    auto *process = new QProcess(this);
    serviceStatusProcess_ = process;
    const quint64 generation = serviceProbeGeneration_;
    const qint64 probeStarted = pollClock_.elapsed();
    const auto finished = [this, process, generation, probeStarted](int exitCode, QProcess::ExitStatus exitStatus) {
        if (serviceStatusProcess_ != process) return;
        serviceStatusProcess_ = nullptr;
        process->deleteLater();
        if (generation != serviceProbeGeneration_ || development_->local() || development_->busy() || development_->failed()) return;
        probeObservedAt_ = QDateTime::currentMSecsSinceEpoch();
        probeDurationMs_ = pollClock_.elapsed() - probeStarted;
        probeExitCode_ = exitCode;
        const QByteArray standardOutput = process->readAllStandardOutput();
        const QByteArray standardError = process->readAllStandardError();
        const QString diagnostic = QString::fromUtf8(standardError + standardOutput).trimmed().left(8192);
        const QString previousDiagnostic = probeDiagnostic_;
        probeDiagnostic_.clear();
        probeCategory_ = process->property("probeTimedOut").toBool() ? QStringLiteral("timeout")
            : exitStatus != QProcess::NormalExit ? QStringLiteral("process-failure")
            : exitCode != 0 ? QStringLiteral("command-failure") : QStringLiteral("observed");
        const auto showActions = [this](bool install, bool start, bool stop, bool update, bool uninstall) {
            serviceInstallButton_->hide(); // Installation is the contextual primary action.
            serviceAutomaticCheck_->setVisible(install);
            Q_UNUSED(start);
            serviceStartButton_->hide(); // Starting is the contextual primary action.
            serviceStopButton_->setVisible(stop);
            serviceUpdateButton_->setVisible(update);
            coreUpdateLabel_->setVisible(update);
            betaUpdatesCheck_->setVisible(update);
            serviceUninstallButton_->setVisible(uninstall);
        };
        if (exitStatus != QProcess::NormalExit || exitCode != 0) {
            probeDiagnostic_ = diagnostic;
            serviceStateCode_.clear();
            const bool notInstalled = QRegularExpression(QStringLiteral("service (?:is )?not installed"), QRegularExpression::CaseInsensitiveOption).match(diagnostic).hasMatch();
            failedProbe_ = {{"category", probeCategory_}, {"exitCode", probeExitCode_}, {"durationMs", probeDurationMs_}, {"observedAt", probeObservedAt_}, {"details", probeDiagnostic_}};
            if (!diagnostic.isEmpty() && diagnostic != previousDiagnostic) appendLog(diagnostic);
            serviceObservation_ = notInstalled ? ServiceObservation::Missing : ServiceObservation::Failed;
            updateCoreAvailability();
            serviceStatusLabel_->setText(notInstalled ? tr("not installed") : tr("unavailable"));
            serviceStatusLabel_->setStyleSheet(themedStyle("color: #66768a"));
            showActions(notInstalled, false, false, false, false);
            return;
        }
        const QString output = QString::fromUtf8(standardOutput).trimmed();
        const QHash<QString, QString> states{{"1", tr("stopped")}, {"2", tr("starting")}, {"3", tr("stopping")}, {"4", tr("Running")}, {"5", tr("resuming")}, {"6", tr("pausing")}, {"7", tr("paused")}};
        const QHash<QString, QString> stateNames{{"1", "stopped"}, {"2", "start_pending"},
            {"3", "stop_pending"}, {"4", "running"}, {"5", "continue_pending"},
            {"6", "pause_pending"}, {"7", "paused"}};
        const auto match = QRegularExpression(QStringLiteral("^Service state: ([1-7])(?: \\(([a-z_]+)\\))?$")).match(output);
        QString code = match.captured(1);
        if (!match.captured(2).isEmpty() && match.captured(2) != stateNames.value(code)) code.clear();
        serviceStateCode_ = code;
        const QString state = states.value(code, tr("unknown"));
        serviceObservation_ = code == "1" ? ServiceObservation::Stopped
            : code == "4" ? ServiceObservation::Running
            : code == "7" ? ServiceObservation::Paused
            : states.contains(code) ? ServiceObservation::Transitional : ServiceObservation::Unknown;
        if (serviceObservation_ == ServiceObservation::Unknown) {
            probeCategory_ = QStringLiteral("malformed-response");
            probeDiagnostic_ = diagnostic;
            failedProbe_ = {{"category", probeCategory_}, {"exitCode", probeExitCode_}, {"durationMs", probeDurationMs_}, {"observedAt", probeObservedAt_}, {"details", probeDiagnostic_}};
            if (!diagnostic.isEmpty() && diagnostic != previousDiagnostic) appendLog(diagnostic);
        }
        if (serviceObservation_ == ServiceObservation::Transitional) {
            if (serviceTransitionSince_ < 0) serviceTransitionSince_ = pollClock_.elapsed();
        } else serviceTransitionSince_ = -1;
        updateCoreAvailability();
        if (code == "4") {
            serviceStatusLabel_->setText(state);
            serviceStatusLabel_->setStyleSheet(themedStyle("color: #16803c"));
        } else {
            serviceStatusLabel_->setText(state);
            serviceStatusLabel_->setStyleSheet(themedStyle((code == "2" || code == "3" || code == "5" || code == "6")
                ? "color: #b54708; font-weight: 600"
                : "color: #66768a"));
        }
        if (restoreAndStart_) {
            restoreAndStart_ = false;
            if (code == "1") QTimer::singleShot(0, this, &MainWindow::requestServiceStart);
            else if (code == "4") beginAvailabilityVerification();
        }
        if (code == "1") showActions(false, true, false, true, true);
        else if (code == "4") showActions(false, false, true, true, false);
        else if (code == "7") showActions(false, false, true, false, false);
        else {
            showActions(false, false, false, false, false);
            if (serviceObservation_ == ServiceObservation::Transitional
                && pollClock_.elapsed() - serviceTransitionSince_ < 30000)
                QTimer::singleShot(1000, this, &MainWindow::refreshServiceStatus);
        }
    };
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, finished);
    connect(process, &QProcess::errorOccurred, this, [finished](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finished(-1, QProcess::CrashExit);
    });
    QTimer::singleShot(5000, process, [process] { if (process->state() != QProcess::NotRunning) { process->setProperty("probeTimedOut", true); process->kill(); } });
    if (probeTestMode_.isEmpty()) process->start(coreExecutablePath(), {"service", "status"});
    else process->start(QCoreApplication::applicationFilePath(), {"--repair-probe-fixture", probeTestMode_});
#endif
}

void MainWindow::recoverNetwork() {
#ifdef Q_OS_WIN
    if (emergencyRecovery_) {
        emergencyRecovery_->raise();
        emergencyRecovery_->activateWindow();
        return;
    }
    class RecoveryDialog final : public QDialog {
    public:
        using QDialog::QDialog;
        std::function<void()> reflow;
    protected:
        void resizeEvent(QResizeEvent *event) override {
            QDialog::resizeEvent(event);
            if (reflow) reflow();
        }
    };

    auto *dialog = new RecoveryDialog(coreManagement_);
    emergencyRecovery_ = dialog;
    new WindowPlacement::KeepFrameOnScreen(dialog, coreManagement_);
    dialog->setObjectName("emergencyRecovery");
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(tr("Emergency network recovery"));
    const auto available = coreManagement_->screen()->availableGeometry().size();
    dialog->setMaximumHeight(qMax(180, available.height() - 64));
    auto *layout = new QVBoxLayout(dialog);
    layout->setContentsMargins(24, 20, 24, 16);
    layout->setSpacing(16);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFocusPolicy(Qt::NoFocus);
    auto *body = new QWidget;
    auto *bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(16);
    scroll->setWidget(body);
    // Let the themed dialog show through the scroll area and its contents.
    scroll->setAutoFillBackground(false);
    scroll->viewport()->setAutoFillBackground(false);
    body->setAutoFillBackground(false);
    layout->addWidget(scroll, 1);
    const auto label = [](const QString &text = {}) {
        auto *row = new QLabel(text);
        row->setTextFormat(Qt::PlainText);
        row->setWordWrap(true);
        row->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        return row;
    };
    auto *hero = new QVBoxLayout;
    hero->setSpacing(5);
    auto *title = label();
    title->setObjectName("emergencyRecoveryTitle");
    title->setStyleSheet("font-size: 17px; font-weight: 700");
    auto *summary = label();
    summary->setObjectName("emergencyRecoverySummary");
    hero->addWidget(title);
    hero->addWidget(summary);
    bodyLayout->addLayout(hero);

    const auto grid = [] {
        auto *rows = new QGridLayout;
        rows->setHorizontalSpacing(12);
        rows->setVerticalSpacing(5);
        rows->setColumnStretch(1, 1);
        return rows;
    };
    const auto fact = [label](QGridLayout *rows, int row, const QString &caption, const char *name) {
        auto *value = label();
        value->setObjectName(QString::fromLatin1(name));
        rows->addWidget(label(caption), row, 0);
        rows->addWidget(value, row, 1);
        return value;
    };
    auto *facts = grid();
    auto *vpn = fact(facts, 0, tr("VPN"), "emergencyVpn");
    auto *dns = fact(facts, 1, tr("DNS"), "emergencyDns");
    auto *protection = fact(facts, 2, tr("Protection"), "emergencyProtection");
    bodyLayout->addLayout(facts);

    auto *detailsSection = new QVBoxLayout;
    detailsSection->setSpacing(6);
    auto *detailsToggle = new QToolButton;
    detailsToggle->setObjectName("emergencyDetailsToggle");
    detailsToggle->setText(tr("Technical details"));
    detailsToggle->setToolButtonStyle(Qt::ToolButtonTextOnly);
    detailsToggle->setStyleSheet(themedStyle(
        "QToolButton { background: transparent; border: 1px solid transparent; border-radius: 4px; padding: 3px 6px; }"
        "QToolButton:hover { background: #edf5ff; }"
        "QToolButton:focus { border-color: #1677ff; }"));
    detailsToggle->setCheckable(true);
    detailsToggle->setFocusPolicy(Qt::StrongFocus);
    detailsSection->addWidget(detailsToggle, 0, Qt::AlignLeft);
    auto *details = new QWidget;
    details->setObjectName("emergencyRecoveryDetails");
    auto *technical = grid();
    technical->setContentsMargins(0, 0, 0, 0);
    details->setLayout(technical);
    auto *serviceValue = fact(technical, 0, tr("Windows service (SCM)"), "emergencyService");
    auto *localDnsValue = fact(technical, 1, tr("Local tunnel DNS rule"), "emergencyLocalDns");
    auto *routes4Value = fact(technical, 2, tr("Possible IPv4 route matches"), "emergencyRoutes4");
    auto *routes6Value = fact(technical, 3, tr("Possible IPv6 route matches"), "emergencyRoutes6");
    auto *filtersValue = fact(technical, 4, tr("Bimeron filters"), "emergencyFilters");
    detailsSection->addWidget(details);
    auto *routeDetails = new QPlainTextEdit;
    routeDetails->setObjectName("emergencyRouteDetails");
    routeDetails->setAccessibleName(tr("Matching route entries"));
    routeDetails->setReadOnly(true);
    routeDetails->setFixedHeight(routeDetails->fontMetrics().lineSpacing() * 4 + 12);
    routeDetails->setTabChangesFocus(true);
    detailsSection->addWidget(routeDetails);
    routeDetails->hide();
    details->hide();
    bodyLayout->addLayout(detailsSection);
    bodyLayout->addStretch();

    auto *footer = new QBoxLayout(QBoxLayout::LeftToRight);
    auto *again = new QPushButton(tr("Check", "emergency-action"));
    auto *serviceDiagnostics = new QPushButton(tr("Bimeron service"));
    serviceDiagnostics->hide();
    auto *startService = new QPushButton(tr("Start service"));
    startService->setObjectName("connectButton");
    startService->setProperty("mode", "connect");
    startService->hide();
    auto *retry = new QPushButton(tr("Retry connection"));
    retry->setObjectName("connectButton");
    retry->setProperty("mode", "connect");
    auto *resetTun = new QPushButton(tr("Reset TUN adapter"));
    resetTun->setObjectName("emergencyWintunReset");
    resetTun->hide();
    auto *close = new QPushButton(tr("Close"));
    auto *left = new QBoxLayout(QBoxLayout::LeftToRight);
    left->addWidget(again);
    left->addWidget(serviceDiagnostics);
    left->addWidget(startService);
    left->addWidget(retry);
    left->addWidget(resetTun);
    left->addStretch();
    footer->addLayout(left);
    footer->addStretch();
    footer->addWidget(close, 0, Qt::AlignRight);
    layout->addLayout(footer);
    connect(close, &QPushButton::clicked, dialog, &QDialog::reject);
    for (const auto &key : {QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter)}) {
        auto *shortcut = new QShortcut(key, detailsToggle);
        shortcut->setContext(Qt::WidgetShortcut);
        connect(shortcut, &QShortcut::activated, detailsToggle, &QToolButton::click);
    }

    const QHash<QString, QString> states{
        {"disconnected", tr("Disconnected")}, {"connecting", tr("Connecting")},
        {"connected", tr("Connected")}, {"reconnecting", tr("Reconnecting")},
        {"stopping", tr("Disconnecting")}, {"failed", tr("Connection failed")}};
    const QHash<QString, QString> dnsStates{
        {"tunnel", tr("Windows directs DNS queries to 198.18.0.2")},
        {"other", tr("Windows DNS policy does not point to the tunnel")},
        {"ambiguous", tr("Windows DNS policy is ambiguous")}};
    const auto unknown = tr("Unknown");
    const auto pending = QStringLiteral("—");
    const auto checkingTitle = tr("Checking network settings");
    const auto retryingTitle = tr("Connecting VPN");
    const auto waitingText = tr("Waiting for Bimeron Core to respond.");
    const auto timeoutTitle = tr("Network check timed out");
    const auto timeoutText = tr("Bimeron Core did not finish the check in time.");
    const auto runningTimeoutText = tr("Open the Bimeron service window to check why Core is not responding.");
    const auto recoveryTitle = tr("Network recovery required");
    const auto serviceRepairText = tr("Service repair checks ownership and asks for consent before stopping or changing the service.");
    const auto retryFailedText = tr("Check the connection status before trying again.");
    const auto incompleteText = tr("The available checks do not establish whether internet access works.");
    const auto retryText = tr("You can retry the current VPN session.");
    const auto updateText = tr("Bimeron resumes protection through the existing update flow when the matching VPN profile is available.");
    const auto holding = tr("Protection is held by the current VPN session");
    const auto holdingText = tr("Check the current VPN session for available actions.");
    const auto filtersText = tr("Bimeron filters were found. This check cannot determine whether they block traffic.");
    const auto routesText = tr("A route matches the VPN layout. Bimeron could not confirm that it created the route.");
    const auto active = tr("VPN protection is active");
    const auto detected = tr("Bimeron filters detected");
    const auto noFilters = tr("No Bimeron filters detected");
    const auto startedTitle = tr("Bimeron Core is ready");
    const auto startCanceled = tr("Service start canceled");
    const auto startFailed = tr("Could not start Bimeron Core");
    const auto startTimedOut = tr("Bimeron Core did not respond after starting");
    const auto runningWaiting = tr("Bimeron Core is running. Waiting for its response.");
    const auto runningNoReply = tr("Bimeron Core is running but did not respond.");
    const auto stoppedTitle = tr("Bimeron Core is stopped");
    const auto stoppedText = tr("Start the installed service to check the network.");
    const auto startTroubleshooting = tr("Check the Windows service status and event log.");
    auto startResult = std::make_shared<QString>();
    auto startDetail = std::make_shared<QString>();
    auto verifyStartUntil = std::make_shared<qint64>(0);
    const QList<QPair<QLabel *, QStringList>> samples{
        {title, {checkingTitle, retryingTitle, timeoutTitle, startedTitle, startCanceled, startFailed, startTimedOut, runningWaiting, runningNoReply, stoppedTitle, tr("Network state is incomplete"),
                 tr("VPN lost its connection"), tr("Protection after an update is active"), recoveryTitle,
                 tr("A tunnel DNS rule was detected"), tr("Possible leftover VPN routes detected"), detected, holding,
                 tr("No leftover Bimeron settings detected"), tr("Could not determine network state"),
                 tr("Bimeron Core service is not responding"), tr("VPN reconnected"), tr("VPN reconnection failed")}},
        {summary, {serviceRepairText, startTroubleshooting, stoppedText, waitingText, timeoutText,
                   runningTimeoutText, retryFailedText, incompleteText, retryText, updateText, holdingText, filtersText, routesText}},
        {vpn, QStringList{unknown, pending} + states.values()},
        {dns, QStringList{unknown, pending} + dnsStates.values()},
        {protection, {unknown, pending, holding, active, detected, noFilters}},
        {serviceValue, {unknown, pending, tr("Running"), tr("Stopped")}},
        {localDnsValue, {unknown, pending, tr("Present"), tr("Absent")}},
        {filtersValue, {unknown, pending, tr("Present"), tr("Absent")}},
        {routes4Value, {unknown, pending, QStringLiteral("2147483647")}},
        {routes6Value, {unknown, pending, QStringLiteral("2147483647")}}};
    dialog->reflow = [=] {
        const int width = dialog->width() - layout->contentsMargins().left() - layout->contentsMargins().right();
        const int textWidth = width - scroll->style()->pixelMetric(QStyle::PM_ScrollBarExtent);
        const int factCaption = qMin(120, textWidth / 3);
        const int technicalCaption = textWidth / 2;
        facts->setColumnMinimumWidth(0, factCaption);
        technical->setColumnMinimumWidth(0, technicalCaption);
        for (auto *rows : {facts, technical}) {
            const int captionWidth = rows == facts ? factCaption : technicalCaption;
            for (int row = 0; row < rows->rowCount(); ++row) {
                auto *caption = rows->itemAtPosition(row, 0)->widget();
                caption->setFixedWidth(captionWidth);
            }
        }
        for (const auto &[field, texts] : samples) {
            const int fieldWidth = field == title || field == summary ? textWidth
                : field->parentWidget() == details ? textWidth - technicalCaption - 12 : textWidth - factCaption - 12;
            QLabel sample;
            sample.setFont(field->font());
            sample.setTextFormat(Qt::PlainText);
            sample.setWordWrap(true);
            int height = 0;
            for (const auto &text : texts) {
                sample.setText(text);
                height = qMax(height, sample.heightForWidth(fieldWidth));
            }
            field->setFixedHeight(height);
        }
        int leftWidth = again->sizeHint().width();
        for (auto *action : {serviceDiagnostics, startService, retry, resetTun})
            if (!action->isHidden()) leftWidth += left->spacing() + action->sizeHint().width();
        left->setDirection(width < leftWidth ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        const bool wrap = width < leftWidth + close->sizeHint().width() + 2 * footer->spacing();
        footer->setDirection(wrap ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    };
    const auto preferredHeight = [=] {
        bodyLayout->invalidate();
        layout->invalidate();
        return qMin(dialog->maximumHeight(), bodyLayout->sizeHint().height() + footer->sizeHint().height()
                    + layout->contentsMargins().top() + layout->contentsMargins().bottom() + layout->spacing());
    };
    connect(detailsToggle, &QToolButton::toggled, dialog, [=, addedHeight = 0](bool expanded) mutable {
        const int height = dialog->height();
        const int collapsedHeight = expanded ? preferredHeight() : 0;
        details->setVisible(expanded);
        routeDetails->setVisible(expanded);
        if (expanded) {
            dialog->resize(dialog->width(), height + preferredHeight() - collapsedHeight);
            addedHeight = dialog->height() - height;
        } else {
            dialog->resize(dialog->width(), height - addedHeight);
        }
    });
    dialog->resize(qMin(560, available.width() - 32), 320);
    dialog->reflow();
    dialog->resize(dialog->width(), preferredHeight());

    // Keep these reads out of the normal poll handler, which can start a VPN session.
    auto *reader = new CoreClient(dialog);
#ifdef BIMERON_CONTROL_FIXTURE_ENDPOINTS
    const auto endpoint = qEnvironmentVariable("BIMERON_TEST_EMERGENCY_ENDPOINT");
    if (!endpoint.isEmpty()) reader->setEndpoint(endpoint);
#endif
    struct Snapshot {
        QString instance;
        QJsonObject status;
        QJsonObject capabilities;
        QJsonObject observation;
        quint32 serviceState = 0;
        quint64 connectionGeneration = 0;
        bool retrying = false;
        bool retryAcknowledged = false;
    };
    auto snapshot = std::make_shared<Snapshot>();
    const auto canRetry = [this, snapshot] {
        const auto session = snapshot->status.value("Session").toObject();
        const auto reconnect = ReconnectPolicy::fromIpc(snapshot->status, snapshot->capabilities);
        const auto view = ReconnectPolicy::present(snapshot->status.value("State").toString(), reconnect, {}, false,
                                                   QDateTime::currentMSecsSinceEpoch());
        return !development_->local() && helloReady_ && !statusNeeded_ && !controlBlocked()
            && !coreUpdatePrompting_ && operation_.isEmpty() && !retryNowRequested_
            && !stopRequested_ && snapshot->connectionGeneration == connectionGeneration_
            && reconnectView_.retryNow && !activeProxyMode() && sessionActive_
            && !sessionId_.isEmpty() && session.value("id") == QJsonValue(sessionId_)
            && session.value("active") == QJsonValue(true) && snapshot->instance == instance_
            && view.retryNow;
    };
    const auto renderResetTun = [=, this] {
        const bool current = again->isEnabled() && snapshot->connectionGeneration == connectionGeneration_
            && snapshot->instance == instance_ && !snapshot->status.isEmpty()
            && snapshot->capabilities.value("wintun_adapter_reset") == QJsonValue(1);
        const bool available = current && wintunResetFresh();
        resetTun->setVisible(available || wintunResetPending_ || wintunResetConfirming_);
        resetTun->setEnabled(available && !wintunResetPending_ && !wintunResetConfirming_);
        resetTun->setToolTip(wintunResetStatus_->toolTip());
        dialog->reflow();
    };
    const auto recoveryRequired = [snapshot] {
        return ReconnectPolicy::fromIpc(snapshot->status, snapshot->capabilities).recoveryRequired;
    };
    const auto startAllowed = [this, snapshot, reader, recoveryRequired] {
        return snapshot->serviceState == SERVICE_STOPPED && !manualServiceStartPending_ && !reader->busy() && !controlBlocked()
            && !coreUpdatePrompting_ && !repairCommandPending_ && operation_.isEmpty()
            && startReadyPath_.isEmpty() && !stopRequested_ && !recoveryRequired() && canStartStoppedService();
    };
    const auto render = [=, this](const QString &failure, bool checking) {
        const auto undetermined = checking ? pending : unknown;
        const auto state = snapshot->status.value("State").toString();
        const auto killSwitch = snapshot->status.value("KillSwitch").toString();
        const auto observation = snapshot->observation;
        const auto effectiveDns = observation.value("effective_dns").toString();
        const auto localDns = observation.value("local_dns_rule").toString();
        const auto filters = observation.value("protection_filters").toString();
        const auto count = [&observation](const QString &key) {
            const auto value = observation.value(key);
            return value.toInt(-1);
        };
        const int routes4 = count("routes4");
        const int routes6 = count("routes6");
        const auto presence = [&undetermined, this](const QString &value) {
            if (value == "present") return tr("Present");
            if (value == "absent") return tr("Absent");
            return undetermined;
        };
        const auto session = snapshot->status.value("Session").toObject();
        const bool sessionHolding = killSwitch == "holding" && session.value("active") == QJsonValue(true)
            && !session.value("id").toString().isEmpty();
        auto protectionStatus = undetermined;
        if (sessionHolding) protectionStatus = holding;
        else if (killSwitch == "active") protectionStatus = active;
        else if (filters == "present" || killSwitch == "residual") protectionStatus = detected;
        else if (filters == "absent") protectionStatus = noFilters;

        const bool needsRecovery = recoveryRequired();
        const bool retryAvailable = !checking && failure.isEmpty() && !needsRecovery && canRetry();
        const bool updateHeld = !CoreUpdateResume::guard(snapshot->status, snapshot->capabilities, snapshot->instance).isEmpty();
        auto heading = tr("Network state is incomplete");
        auto effect = incompleteText;
        if (checking) {
            heading = snapshot->retrying ? retryingTitle : checkingTitle;
            effect = waitingText;
        } else if (!failure.isEmpty()) {
            heading = failure;
            if (failure == timeoutTitle) effect = timeoutText;
        } else if (updateHeld) {
            heading = tr("Protection after an update is active");
            effect = updateText;
        } else if (needsRecovery) {
            heading = recoveryTitle;
            effect = serviceRepairText;
        } else if (retryAvailable) {
            heading = tr("VPN lost its connection");
            effect = retryText;
        } else if (sessionHolding) {
            heading = holding;
            effect = holdingText;
        } else if (effectiveDns == "tunnel") heading = tr("A tunnel DNS rule was detected");
        else if (routes4 > 0 || routes6 > 0) {
            heading = tr("Possible leftover VPN routes detected");
            effect = routesText;
        } else if (killSwitch == "residual" || filters == "present") {
            heading = detected;
            effect = filtersText;
        } else if (localDns == "present") heading = tr("A tunnel DNS rule was detected");
        else if (effectiveDns == "other" && localDns == "absent" && routes4 == 0 && routes6 == 0
                 && filters == "absent" && state == "disconnected") heading = tr("No leftover Bimeron settings detected");
        const bool startAvailable = !checking && startAllowed();
        const bool serviceTimeout = !checking && failure == timeoutTitle
            && snapshot->serviceState == SERVICE_RUNNING;
        if (serviceTimeout) effect = runningTimeoutText;
        const bool blockedStart = !checking && snapshot->serviceState == SERVICE_STOPPED
            && !startAvailable && !manualServiceStartPending_;
        serviceDiagnostics->setVisible(!checking && !updateHeld && (serviceTimeout || blockedStart || needsRecovery));
        if (!checking && !needsRecovery && !startResult->isEmpty() && (*startResult != startedTitle || failure.isEmpty())) {
            heading = *startResult;
            if (heading == startFailed || heading == startTimedOut) effect = startTroubleshooting;
        } else if (!checking && !needsRecovery && snapshot->serviceState == SERVICE_STOPPED) {
            heading = stoppedTitle;
            effect = startAvailable ? stoppedText : serviceRepairText;
        }
        startService->setVisible(startAvailable || manualServiceStartPending_);
        startService->setEnabled(startAvailable);
        title->setText(heading);
        summary->setText(effect);
        summary->setToolTip(*startDetail);
        vpn->setText(checking ? pending : states.value(state, unknown));
        dns->setText(checking ? pending : dnsStates.value(effectiveDns, unknown));
        protection->setText(checking ? pending : protectionStatus);
        const auto routeText = [&](int routes) { return checking || routes < 0 ? undetermined : QString::number(routes); };
        serviceValue->setText(checking ? pending : snapshot->serviceState == 4 ? tr("Running")
            : snapshot->serviceState == 1 ? tr("Stopped") : unknown);
        localDnsValue->setText(checking ? pending : presence(localDns));
        routes4Value->setText(routeText(routes4));
        routes6Value->setText(routeText(routes6));
        filtersValue->setText(checking ? pending : presence(filters));
        if (checking) {
            routeDetails->setPlainText(pending);
        } else {
            QStringList lines;
            const bool supported = snapshot->capabilities.value("windows_network_route_details_contract").toInt() == 1;
            for (const bool ipv6 : {false, true}) {
                lines << (ipv6 ? tr("IPv6 route entries") : tr("IPv4 route entries"));
                const auto matches = supported ? observation.value(ipv6 ? "route_matches6" : "route_matches4").toObject()
                                               : QJsonObject{};
                if (!matches.value("entries").isArray() || !matches.value("complete").isBool()) {
                    lines << unknown;
                    continue;
                }
                const auto entries = matches.value("entries").toArray();
                bool complete = matches.value("complete").toBool() && entries.size() <= 32;
                const auto family = ipv6 ? QAbstractSocket::IPv6Protocol : QAbstractSocket::IPv4Protocol;
                for (qsizetype i = 0; i < qMin<qsizetype>(32, entries.size()); ++i) {
                    const auto entry = entries.at(i).toObject();
                    const auto prefix = QHostAddress::parseSubnet(entry.value("prefix").toString());
                    const QHostAddress nextHop(entry.value("next_hop").toString());
                    const auto index = entry.value("interface_index").toInteger();
                    if (prefix.first.protocol() != family || nextHop.protocol() != family || index <= 0 || index > UINT32_MAX) {
                        complete = false;
                        continue;
                    }
                    lines << tr("%1/%2 · Interface %3 · Next hop %4")
                        .arg(prefix.first.toString()).arg(prefix.second).arg(index).arg(nextHop.toString());
                }
                if (!complete) lines << tr("Some matching routes are unavailable.");
                else if (entries.isEmpty()) lines << tr("No matching routes");
            }
            routeDetails->setPlainText(lines.join(u'\n'));
        }
        again->setEnabled(!checking);
        retry->setVisible(retryAvailable);
        renderResetTun();
    };
    const auto invalid = tr("Could not determine network state");
    auto *retryDeadline = new QTimer(dialog);
    retryDeadline->setSingleShot(true);
    const auto read = [=, this] {
        retryDeadline->stop();
        *snapshot = {};
        ControlServerIdentity::PipeObservation service;
        ControlServerIdentity::queryService(&service);
        snapshot->serviceState = service.serviceState;
#ifdef BIMERON_CONTROL_FIXTURE_ENDPOINTS
        if (!qEnvironmentVariableIsEmpty("BIMERON_TEST_EMERGENCY_ENDPOINT"))
            snapshot->serviceState = property("emergencyFixtureStopped").toBool() ? SERVICE_STOPPED : SERVICE_RUNNING;
#endif
        snapshot->connectionGeneration = connectionGeneration_;
        render({}, true);
        reader->request("hello");
    };
    connect(resetTun, &QPushButton::clicked, dialog, [=, this] {
        renderResetTun();
        if (resetTun->isEnabled()) requestWintunReset(dialog);
    });
    connect(this, &MainWindow::wintunResetChanged, dialog,
        [=, this, pending = wintunResetPending_]() mutable {
            const bool finished = std::exchange(pending, wintunResetPending_) && !wintunResetPending_;
            renderResetTun();
            if (finished && !reader->busy() && !snapshot->retrying) read();
        });
    const auto finishStart = [=, this](const QString &result) {
        *verifyStartUntil = 0;
        *startResult = result;
    };
    connect(reader, &CoreClient::failed, dialog, [=, this](const QString &command, CoreClient::Failure reason, const QString &) {
        if (*verifyStartUntil) {
            if (pollClock_.elapsed() < *verifyStartUntil && !development_->local()) {
                QTimer::singleShot(350, dialog, read);
                return;
            }
            finishStart(startTimedOut);
        }
        const bool noResponse = reason == CoreClient::Failure::Transport || reason == CoreClient::Failure::Timeout
            || reason == CoreClient::Failure::ServiceNotRunning;
        render(reason == CoreClient::Failure::Timeout ? timeoutTitle : command == "observe_windows_network" ? QString{}
            : noResponse ? tr("Bimeron Core service is not responding") : invalid, false);
    });
    connect(reader, &CoreClient::replied, dialog, [=, this](const QString &command, const QJsonObject &reply) {
        const auto instance = reply.value("instance").toString();
        if ((!*verifyStartUntil && snapshot->connectionGeneration != connectionGeneration_) || development_->local()
            || instance.isEmpty() || (command != "hello" && instance != snapshot->instance)) {
            snapshot->instance.clear();
            snapshot->status = {};
            snapshot->observation = {};
            if (*verifyStartUntil) finishStart(startFailed);
            render(invalid, false);
            return;
        }
        if (command == "hello" || command == "status") {
            if (command == "hello" && reply.value("error").toString().isEmpty()) {
                snapshot->instance = instance;
                snapshot->capabilities = reply.value("capabilities").toObject();
                reader->request("status");
                return;
            }
            const auto status = reply.value("status").toObject();
            if (!reply.value("error").toString().isEmpty() ||
                !QStringList{"disconnected", "connecting", "connected", "reconnecting", "stopping", "failed"}
                     .contains(status.value("State").toString())) {
                if (*verifyStartUntil) finishStart(startFailed);
                render(invalid, false);
                return;
            }
            snapshot->status = status;
            if (*verifyStartUntil || !startResult->isEmpty()) {
                startDetail->clear();
                const bool ready = snapshot->serviceState == SERVICE_RUNNING && !recoveryRequired()
                    && serviceReadyState(status);
                finishStart(ready ? startedTitle : QString{});
            }
            if (snapshot->capabilities.value("windows_network_observation_contract") == QJsonValue(1)) {
                reader->request("observe_windows_network", {{"instance", instance}});
                return;
            }
        } else if (reply.value("error") == QJsonValue("stale_instance")) {
            snapshot->instance.clear();
            snapshot->status = {};
            render(invalid, false);
            return;
        } else if (reply.value("error").toString().isEmpty()) {
            snapshot->observation = reply.value("windows_network_observation").toObject();
        }
        render({}, false);
    });
    connect(&core_, &CoreClient::replied, dialog, [=, this](const QString &command, const QJsonObject &reply) {
        if (*verifyStartUntil) return;
        if (command == "status" && !startResult->isEmpty() && *startResult != startedTitle
            && helloReady_ && !statusNeeded_ && reply.value("error").toString().isEmpty()
            && !reader->busy()) {
            read();
            return;
        }
        if (snapshot->instance.isEmpty()) return;
        const auto session = reply.value("status").toObject().value("Session").toObject();
        const auto latest = reply.value("status").toObject();
        if (latest.isEmpty() && reply.value("instance") == QJsonValue(snapshot->instance)) return;
        if (reply.value("instance") != QJsonValue(snapshot->instance)
            || (!snapshot->status.isEmpty() && session.value("id") != snapshot->status.value("Session").toObject().value("id"))) {
            reader->cancel();
            snapshot->instance.clear();
            snapshot->status = {};
            snapshot->observation = {};
            snapshot->retrying = false;
            render(invalid, false);
        } else if (snapshot->retrying && (command == "status" || command == ReconnectPolicy::Ipc::reconnectNowCommand)) {
            snapshot->status = latest;
            const auto state = latest.value("State");
            const auto error = reply.value("error").toString();
            if (command == ReconnectPolicy::Ipc::reconnectNowCommand && error.isEmpty()) {
                snapshot->retryAcknowledged = true;
                return;
            }
            if (error.isEmpty() && (!snapshot->retryAcknowledged || (state != QJsonValue("connected")
                && state != QJsonValue("failed") && latest.value("ReconnectPhase") != QJsonValue("waiting")))) return;
            retryDeadline->stop();
            snapshot->retrying = false;
            const bool connected = error.isEmpty() && state == QJsonValue("connected") && session.value("active") == QJsonValue(true);
            render(connected ? tr("VPN reconnected") : tr("VPN reconnection failed"), false);
            if (!connected) {
                const auto reason = error.isEmpty() ? reconnectView_.detail : coreCodeText(errorCatalog(), error);
                summary->setText(retryFailedText);
                summary->setToolTip(reason);
            }
        }
    });
    connect(&core_, &CoreClient::failed, dialog, [=](const QString &, CoreClient::Failure, const QString &) {
        if (*verifyStartUntil || snapshot->instance.isEmpty()) return;
        reader->cancel();
        snapshot->instance.clear();
        snapshot->status = {};
        snapshot->observation = {};
        snapshot->retrying = false;
        render(invalid, false);
    });
    connect(dialog, &QDialog::finished, this, [=, this] {
        if (*verifyStartUntil) finishStart({});
    });
    connect(startService, &QPushButton::clicked, dialog, [=, this] {
        if (!startAllowed()) { read(); return; }
#ifdef BIMERON_CONTROL_FIXTURE_ENDPOINTS
        if (!qEnvironmentVariableIsEmpty("BIMERON_TEST_EMERGENCY_ENDPOINT") && !repairCommandTest_) {
            finishStart(startCanceled);
            render({}, false);
            return;
        }
#endif
        startService->setEnabled(false);
        requestServiceStart();
        auto *startObservation = new QTimer(dialog);
        startObservation->setInterval(250);
        const auto deadline = pollClock_.elapsed() + 45000;
        connect(startObservation, &QTimer::timeout, dialog, [=, this] {
            ControlServerIdentity::PipeObservation service;
            ControlServerIdentity::queryService(&service);
            const bool running = service.serviceState == SERVICE_RUNNING;
            if (manualServiceStartPending_) {
                if (running) title->setText(pollClock_.elapsed() >= deadline ? runningNoReply : runningWaiting);
                else if (pollClock_.elapsed() >= deadline) title->setText(startTimedOut);
                return;
            }
            startObservation->stop();
            startObservation->deleteLater();
            if (servicePermissionCanceled_) finishStart(startCanceled);
            else if (helloReady_ && !statusNeeded_) {
                *verifyStartUntil = pollClock_.elapsed() + 12000;
            } else {
                *startDetail = startupDiagnostic_.isEmpty() ? repairFailure_ : startupDiagnostic_;
                finishStart(running ? runningNoReply
                    : pollClock_.elapsed() >= deadline ? startTimedOut : startFailed);
            }
            read();
        });
        startObservation->start();
        render({}, true);
    });
    connect(dialog, &QDialog::finished, reader, [reader] { reader->cancel(); });
    connect(serviceDiagnostics, &QPushButton::clicked, dialog, [this, dialog] {
        dialog->reject();
        if (coreManagement_->isVisible()) {
            coreManagement_->raise();
            coreManagement_->activateWindow();
            retryCoreAvailability();
        } else {
            openCoreManagement();
        }
    });
    connect(again, &QPushButton::clicked, dialog, [=] {
        reader->cancel();
        startResult->clear();
        startDetail->clear();
        read();
    });
    connect(retryDeadline, &QTimer::timeout, dialog, [=] {
        if (snapshot->retrying) read();
    });
    connect(retry, &QPushButton::clicked, dialog, [=, this] {
        if (snapshot->retrying) return;
        if (!canRetry()) {
            read();
            return;
        }
        snapshot->retrying = true;
        snapshot->retryAcknowledged = false;
        snapshot->observation = {};
        render({}, true);
        retryReconnectNow();
        retryDeadline->start(30000);
    });
    read();
    dialog->open();
    QWidget::setTabOrder(detailsToggle, again);
    QWidget::setTabOrder(again, startService);
    QWidget::setTabOrder(startService, retry);
    QWidget::setTabOrder(retry, resetTun);
    QWidget::setTabOrder(resetTun, close);
#else
    if (QMessageBox::warning(this, tr("Emergency recovery"),
        tr("Recovery removes leftover routes, DNS settings, and the kill switch. Direct network access may be restored. Use this only after a cleanup failure. Continue?"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) { startAfterRecovery_ = false; return; }
    if (development_->interruptedRecovery()) development_->recoverInterruptedNetwork();
    else runServiceCommand({"recover"}, tr("Emergency network recovery"));
#endif
}

void MainWindow::applyStartupSetting(bool enabled) {
#ifdef Q_OS_WIN
    QSettings runKey("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run", QSettings::NativeFormat);
    if (enabled)
        runKey.setValue("Bimeron", QString("\"%1\"").arg(QDir::toNativeSeparators(QCoreApplication::applicationFilePath())));
    else
        runKey.remove("Bimeron");
#elif defined(Q_OS_LINUX)
    const QString path = QDir(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation))
        .filePath(QStringLiteral("autostart/bimeron.desktop"));
    bool success = false;
    if (enabled) {
        const QString executable = QCoreApplication::applicationFilePath()
            .replace(QStringLiteral("\\"), QStringLiteral("\\\\"))
            .replace(QStringLiteral("\""), QStringLiteral("\\\""));
        if (QDir().mkpath(QFileInfo(path).absolutePath())) {
            QSaveFile file(path);
            if (file.open(QIODevice::WriteOnly)) {
                const QByteArray entry = QStringLiteral("[Desktop Entry]\nType=Application\nName=Bimeron\nExec=\"%1\" --autostart\nIcon=bimeron\nTerminal=false\n")
                    .arg(executable).toUtf8();
                success = file.write(entry) == entry.size() && file.commit();
            }
        }
    } else {
        success = !QFileInfo::exists(path) || QFile::remove(path);
    }
    if (!success) {
        QMessageBox::warning(this, tr("Startup setting"), tr("Could not update the Linux autostart setting."));
        // The checkbox must reflect the file on disk after a failed change.
        if (auto *check = qobject_cast<QCheckBox *>(sender())) {
            const QSignalBlocker blocker(check);
            check->setChecked(QFileInfo::exists(path));
        }
    }
#else
    Q_UNUSED(enabled);
#endif
}

void MainWindow::hideEvent(QHideEvent *event) {
    cancelCoreManagementOpen();
    QMainWindow::hideEvent(event);
}

void MainWindow::closeEvent(QCloseEvent *event) {
    clearSSConf();
    cancelCoreManagementOpen();
    if (tray_ && tray_->isVisible() && !quitRequested_) {
        hide();
        event->ignore();
        return;
    }
    event->ignore();
    requestShutdown();
}

QWidget *MainWindow::developmentPage() {
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(18, 16, 18, 16);
    auto *title = new QLabel(tr("Development"));
    title->setStyleSheet("font-size: 17px; font-weight: 700");
    layout->addWidget(title);
    auto *hint = new QLabel(tr("The active core resets when you quit; closing to the tray keeps this session. The last local path is remembered."));
    hint->setWordWrap(true);
    layout->addWidget(hint);
    developmentBackend_ = new HiDpiComboBox;
    developmentBackend_->setObjectName("developmentBackend");
    developmentBackend_->addItems({tr("System service"), tr("Local core executable")});
    layout->addWidget(developmentBackend_);
    auto *pathRow = new QHBoxLayout;
    developmentPath_ = new QLineEdit;
    developmentPath_->setObjectName("developmentPath");
    developmentPath_->setPlaceholderText(tr("Absolute path to the core executable"));
    developmentPath_->setText(QSettings().value("developer/lastCorePath").toString());
    developmentPath_->setEnabled(false);
    const auto rememberPath = [this] {
        const QFileInfo file(developmentPath_->text().trimmed());
        if (file.isAbsolute() && file.isFile())
            QSettings().setValue("developer/lastCorePath", file.absoluteFilePath());
    };
    connect(developmentPath_, &QLineEdit::editingFinished, this, rememberPath);
    auto *browse = new QPushButton(tr("Browse"));
    browse->setEnabled(false);
    pathRow->addWidget(developmentPath_, 1);
    pathRow->addWidget(browse);
    layout->addLayout(pathRow);
    developmentModified_ = new QLabel;
    developmentModified_->setObjectName("developmentModified");
    layout->addWidget(developmentModified_);
    const auto updateModified = [this] {
        const QFileInfo file(developmentPath_->text().trimmed());
        const QDateTime modified = file.isFile() ? file.lastModified() : QDateTime{};
        developmentModified_->setText(tr("File modified: %1").arg(modified.isValid()
            ? QLocale().toString(modified.toLocalTime(), QLocale::ShortFormat) : tr("unavailable")));
        developmentModified_->setVisible(developmentBackend_->currentIndex() == 1 && !developmentPath_->text().trimmed().isEmpty());
    };
    connect(developmentPath_, &QLineEdit::textChanged, this, updateModified);
    connect(developmentBackend_, &QComboBox::currentIndexChanged, this, [this, browse, updateModified](int index) {
        developmentPath_->setEnabled(index == 1);
        browse->setEnabled(index == 1);
        updateModified();
    });
    updateModified();
    connect(browse, &QPushButton::clicked, this, [this, rememberPath] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Select core executable"), developmentPath_->text());
        if (!path.isEmpty()) {
            developmentPath_->setText(path);
            rememberPath();
        }
    });
    developmentApply_ = new QPushButton(tr("Apply"));
    layout->addWidget(developmentApply_);
    developmentStatus_ = new QLabel(tr("System service"));
    developmentStatus_->setWordWrap(true);
    developmentStatus_->setTextFormat(Qt::PlainText);
    layout->addWidget(developmentStatus_);
    developmentStopOrphan_ = new QPushButton(tr("Stop remaining local daemon"));
    developmentStopOrphan_->hide();
    layout->addWidget(developmentStopOrphan_);
    connect(developmentStopOrphan_, &QPushButton::clicked, this, [this] {
        if (QMessageBox::warning(this, tr("Stop remaining local daemon"),
                tr("Disconnect and shut down the remaining local Core?"),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
            development_->stopOrphan();
    });
    layout->addStretch();
    connect(developmentApply_, &QPushButton::clicked, this, [this] {
        if (nativeSession_ || nativeOwnerBlocked_ || development_->busy()) return;
#ifdef Q_OS_WIN
        reloadPendingRestore();
        if (!pendingRestoreId_.isEmpty()) return;
        if (development_->interruptedRecovery()) {
            development_->recoverInterrupted();
            return;
        }
#endif
        if (coreUpdateCommand_ || coreUpdateAwaitingResult_ || serviceCommandProcess_ || linuxServiceProcess_) {
            QMessageBox::information(this, tr("Development"), tr("Wait for the current service operation to finish"));
            return;
        }
        const QString path = developmentBackend_->currentIndex() == 1 ? developmentPath_->text().trimmed() : QString{};
        if (developmentBackend_->currentIndex() == 1 && path.isEmpty()) return;
        if (!development_->failed() && path == development_->path()) return;
        if (QMessageBox::warning(this, tr("Switch core"),
                activeProxyMode() ? tr("Switching cores disconnects the proxy. The selected local executable will run with administrator privileges. Continue?")
                                  : tr("Switching cores disconnects the VPN. The selected local executable will run with administrator privileges. Continue?"),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        if (nativeSession_ || nativeOwnerBlocked_ || coreUpdateCommand_ || coreUpdateAwaitingResult_
            || serviceCommandProcess_ || linuxServiceProcess_ || development_->busy()) return;
        development_->select(path);
    });
    return page;
}

void MainWindow::updateDevelopment() {
    if (developmentStatus_) {
        developmentStatus_->setText(development_->status()
            + (development_->local() ? "\n" + QDir::toNativeSeparators(development_->path()) : QString{}));
        developmentApply_->setEnabled(!development_->busy());
        developmentStopOrphan_->setVisible(development_->orphanAvailable());
        developmentStopOrphan_->setEnabled(!development_->busy());
    }
    if (nativeOwnerBlocked_) return;
    if (startupPreparationPending_) finishStartupPreparation(false);
    availabilityVerificationDeadline_ = 0;
    availabilityVerificationFailed_ = false;
    autoConnectAttempted_ = true;
    invalidateConnection();
    activeProfileId_.clear();
    coreVersionLabel_->setText(tr("Core: unknown"));
    const bool blocked = development_->busy() || development_->failed();
    validationExecutable_ = development_->local() ? development_->path() : coreExecutablePath();
    validationIdentity_ = {};
    core_.setEndpoint(development_->local() ? development_->endpoint() : QString{}, development_->processId());
    endpointPingClient_.setEndpoint(development_->local() ? development_->endpoint() : QString{}, development_->processId());
    state_ = "unknown";
    connectionLabel_->setText(blocked ? tr("Core unavailable") : tr("Connecting to core…"));
    updateConnectionButton();
    const bool system = !blocked && !development_->local();
    for (auto *button : {serviceInstallButton_, serviceStartButton_, serviceStopButton_, serviceUpdateButton_, serviceUninstallButton_, serviceRecoveryButton_})
        button->setEnabled(system);
    serviceAutomaticCheck_->setEnabled(system);
    if (development_->interruptedRecovery()) updateCoreAvailability();
    if (!system) {
        serviceStatusLabel_->setText(tr("System service controls are suspended"));
        serviceUpdateButton_->hide();
        coreUpdateLabel_->hide();
        betaUpdatesCheck_->hide();
    }
    if (!blocked) {
        cleanupBlocked_ = false;
        retryAt_ = 0;
        requestHello();
        probeValidationCli();
        if (system) refreshServiceStatus();
    }
}

void MainWindow::restartApplication(bool development) {
    if (nativeSession_ || nativeOwnerBlocked_) return;
    if (coreUpdateCommand_ || coreUpdateAwaitingResult_ || serviceCommandProcess_ || linuxServiceProcess_ || development_->busy()) {
        QTimer::singleShot(250, this, [this, development] { restartApplication(development); });
        return;
    }
    if (development_->needsCleanup()) {
        restartRequested_ = true;
        developmentExit_ = true;
        development_->select({});
        return;
    }
    QStringList arguments{"--restart"};
    if (development) arguments << "--development";
    if (QCoreApplication::arguments().contains("--visual-check")) arguments << "--visual-check";
    bool started = false;
#ifdef Q_OS_WIN
    if (!property("developmentRestartWithoutElevation").toBool()) {
        if (development) {
            const std::wstring executable = QDir::toNativeSeparators(QCoreApplication::applicationFilePath()).toStdWString();
            const std::wstring parameters = TrustedCore::windowsCommandLine(arguments).toStdWString();
            const std::wstring directory = QDir::toNativeSeparators(QCoreApplication::applicationDirPath()).toStdWString();
            SHELLEXECUTEINFOW info{};
            info.cbSize = sizeof(info);
            info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
            info.hwnd = elevationOwnerWindow();
            info.lpVerb = L"runas";
            info.lpFile = executable.c_str();
            info.lpParameters = parameters.c_str();
            info.lpDirectory = directory.c_str();
            info.nShow = SW_SHOWNORMAL;
            if (ShellExecuteExW(&info) && info.hProcess) {
                const QString sid = processUserSid(info.hProcess);
                started = !sid.isEmpty() && sid == processUserSid(GetCurrentProcess());
                if (!started) TerminateProcess(info.hProcess, 1);
                CloseHandle(info.hProcess);
            }
        } else if (developerMode_) {
            started = startUnelevated(arguments);
        } else {
            started = QProcess::startDetached(QCoreApplication::applicationFilePath(), arguments);
        }
    } else
#endif
        started = QProcess::startDetached(QCoreApplication::applicationFilePath(), arguments);
    if (started) QApplication::quit();
    else {
        developmentClicks_ = 0;
        restartRequested_ = false;
        QMessageBox::warning(this, tr("Restart"), tr("Could not restart Bimeron"));
    }
}

void MainWindow::endSSHOperation() {
    ++sshGeneration_;
    sshAttemptActive_ = false;
    sshSession_.clear();
    sshOperation_.clear();
    sshSeen_.clear();
    clearSSHAuthentication();
}

void MainWindow::beginSSHOperation(QJsonObject &request) {
    endSSHOperation();
    sshAttemptActive_ = true;
    if (capabilities_.value("sshOperation") != QJsonValue(1)) return;
    quint32 words[4];
    QRandomGenerator::system()->fillRange(words);
    sshOperation_ = QString::fromLatin1(QByteArray(reinterpret_cast<const char *>(words), sizeof(words)).toHex());
    request.insert("ssh_operation", sshOperation_);
}

void MainWindow::clearSSHAuthentication() {
    sshReplyReady_ = false;
    sshAnswers_ = {};
    sshChallenge_.clear();
    if (sshAuthExpiry_) sshAuthExpiry_->stop();
    if (auto dialog = std::exchange(sshDialog_, nullptr)) { dialog->reject(); dialog->deleteLater(); }
}

void MainWindow::handleSSHAuthentication(const QJsonObject &auth) {
    if (sshOperation_.isEmpty()) return;
    if (auth.isEmpty()) { clearSSHAuthentication(); return; }
    if (state_ != "connecting" && state_ != "reconnecting") return;
    const QString id = auth.value("id").toString();
    if (id != sshChallenge_) clearSSHAuthentication();
    const QString kind = auth.value("kind").toString();
    const auto prompts = auth.value("prompts").toArray();
    const auto echo = auth.value("echo").toArray();
    if (id.isEmpty() || id.size() > 256 || !QStringList{"key_passphrase", "password", "keyboard_interactive"}.contains(kind)
        || prompts.isEmpty() || prompts.size() > 8 || prompts.size() != echo.size()) { clearSSHAuthentication(); return; }
    for (qsizetype i = 0; i < prompts.size(); ++i)
        if (!prompts[i].isString() || prompts[i].toString().toUtf8().size() > 256 || !echo[i].isBool()) { clearSSHAuthentication(); return; }
    if (id == sshChallenge_ || sshSeen_.contains(id)) return;
    clearSSHAuthentication();
    if (sshSeen_.size() >= 256) return; // Bound server-controlled state within one session.
    sshSeen_.insert(id);
    sshChallenge_ = id;
    auto *dialog = new QDialog(this);
    sshDialog_ = dialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(tr("SSH authentication"));
    auto *layout = new QVBoxLayout(dialog);
    auto *form = new QFormLayout;
    QList<QLineEdit *> inputs;
    for (qsizetype i = 0; i < prompts.size(); ++i) {
        auto *input = new QLineEdit(dialog);
        input->setMaxLength(1024);
        input->setEchoMode(kind == "keyboard_interactive" && echo[i].toBool() ? QLineEdit::Normal : QLineEdit::Password);
        const QString prompt = prompts[i].toString();
        auto *label = new QPlainTextEdit(dialog);
        label->setReadOnly(true);
        label->setPlainText(prompt);
        label->setWordWrapMode(QTextOption::WrapAnywhere);
        label->setFrameShape(QFrame::NoFrame);
        label->setFixedWidth(300);
        label->setFixedHeight(label->fontMetrics().boundingRect(QRect(0, 0, 280, 4096),
            Qt::TextWrapAnywhere, prompt).height() + 16);
        input->setAccessibleName(prompt);
        form->addRow(label, input);
        inputs.append(input);
    }
    if (prompts.size() > 3) {
        auto *body = new QWidget(dialog);
        body->setLayout(form);
        auto *scroll = new QScrollArea(dialog);
        scroll->setWidgetResizable(true);
        scroll->setWidget(body);
        scroll->setMinimumHeight(240);
        scroll->setMaximumHeight(400);
        layout->addWidget(scroll);
    } else {
        layout->addLayout(form);
    }
    auto *answerError = new QLabel(tr("SSH answers exceed the allowed size."), dialog);
    answerError->setObjectName("sshAnswerError");
    answerError->setTextFormat(Qt::PlainText);
    answerError->setWordWrap(true);
    answerError->hide();
    layout->addWidget(answerError);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, dialog, [this, dialog, inputs, id, answerError, generation = sshGeneration_] {
        if (generation != sshGeneration_ || sshDialog_ != dialog || sshChallenge_ != id || stopRequested_
            || (state_ != "connecting" && state_ != "reconnecting")) return;
        QJsonArray answers;
        for (auto *input : inputs) {
            if (input->text().toUtf8().size() > 1024) { answerError->show(); return; }
            answers.append(input->text());
        }
        const QJsonObject request{{"version", 1}, {"id", QString(32, 'x')}, {"command", "auth_reply"},
            {"ssh_operation", sshOperation_}, {"challenge_id", id}, {"answers", answers}};
        if (QJsonDocument(request).toJson(QJsonDocument::Compact).size() + 1 > 16 * 1024) { answerError->show(); return; }
        sshAnswers_ = answers;
        sshReplyReady_ = true;
        for (auto *input : inputs) input->clear();
        sshDialog_ = nullptr;
        dialog->accept();
    });
    connect(dialog, &QDialog::rejected, this, [this, dialog, inputs] {
        for (auto *input : inputs) input->clear();
        if (sshDialog_ == dialog) {
            sshDialog_ = nullptr;
            endSSHOperation();
        }
    });
    if (!sshAuthExpiry_) {
        sshAuthExpiry_ = new QTimer(this);
        sshAuthExpiry_->setSingleShot(true);
        connect(sshAuthExpiry_, &QTimer::timeout, this, &MainWindow::clearSSHAuthentication);
    }
    sshAuthExpiry_->start(120000);
    dialog->show();
}
