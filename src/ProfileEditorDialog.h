#pragma once

#include <QTextEdit>

#include <QDialog>
#include <QJsonObject>
#include <QJsonArray>
#include <QMap>
#include <functional>
#include <optional>

#include "CoreProblems.h"
#include "LocalSocksAuthForm.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTextDocument;
class QSpinBox;
class QTableWidget;
class QTabWidget;
class QTimer;
class WireGuardForm;

class ProfileNameEdit final : public QTextEdit {
    Q_OBJECT
public:
    explicit ProfileNameEdit(QWidget *parent = nullptr);
    QString text() const;
    void setText(const QString &text);

protected:
    QMimeData *createMimeDataFromSelection() const override;
    void insertFromMimeData(const QMimeData *source) override;
    void keyPressEvent(QKeyEvent *event) override;
    void inputMethodEvent(QInputMethodEvent *event) override;

private:
    QString unicodeText(int start, int end) const;
    void renderFlags();
};

class ProfileEditorDialog final : public QDialog {
    Q_OBJECT
public:
    explicit ProfileEditorDialog(const QString &text, const QJsonObject &capabilities, QWidget *parent = nullptr,
                                 std::function<bool(const QString &, CoreFailure *)> validateRaw = {},
                                 const QString &coreExecutable = {}, const QString &profilePath = {}, bool create = false,
                                 const std::optional<QString> &wireGuardText = std::nullopt,
                                 LocalSocksAuthBinding *authBinding = nullptr, bool secureStart = false);
    static bool hasManualSocksAuth(const QString &text);
    ~ProfileEditorDialog() override;
    QString configText() const;
    // WireGuard/AmneziaWG pairs: the Bimeron profile plus the WG/AWG document
    // referenced by [AccessKey] File. wireGuardText returns the original text
    // when nothing changed; Core edits the document field by field.
    bool savedCredentialsOnly() const { return credentialsOnly_; }
    bool isWireGuard() const;
    QString wireGuardText() const;
    // Validates the Bimeron draft together with the WG/AWG draft.
    void setPairValidator(std::function<bool(const QString &, const QString &, CoreFailure *)> validator) { validatePair_ = std::move(validator); }
    QString savedConfigText() const;
    static void highlightJson(QTextDocument *document);
    // Developer sessions may convert the access source between a link and
    // fields when Core reports access_conversion.
    void setDeveloperMode(bool enabled);

protected:
    void reject() override;

private:
    friend class MainWindow;
    friend struct ConnectionManagementTest;
    static QDialog *nativeConfirmation(QWidget *parent, const QString &profile,
                                       const QString &server, const QString &action, bool reviewable, const QJsonObject &plan = {});
    QWidget *nativeProfileActions_ = nullptr;
    QWidget *nativeAuthentication_ = nullptr;
    QComboBox *nativeAuthMethod_ = nullptr, *nativeAuthSource_ = nullptr;
    bool nativeAuthPreview_ = false;
    std::function<void()> refreshNativeAuthentication_;
    struct Rule { QString target; QString action; bool enabled = true; QString matcher = "CIDR"; int index = -1; bool editable = true; QString error; };
    Rule tableRule(int row) const;
    QJsonObject document(const QJsonArray &operations, QString *error) const;
    QString probeInputError() const;
    QString documentText() const;
    QString routingError() const;
    QString matcherError(const QString &matcher) const;
    void refreshRouting();
    void manageDatabases();
    void inspectDataset(const QString &kind);
    void selectGroups(QLineEdit *target, QComboBox *type);
    QString coreExecutable_, profilePath_;
    QJsonObject capabilities_;
    QJsonArray documentRules_;
    QJsonObject documentFields_;
    bool populatingRules_ = false;
    bool bridgeReady_ = false;
    int localRule_ = -1;
    QLabel *routingStatus_ = nullptr;
    QMap<QString, QString> datasetPaths_, datasetErrors_, datasetIdentities_, datasetKeys_;
    // Kinds whose shared database is missing or failed its check. Rules of such kinds
    // may be saved, but the profile cannot connect while they are enabled.
    QMap<QString, bool> datasetUnavailable_;
    bool datasetChanged_ = false;
    QMap<QString, QStringList> datasetGroups_;
    QMap<QString, int> datasetGeneration_;
    mutable QString bridgeError_;
    mutable QString cachedVisual_, cachedDocument_;
    void loadText(const QString &text);
    QString draftConfigText() const;
    QString buildText() const;
    void addRule(const Rule &rule);
    void moveRule(int delta);
    void syncRaw();
    void assessRepresentation();
    bool applyRaw();
    void refreshParameters();
    QString parameterError() const;
    QStringList parameterFields() const;
    QMap<QString, QLineEdit *> parameters_;
    QComboBox *trojanNetwork_ = nullptr;
    QCheckBox *shadowTls_ = nullptr;
    QLineEdit *shadowName_ = nullptr;
    QLineEdit *shadowPassword_ = nullptr;
    QLabel *shadowGuidance_ = nullptr;
    QWidget *parameterPage_ = nullptr;

