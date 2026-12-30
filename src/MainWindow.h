#pragma once

#include <QHash>
#ifdef Q_OS_WIN
#include "PinnedRepairImage.h"
#endif

#include "CoreClient.h"
#include "VpnDiagnostics.h"
#include "CoreProblems.h"
#include "ConnectionRepair.h"
#include "CoreUpdater.h"
#include "ProfileStore.h"
#include "DevelopmentCore.h"
#include "NativeIKEv2Actions.h"
#include "ReconnectPolicy.h"

#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QMainWindow>
#include <QMap>
#include <QPointer>
#include <QSet>
#include <QJsonArray>
#include <QDialog>
#include <functional>
#include <optional>

class QProgressBar;
class QTabWidget;
class QLabel;
class QAction;
class QButtonGroup;
class QCheckBox;
class QIcon;
class QMenu;
class QProcess;
class QSystemTrayIcon;
class QTimer;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QStackedWidget;
class QTextEdit;
class QTimer;
class QToolButton;
class QComboBox;
class QLineEdit;
class QLocalSocket;
class QMessageBox;

class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;
    void showWindow();

protected:
    void closeEvent(QCloseEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

Q_SIGNALS:
    void subscriptionUpdateAvailable();
#ifdef Q_OS_WIN
    void wintunResetChanged();
#endif

private:
    friend struct ConnectionManagementTest;
    friend struct StartupPreparationTest;
    QWidget *profilesPage();
    QWidget *settingsPage();
#ifdef Q_OS_WIN
    void renderWintunMode();
    bool wintunResetSupported() const;
    bool wintunResetFresh() const;
    void renderWintunReset();
    void pollWintunReset(qint64 now);
    void requestWintunReset(QWidget *parent);
    void finishWintunReset(const QString &command, const QJsonObject &response);
#endif
    QWidget *logPage();
    QWidget *aboutPage();
    QWidget *developmentPage();
    void restartApplication(bool development = false);
    void updateDevelopment();
    void refreshProfiles();
    bool importSubscription(const QString &location, bool remote, QString name = {}, QByteArray text = {},
                            QString *feedback = nullptr, const Subscription *snapshot = nullptr);
    bool createXrayProfile(QWidget *parent, const Subscription *saved = nullptr, int editIndex = -1);
    void editSubscription(int index);
    void refreshSubscription(int index, QWidget *parent = nullptr);
    enum class SubscriptionUpdateStart { Started, Joined, Deferred, Rejected };
    using SubscriptionUpdateDone = std::function<void(const QString &error, bool changed, bool selectionLost,
                                                     bool cancelled)>;
    SubscriptionUpdateStart startSubscriptionUpdate(int index, const QString &location, QWidget *parent,
        SubscriptionUpdateDone done, std::optional<int> intervalHours = std::nullopt);
    void renderSubscriptionRow(QListWidgetItem *item, const Subscription &source);
    void renderOpenSubscription();
    void finishSubscriptionUpdate(const QString &error = {}, bool changed = false, bool selectionLost = false,
                                  bool cancelled = true);
    void scheduleSubscriptionRefresh();
    void runScheduledSubscriptionRefresh();
    bool saveSubscriptions(QList<Subscription> sources, QString *feedback = nullptr);
    void openSubscription(int index);
    void closeSubscription();
    void rebuildSubscriptionRows();
    void updateProfileActions();
    int selectedSubscription() const;
    bool xrayConnectionSupported() const;
    bool xrayValidationSupported() const;
    bool xraySourceSyntaxSupported() const;
    QJsonArray coreSubscriptionEntries(const QByteArray &payload, int entries) const;
    bool validateSubscription(Subscription &source, QString &error) const;
    bool finishSubscriptionValidation(Subscription &source, const QJsonArray &results, bool coreSupported, QString &error) const;
    QByteArray coreSubscriptionCommand(const QString &command, const QByteArray &input, qsizetype maxOutput) const;
    void startSubscription(int index);
    void populateAutoConnectSelector();
    void chooseAutoConnect(int index);
    ProfileConnectionInfo profileInfo(int row) const;
    bool activeProxyMode() const;
    bool packetProfile(int row) const;
    void bindNativeController(NativeIKEv2Session *controller);
    void confirmNativePreview();
    void showNativeSnapshot(const NativeIKEv2Session::Snapshot &snapshot);
    QString nativeUnavailableReason() const;
    void addProfile();
    void createNativeProfile();
    bool importProfile(const QString &source);
    bool createProfile();
    // WireGuard/AmneziaWG pairs: profileText is a Bimeron profile whose File
    // reference is replaced when the pair is stored.
    static QString wireGuardTemplate(const QString &name);
    bool importWireGuard(const QString &profileText, const QString &wireGuardText, QWidget *parent);
    bool importWireGuardLink(const QString &uri, const QString &name, QWidget *parent);
    bool importWireGuardText(const QString &text, QWidget *parent);
    bool validatePair(const QString &profileText, const QString &wireGuardText, const QString &directory,
                      const QString &profilePath, const QString &draftDirectory, CoreFailure *failure, QString *preparedProfile = nullptr) const;
    bool readWireGuard(const QString &profilePath, const QString &profileText, QByteArray *data, bool *definitive = nullptr) const;
    QString wireGuardLabel(int row) const;
    QString profileDetail(int row, const ProfileConnectionInfo &info) const;
    QString describeProblems(const QList<CoreProblem> &problems) const;
    void removeProfile();
    void moveProfile(int delta);
    void toggleConnection();
    void poll();
    void clearSSHAuthentication();
    void endSSHOperation();
    void beginSSHOperation(QJsonObject &request);
    quint64 sshGeneration_ = 0;
    quint64 sshRequestGeneration_ = 0;
    bool sshAttemptActive_ = false;
    QString sshOperation_;
    QString sshSession_;
    void handleSSHAuthentication(const QJsonObject &auth);
    QPointer<QDialog> sshDialog_;
    QTimer *sshAuthExpiry_ = nullptr;
    QString sshChallenge_;
    QSet<QString> sshSeen_;
    QJsonArray sshAnswers_;
    bool sshReplyReady_ = false;
    bool sshAuthSupported_ = true;
    QString sshUnsupportedInstance_;
    qint64 nextSSHAuth_ = 0;
    void handleReply(const QString &command, const QJsonObject &response);
    void handleStatus(const QJsonObject &status);
    void updateProfileAppearance();
    void updateConnectionButton();
    void initTray();
    void rebuildTrayMenu();
    bool startProfile(int row, QJsonObject resume = {}, bool manual = false, QString consent = {});
    void clearSSConf();
    void requestStatus();
    void handleSSConfStatus(const QJsonObject &status);
    QString ssconfOperation_, ssconfPath_, ssconfInstance_, ssconfReadyConsent_;
    bool ssconfSent_ = false;
    QSet<QString> ssconfSeen_;
    QPointer<QMessageBox> ssconfDialog_;
    // Explains why a profile cannot use its country/site rules now; empty when it can.
    QString geoDataBlocker(int row) const;
    // Validates path, ignoring rules of kinds whose shared database is unavailable.
    bool validateWithout(const QString &path, const QStringList &kinds, QString *error) const;
    void reportUnavailableProfile(int row, const QString &reason);
    void offerGeoDataReconnect();
    void reconnectActiveProfile(const QString &profileId);
    void finishGeoDataReconnect(const QString &message);
    // Shows the reconnect policy view (#60): title, detail line, Retry now and countdown.
    void renderReconnectView();
    void retryReconnectNow();
    bool controlBlocked() const;
    bool cleanDisconnected() const;
    bool profileHeldBySession(const QString &profileId) const;
    bool canActivateProfile(int row) const;
    bool requestHello();
    void clearStartTimeout();
    void invalidateConnection(bool preserveServiceProbe = false);
    quint64 serviceProbeGeneration_ = 0;
    void resetMeasurements();
    void refreshDiagnostics();
    void measureDiagnosticSlot();
    void queueDiagnostic(const QString &command, const QString &kind = {});
    bool pollDiagnostics(qint64 now);
    void diagnosticReply(const QString &command, const QJsonObject &response);
    void renderEndpointPing();
    void syncEndpointPing(bool refresh = false);
    void finishEndpointPing(const QJsonObject &response);
    void handleDiagnosticGeneration(const QString &command, const QJsonObject &status, const QJsonObject &response);
    void connectionFailure(const QString &command, CoreClient::Failure reason, const QString &message);
    void completeSynchronization();
    void refreshCoreAfterUpdate();
    void probeValidationCli();
    void probeXrayCapabilities();
    void updateCoreIdentity();
    void requestShutdown();
    void exitForManagedUpdate();
    void saveDiagnostics();
    bool runServiceCommand(const QStringList &arguments, const QString &description, bool startup = false);
    enum class CoreUpdateGate { Allowed, Busy, Unsupported };
    CoreUpdateGate coreUpdateGate();
    bool coreUpdatePrerequisite();
    void checkCoreUpdate();
    void offerCoreUpdate();
    QString withStagedCoreUpdate(const QString &message) const;
    void pollServiceCommand();
    void finishServiceCommand(int exitCode, const QString &details = {});
    void refreshServiceStatus();
#ifdef Q_OS_WIN
    static bool plainServiceStart(const QStringList &arguments) {
        return arguments == QStringList{"service", "start"};
    }
    bool serviceStartGrantRequired_ = false;
    bool installedStoppedService() const;
    bool serviceStartLocationTrusted() const;
    bool canStartStoppedService() const;
    bool serviceStartFailed_ = false;
#endif
    void requestServiceStart();
    bool manualStartInspection_ = false;
    bool manualServiceStartPending_ = false;
    DevelopmentCore::StartBlock serviceStartBlock_ = DevelopmentCore::StartBlock::None;
    void updateCoreAvailability();
    void openCoreManagement();
    void cancelCoreManagementOpen();
    enum class ServiceWindowResult { Current, Busy, Timeout };
    void finishCoreManagementOpen(ServiceWindowResult result);
    QTimer *coreManagementOpenTimer_ = nullptr;
    QPointer<QPushButton> coreManagementInitiator_;
    ServiceWindowResult coreManagementResult_ = ServiceWindowResult::Current;
    void startRepairSession();
    QJsonObject repairRequest() const;
#ifdef Q_OS_WIN
    QJsonObject readRepairIdentity(const QString &expectedInstance, const char **failure = nullptr);
    void proofMark(const char *stage, const char *reason, qint64 started);
    qint64 proofStageStarted_ = 0;
    QJsonObject approvedRepairIdentity_;
    bool serviceProofEnabled() const;
    bool proofRestoreAction() const;
    bool proofClientsBusy() const;
    qint64 proofPollResumeAt_ = 0;
    bool sendVerifiedRecovery(QLocalSocket *socket);
    ControlServerIdentity::PipeObservation proofService_;
    QJsonObject beforeConsent_, afterConsent_;
    PinnedRepairImage::Handle pinnedServiceImage_;
    bool proofRequired_ = false;
    quint64 proofConnectionGeneration_ = 0;
    bool proofWriteAttempted_ = false;
    int repairMutationWrites_ = 0;
    bool reconcileSavedRefusal(const QString &id);
    QString refusalRetryId_;
    void reloadPendingRestore();
    PinnedRepairImage::Handle pinnedRepairImage_;
    bool repairConsentPending_ = false;
    bool stoppedRepairAllowed() const;
    bool residualIdentityRequired_ = false;
#ifdef BIMERON_CONTROL_FIXTURE_ENDPOINTS
    std::function<QJsonObject(QDeadlineTimer &)> repairHelloTest_;
    std::function<QByteArray(const QByteArray &)> repairProofTest_;
    std::function<qint64(const QByteArray &)> proofWriteTest_;
#endif
#endif
    void connectRepairSession();
    void readRepairSession();
    bool requestRepairConsent(const QString &kind);
    QPointer<QMessageBox> repairConsentDialog_;
    QSet<QString> repairConsentRequests_;
    QLocalSocket *repairSocket_ = nullptr;
    QString repairNonce_;
    QString pendingRestoreId_;
    QJsonObject guardedRestoreRequest_;
    void queryGuardedRestore(const QString &operationId);
    QByteArray repairInput_;
    bool repairSession_ = false;
    bool repairSessionDone_ = false;
    bool repairSessionOK_ = false;
    bool repairDisruption_ = false;
    bool repairNetworkRecovery_ = false;
    int repairEventCount_ = 0;
    using RecoveryAction = ConnectionRepair::Action;
    bool availabilityIpcCheckPending_ = false;
    bool availabilityIpcCheckQueued_ = false;
    ConnectionRepair::Snapshot repairSnapshot_;
    std::function<void(ConnectionRepair::Snapshot &)> repairSnapshotTest_;
    ConnectionRepair::Diagnosis repairDiagnosis_{ConnectionRepair::Cause::Checking, RecoveryAction::None, ConnectionRepair::Phase::Diagnosing};
    bool startAfterRecovery_ = false;
    bool restoreAndStart_ = false;
    bool repairStopFailed_ = false;
    QStringList repairCommand_;
    std::function<void(const QStringList &)> repairCommandTest_;
    std::function<void(std::function<void(DevelopmentCore::StartInspection)>)> repairInspectionTest_;
    bool repairCommandPending_ = false;
    int repairWatchdogMs_ = 120000;
    qint64 ipcObservedAt_ = 0;
    QJsonObject repairReport() const;
    qint64 repairCommandStarted_ = -1;
    bool repairWatchdogExpired_ = false;
    QJsonObject failedProbe_;
    QString probeTestMode_;
    QString probeCategory_;
    QString probeDiagnostic_;
    bool serviceStateLogged_ = false;
    ConnectionRepair::Service loggedServiceState_ = ConnectionRepair::Service::Unknown;
    QString serviceStateCode_;
    QString loggedServiceStateCode_;
    bool repairVerificationPending_ = false;
#ifdef Q_OS_WIN
    bool awaitingRepairStatus_ = false;
    bool repairStatusSeen_ = false;
    QString awaitingRecoveryInstance_;
    qint64 residualResponseUntil_ = 0;
#endif
    qint64 probeObservedAt_ = 0;
    qint64 probeDurationMs_ = 0;
    int probeExitCode_ = 0;
    QString repairFailure_;
    QStringList repairHistory_;
    void saveRepairReport();
    QLabel *repairFindings_ = nullptr;
    QPushButton *repairRefresh_ = nullptr;
    RecoveryAction recoveryAction_ = RecoveryAction::None;
    QDialog *coreManagement_ = nullptr;
    QPushButton *coreManagementClose_ = nullptr;
    bool retryCoreAvailability();
    void beginAvailabilityVerification(bool startup = false);
    void advanceStartupPreparation(std::function<void()> start = {});
    void finishStartupPreparation(bool success, const QString &diagnostic = {});
    bool startupPreparationPending_ = false;
    bool startupPreparationFailed_ = false;
    bool startupStartAttempted_ = false;
    bool startupIpcChecked_ = false;
    bool startupServiceCommand_ = false;
    bool servicePermissionCanceled_ = false;
    qint64 startupDeadline_ = 0;
    QString startupDiagnostic_;
    qint64 availabilityVerificationDeadline_ = 0;
#ifdef Q_OS_WIN
    bool verifyingServiceStart_ = false;
#endif
    bool availabilityVerificationFailed_ = false;
    bool verifyServiceCommand_ = false;
    bool verifyInterruptedRecovery_ = false;
    using ServiceObservation = ConnectionRepair::Service;
    ServiceObservation serviceObservation_ = ServiceObservation::Unknown;
    CoreClient::Failure availabilityFailure_ = CoreClient::Failure::Transport;
    QLabel *coreManagementTitle_ = nullptr;
    QLabel *coreManagementDetails_ = nullptr;
    QLabel *settingsAvailability_ = nullptr;
    QPushButton *settingsRetry_ = nullptr;
    QPushButton *availabilityDetails_ = nullptr;
    QPushButton *settingsNavigation_ = nullptr;
    QPushButton *profilesNavigation_ = nullptr;
    QPushButton *interruptedRecoveryButton_ = nullptr;
    qint64 nextServiceInspection_ = 0;
    qint64 serviceTransitionSince_ = -1;
    void reportCoreUpdateResult(const QString &message);
    void recoverNetwork();
#ifdef Q_OS_WIN
    QPointer<QDialog> emergencyRecovery_;
#endif
    void applyStartupSetting(bool enabled);
    void editProfile(int row);
    QIcon trayIcon(bool connected) const;
    void showCoreError(const QJsonObject &response, const QStringList &startDetails);
    void appendLog(const QString &message);
    bool prepareSharedGeoData(const QString &path, QString *error, QStringList *skipped = nullptr);
    bool validateConfig(const QString &path, QString *error = nullptr) const;
    bool validateConfig(const QString &path, CoreFailure *failure, bool hostChecks = true) const;
    CoreErrorCatalog errorCatalog() const;
    void explainRejectedDraft(const QString &text, const QString &directory, CoreFailure *failure) const;
    QString humanBytes(qint64 bytes) const;

    ProfileStore store_;
    QList<Profile> profiles_;
    CoreClient core_;
    CoreClient endpointPingClient_;
    CoreUpdater updater_{this};
    QList<Subscription> subscriptions_;
    QHash<QUuid, QString> pendingSubscriptionConsent_;
    QTimer *subscriptionRefreshTimer_ = nullptr;
    int openSubscription_ = -1;
    int subscriptionReturnScroll_ = 0;
    bool subscriptionBusy_ = false;
    bool subscriptionEditorOpen_ = false;
    QObject *subscriptionUpdate_ = nullptr;
    QListWidget *profileList_ = nullptr;
    QListWidget *subscriptionList_ = nullptr;
    QLabel *subscriptionHeader_ = nullptr;
    QStackedWidget *profileLists_ = nullptr;
    QStackedWidget *profileActions_ = nullptr;
    QLabel *connectionLabel_ = nullptr;
    QTimer *endpointPingTimer_ = nullptr;
    QPushButton *endpointPingRefresh_ = nullptr;
    bool endpointPingSupported_ = false;
    QJsonObject endpointPingBinding_;
    QString endpointPingResult_;
    QLabel *reconnectDetailLabel_ = nullptr;
    QLabel *internetWarningLabel_ = nullptr;
    QLabel *networkHintLabel_ = nullptr;
    QPushButton *retryNowButton_ = nullptr;
    QTimer *reconnectCountdown_ = nullptr;
    ReconnectPolicy::State reconnect_;
    ReconnectPolicy::Presentation reconnectView_;
    ReconnectPolicy::Notifications reconnectNotifications_;
    QString reconnectCause_;
    QLabel *nativeStatusLabel_ = nullptr;
    bool nativeOwnerBlocked_ = false;
    NativeIKEv2Actions nativeActions_;
    QPointer<NativeIKEv2Session> nativeController_;
    QLabel *trafficLabel_ = nullptr;
    QLabel *sessionStatsLabel_ = nullptr;
    QLabel *coreVersionLabel_ = nullptr;
    QLabel *serviceStatusLabel_ = nullptr;
#ifdef Q_OS_WIN
    QButtonGroup *wintunModeButtons_ = nullptr;
    QLabel *wintunModeHint_ = nullptr;
    QString wintunMode_;
    QString pendingWintunMode_;
    qint64 nextWintunModeRead_ = -1;
    bool wintunModeSaveFailed_ = false;
    CoreClient wintunResetClient_;
    QLabel *wintunResetStatus_ = nullptr;
    QPushButton *wintunResetButton_ = nullptr;
    QString wintunAdapterState_;
    QString wintunAdapterToken_;
    qint64 wintunAdapterReadAt_ = -1;
    QString wintunResetFeedback_;
    qint64 nextWintunResetRead_ = 0;
    bool wintunResetPending_ = false;
    bool wintunResetConfirming_ = false;
#endif
    QLabel *coreUpdateLabel_ = nullptr;
    QPushButton *serviceInstallButton_ = nullptr;
    QPushButton *serviceStartButton_ = nullptr;
    QPushButton *serviceStopButton_ = nullptr;
    QPushButton *serviceUpdateButton_ = nullptr;
    QPushButton *serviceUninstallButton_ = nullptr;
    QPushButton *serviceRecoveryButton_ = nullptr;
    QCheckBox *serviceAutomaticCheck_ = nullptr;
    QCheckBox *betaUpdatesCheck_ = nullptr;
    QComboBox *autoConnectProfile_ = nullptr;
    QLabel *autoConnectHint_ = nullptr;
    QPushButton *connectButton_ = nullptr;
    QPushButton *subscriptionConnectButton_ = nullptr;
    QPushButton *removeProfileButton_ = nullptr;
    QToolButton *profileGear_ = nullptr;
    QToolButton *sourceRefresh_ = nullptr;
    QToolButton *sourceOpen_ = nullptr;
    QPushButton *openListButton_ = nullptr;
    QTextEdit *log_ = nullptr;
    QSystemTrayIcon *tray_ = nullptr;
#ifdef Q_OS_WIN
    QMenu *updatesMenu_ = nullptr;
#endif
    QMenu *trayMenu_ = nullptr;
    QAction *trayStatusAction_ = nullptr;
    QAction *trayTrafficAction_ = nullptr;
    QString trayTraffic_ = tr("Traffic: —");
    QStackedWidget *pages_ = nullptr;
    QString state_ = "unknown";
    QString activeFileProtocol_;
    // Protocol labels of WireGuard key files, keyed by file identity.
    mutable QHash<QString, QString> wireGuardLabels_;
    // Label probes run off the GUI thread; transient failures wait before a retry.
    mutable QSet<QString> wireGuardProbes_;
    bool wireGuardRefreshQueued_ = false;
    mutable QHash<QString, qint64> wireGuardRetryAt_;
    void finishWireGuardProbe(const QString &identity, const QString &label, bool definitive);
    static bool probeWireGuard(const QString &executable, const QString &profilePath, const QString &profileText,
                               QByteArray *data, bool *definitive);
    QString activeProfileId_;
    struct XrayStartIdentity {
        QString profileId;
        QString instance;
        QUuid sourceId;
        QByteArray payload;
        QJsonObject entry;
        int index = -1;
    } xrayStartIdentity_;
    void updateConnectedProfileSelection();
    bool lastProxyMode_ = false;
    QString reconnectProfileAfterUpdate_;
    QString reconnectResultProfileId_;
    QString expectedCoreVersionAfterUpdate_;
    QString lastCoreError_;
    QString startTimeoutMessage_;
    QString runningCoreVersion_;
    QString pendingStartPath_;
    QString geoDataReconnectProfileId_;
    QString geoDataStopSessionId_;
    class GeoDataUpdater *geoDataUpdater_ = nullptr;
    bool automaticStart_ = false;
    QString instance_;
    QJsonObject updateResidual_;
    QJsonObject startReadyResume_;
    QString attemptedResumeProfile_;
    int statsAttempt_ = 0;
    VpnDiagnostics diagnostics_;
    QString diagnosticCommand_;
    QJsonObject diagnosticArguments_;
    bool diagnosticSent_ = false;
    bool diagnosticHelloNeeded_ = false;
    bool diagnosticEligible_ = false;
    QJsonObject diagnosticSample_;
    qint64 diagnosticSampleDeadline_ = 0;
    qint64 nextDiagnostic_ = 0;
    QString diagnosticMessage_;
    QString diagnosticEndpoint_;
    QDialog *diagnosticDialog_ = nullptr;
    QTabWidget *diagnosticTabs_ = nullptr;
    QLabel *diagnosticSummary_ = nullptr;
    QLabel *diagnosticStatus_ = nullptr;
    QPushButton *diagnosticPing_ = nullptr;
    QPushButton *diagnosticFix_ = nullptr;
    QMap<QString, QPushButton *> diagnosticButtons_;
    QProgressBar *diagnosticProgress_ = nullptr;
    QTextEdit *diagnosticReport_ = nullptr;
    QPushButton *copyReport_ = nullptr;
    QPushButton *saveReport_ = nullptr;
    bool sessionBoundStats_ = false;
    QString sessionId_;
    QJsonObject capabilities_;
#ifdef Q_OS_WIN
    QJsonObject msiCoordinator_;
    QString msiEnrolledOperation_, msiEnrolledInstance_;
    class QLocalSocket *msiOriginAssociation_ = nullptr;
    bool msiRejoinAttempted_ = false;
#endif
    bool autoConnectAttempted_ = false;
    qint64 previousUp_ = 0;
    qint64 previousDown_ = 0;
    QElapsedTimer statsClock_;
    quint64 eventCursor_ = 0;
    QElapsedTimer pollClock_;
    qint64 nextEvents_ = 0;
    qint64 nextStatus_ = 0;
    qint64 nextStats_ = 0;
    qint64 retryAt_ = 0;
    int retryCount_ = 0;
    bool helloReady_ = false;
    bool statusNeeded_ = true;
    bool sessionActive_ = false;
    bool nativeSession_ = false;
    bool cleanupBlocked_ = false;
    QString operation_;
    QString startReadyPath_;
    QByteArray startWireGuardData_;
    bool daemonSessionGuards_ = false;
    bool startReadyXray_ = false;
    QString xrayCliExecutable_;
    bool xrayCliSourceSyntax_ = false;
    QMap<QString, QString> startSharedPaths_;
    bool startUsesGeoData_ = false;
    quint64 connectionGeneration_ = 0;
    QProcess *validationProcess_ = nullptr;
    QProcess *serviceStatusProcess_ = nullptr;
    bool recoveryCommand_ = false;
    bool recoveryVerified_ = false;
    QString recoveredSession_;
    QString recoveredInstance_;
    QString sessionMode_;
    QJsonObject runtimeIdentity_;
    QJsonObject validationIdentity_;
    QString validationExecutable_;
    bool stopRequested_ = false;
    bool retryNowRequested_ = false;
#ifdef Q_OS_WIN
    QPair<QString, QString> retryNowTarget_;
#endif
    bool connectionAttempted_ = false;
    bool quitRequested_ = false;
    bool startServiceAfterInstall_ = false;
    bool coreUpdateCheckStarted_ = false;
    bool coreUpdateCommand_ = false;
    bool coreUpdateAwaitingResult_ = false;
    bool coreUpdatePrompting_ = false;
    quintptr serviceCommandProcess_ = 0;
    QProcess *linuxServiceProcess_ = nullptr;
    QString serviceCommandDescription_;
    DevelopmentCore *development_ = nullptr;
    QLabel *desktopVersionLabel_ = nullptr;
    QLabel *developmentStatus_ = nullptr;
    QLabel *developmentModified_ = nullptr;
    QComboBox *developmentBackend_ = nullptr;
    QLineEdit *developmentPath_ = nullptr;
    QPushButton *developmentApply_ = nullptr;
    QPushButton *developmentStopOrphan_ = nullptr;
    int developmentClicks_ = 0;
    bool developerMode_ = false;
    bool developmentExit_ = false;
    bool restartRequested_ = false;
};
