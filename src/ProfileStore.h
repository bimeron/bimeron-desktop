#pragma once

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUuid>

struct Profile {
    QString id;
    QString name;
    QString path;
};

struct SubscriptionRefresh {
    int intervalHours = 0;
    QDateTime nextDue;
    QDateTime lastSuccess;
    int retryDelaySeconds = 0;

    static bool validInterval(int hours) { return hours == 0 || hours == 1 || hours == 6 || hours == 24; }
    void setInterval(int hours, const QDateTime &now) {
        intervalHours = hours;
        nextDue = hours > 0 ? now.toUTC().addSecs(hours * 3600) : QDateTime{};
        retryDelaySeconds = 0;
    }

    void recordSuccess(const QDateTime &now) {
        lastSuccess = now.toUTC();
        setInterval(intervalHours, now);
    }

    bool operator==(const SubscriptionRefresh &) const = default;
};

struct Subscription {
    QString name;
    QString location;
    bool remote = false;
    QJsonArray entries;
    int selected = -1;
    QByteArray payload;
    bool single = false;
    QStringList diagnostics;
    QByteArray normalized;
    QUuid runtimeId = QUuid::createUuid();
    SubscriptionRefresh refresh;
};

struct ProfileConnectionInfo {
    enum class Backend { Packet, NativeIKEv2, Unknown };
    Backend backend = Backend::Unknown;
    QString protocol;
    QString interfaceMode;
    QString keyFile;
    bool connectable = false; // Packet start eligibility; native sessions use a separate controller.
};

class ProfileStore {
public:
    // DNS servers Core uses when a profile omits [Interface] DNS, for display
    // only: Desktop never writes it. Uses the advertised default_dns; a reached
    // Core without it predates the capability and defaults to 1.1.1.1; with no
    // Core reached, the bundled Core default 1.1.1.1, 1.0.0.1 applies.
    static QString defaultDns(const QJsonObject &capabilities);
    explicit ProfileStore(const QString &root = {});
    QList<Profile> load(QString *error = nullptr) const;
    bool save(const QList<Profile> &profiles, QString *error = nullptr) const;
    QList<Subscription> loadSubscriptions(QString *error = nullptr);
    QString writeSubscriptionRecord(const QJsonObject &record, QString *error) const;
    bool saveSubscriptions(const QList<Subscription> &sources, QString *error = nullptr);
    static bool normalizeImport(QByteArray &data);
    QString importConfig(const QString &source, QString *error = nullptr) const;
    QString createConfig(const QString &name, const QString &key, QString *error = nullptr,
                         const QString &identityFile = {}, const QString &knownHostsFile = {}) const;
    static bool sshFilesReadable(const QString &configText, const QString &profilePath, QString *error = nullptr);
    static QString sectionName(const QString &line);
    // Decode a Core double-quoted option. Invalid values keep their original spelling.
    static QString decodeOptionValue(const QString &value);
    static QString uriSourceField(const QString &uri);
    static QString identity(const QString &absolutePath);
    static QString displayName(const QString &configPath);
    static ProfileConnectionInfo connectionInfo(const QString &configText);
    static bool writeConfig(const QString &path, const QByteArray &data, QString *error = nullptr);
    static bool importReferencesSafe(const QByteArray &data, QString *error = nullptr);

    // WireGuard/AmneziaWG profiles are pairs: the Bimeron profile references a
    // key file through [AccessKey] File. Desktop owns key files named
    // "<profile base name>.<revision>.wg.conf" beside the profile; a save writes
    // the new key file under a fresh revision before the profile points to it,
    // so a failure at any step leaves the previous pair intact.
    static QString keyFileReference(const QString &profileText);
    static QString keyFilePath(const QString &profilePath, const QString &reference);
    static bool managedKeyFile(const QString &profilePath, const QString &reference);
    static QString nextKeyFileName(const QString &profilePath);
    // Writes profile (and, when keyFile is non-null, a new key file revision).
    // The profile's File reference is set to the written revision; the previous
    // managed revision is removed only after the profile replacement succeeds.
    static bool writeProfilePair(const QString &profilePath, const QByteArray &profile,
                                 const QByteArray *keyFile, QString *error = nullptr);
    // Creates a new stored pair from a profile template and key file bytes.
    QString createPair(const QByteArray &profile, const QByteArray &keyFile, QString *error = nullptr) const;
    // Removes a profile and its managed key file; never a file outside the pair.
    static bool removeProfileFiles(const QString &profilePath, QString *error = nullptr);
    // UTF-8 text with a leading BOM kept as U+FEFF, so toUtf8() restores the exact bytes.
    // QString::fromUtf8 drops the BOM, which would rewrite key files on save.
    static QString keyFileText(const QByteArray &data);
    // Core reads only local regular files. Checked before any metadata query or
    // open, so a network share or a FIFO is never touched by the GUI.
    static bool localRegularFile(const QString &path);
    static bool readKeyFile(const QString &profilePath, const QString &reference, QByteArray *data, QString *error = nullptr);

private:
    QString root_;
    QString index_;
    QString subscriptionsIndex_;
    QByteArray subscriptionsRevision_;
};