    bool native_ = false;
    QLineEdit *windowsProfile_ = nullptr;
    QLineEdit *nativeServerName_ = nullptr;
    QLabel *nativeMode_ = nullptr;
    QCheckBox *nativeKillSwitch_ = nullptr;
    QTabWidget *tabs_ = nullptr;
    ProfileNameEdit *name_ = nullptr;
    QString storedName_, displayedName_;
    void setProfileDisplayName(const QString &name);
    QComboBox *keySource_ = nullptr;
    QLineEdit *key_ = nullptr;
    QLineEdit *server_ = nullptr;
    QSpinBox *port_ = nullptr;
    QComboBox *method_ = nullptr;
    QLineEdit *password_ = nullptr;
    QLineEdit *username_ = nullptr;
    QComboBox *ssPlugin_ = nullptr;
    QLineEdit *ssPluginOpts_ = nullptr;
    QLineEdit *sshIdentity_ = nullptr;
    QLineEdit *sshKnownHosts_ = nullptr;
    QLineEdit *prefix_ = nullptr;
    QLineEdit *vlessId_ = nullptr;
    QComboBox *vlessNetwork_ = nullptr;
    QComboBox *vlessSecurity_ = nullptr;
    QComboBox *vlessFlow_ = nullptr;
    QLineEdit *vlessServerName_ = nullptr;
    QComboBox *vlessFingerprint_ = nullptr;
    QLineEdit *vlessPublicKey_ = nullptr;
    QLineEdit *vlessShortId_ = nullptr;
    QLineEdit *vlessSpiderX_ = nullptr;
    QLineEdit *vlessAlpn_ = nullptr;
    QLineEdit *vlessPath_ = nullptr;
    QLineEdit *vlessHost_ = nullptr;
    QSpinBox *vlessEarlyData_ = nullptr;
    QLineEdit *vlessServiceName_ = nullptr;
    QLineEdit *vlessAuthority_ = nullptr;
    QCheckBox *vlessMultiMode_ = nullptr;
    QComboBox *vlessXhttpMode_ = nullptr;
    QComboBox *mode_ = nullptr;
    QLineEdit *listen_ = nullptr;
    QLineEdit *interfaceName_ = nullptr;
    QSpinBox *mtu_ = nullptr;
    QLineEdit *dns_ = nullptr;
    QPushButton *configureDoh_ = nullptr;
    QCheckBox *probeAllowed_ = nullptr;
    QPlainTextEdit *probeUrls_ = nullptr;
    bool probeSupported_ = false;
    QString dohEndpoints_, dohBootstrap_;
    void editDoh();
    void refreshDohSummary();
    QComboBox *ipv6_ = nullptr;
    QCheckBox *killSwitch_ = nullptr;
#ifdef Q_OS_WIN
    QLabel *forwardingNotice_ = nullptr;
#endif
    QCheckBox *ignoreLocalNetwork_ = nullptr;
    QComboBox *defaultRoute_ = nullptr;
    QTableWidget *rules_ = nullptr;
    QPlainTextEdit *raw_ = nullptr;
    bool credentialsOnly_ = false;
    bool creating_ = false;
    bool freshDraft_ = false;
    bool rawDirty_ = false;
    bool hasUnknownSettings_ = false;
    bool rawOnly_ = false;
    bool vlessMultiModeConfigured_ = false;
    bool keyRevealed_ = false;
    bool developerMode_ = false;
    QWidget *accessConversion_ = nullptr;
    void convertAccess(bool toFields);
    void ensureSourceItem(const QString &source);
    QString originalText_;
    QString loadedText_;
    QString visualBaseline_;
    std::function<void()> refreshControls_;
    std::function<bool(const QString &, CoreFailure *)> validateRaw_;
    // Problem presentation: maps Core locations to editor fields.
    QWidget *problemWidget(const CoreProblem &problem) const;
    QString problemLabel(QWidget *widget) const;
    void showProblems(const CoreFailure &failure);
    void focusProblem(const CoreProblem &problem);
    void markProblemField(QWidget *widget);
    void clearProblemMarks();

    // WireGuard/AmneziaWG state. wgLoaded_ is the document the form shows;
    // field edits become Core set_field operations against it.
    // wireGuardOverride validates the profile against that WG/AWG text instead of the field draft.
    bool validateDraft(const QString &text, CoreFailure *failure, const QString *wireGuardOverride = nullptr);
    void loadWireGuard(const QString &text, const QJsonObject &inspection);
    bool applyWireGuardRaw();
    void syncWireGuardRaw();
    void refreshWireGuard();
    void checkWireGuard();
    // Shows Core problems under their WireGuard fields; returns false when none maps to a field.
    bool showWireGuardFieldProblems(const QList<CoreProblem> &problems);
    bool wireGuard_ = false;
    bool wireGuardCreatable_ = false;
    bool wgReservedSupported_ = false;
    bool wgReservedReadOnly_ = false;
    QString wgOriginal_, wgLoaded_;
    QJsonObject wgInspection_;
    bool wgRawDirty_ = false, wgRawOnly_ = false;
    mutable QString wgBridgeError_, wgCacheKey_, wgCacheText_, wgCacheError_;
    mutable bool wgCacheRefused_ = false, wgCacheRefusedState_ = false;
    bool wgEdited_ = false;
    mutable QJsonObject wgCacheInspection_;
    mutable QList<CoreProblem> wgCacheProblems_;
    WireGuardForm *wgForm_ = nullptr;
    QWidget *wgPage_ = nullptr, *wgRawPage_ = nullptr, *allowedIpsGroup_ = nullptr;
    QLabel *wgServiceNotice_ = nullptr;
    QPlainTextEdit *wgRaw_ = nullptr;
    QComboBox *allowedIpsMode_ = nullptr;
    class AllowedIpsSummary *allowedIpsList_ = nullptr;
    QLabel *allowedIpsHint_ = nullptr, *allowedIpsNote_ = nullptr;
    QList<QWidget *> ruleControls_;
    QTimer *wgCheck_ = nullptr;
    int previousTab_ = 0;
    std::function<bool(const QString &, const QString &, CoreFailure *)> validatePair_;
};
