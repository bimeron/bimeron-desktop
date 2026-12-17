#pragma once
#include <QDir>
#include <QLockFile>
#include <QSaveFile>
#include <QUuid>
#include <optional>

// Item IDs are opaque. Erasing an absent item succeeds.
struct LocalSocksAuthBackend {
    virtual ~LocalSocksAuthBackend() = default;
    virtual bool create(QUuid item, const QString &username, const QString &password) = 0;
    virtual bool load(QUuid item, QString &username, QString &password) = 0;
    virtual bool erase(QUuid item) = 0;
};

class LocalSocksAuthBinding {
public:
    // Directory is private to the application and user, outside profile exports.
    LocalSocksAuthBinding(QDir directory, QUuid profile, LocalSocksAuthBackend &backend)
        : path(directory.filePath(profile.toString() + ".binding")),
          valid(directory.isAbsolute() && !profile.isNull()), backend(backend) {}

    std::optional<QUuid> active() const {
        auto state = read();
        return state ? std::optional<QUuid>(state->active) : std::nullopt;
    }

    enum class LoadResult { Disabled, Loaded, Error };

    [[nodiscard]] LoadResult load(QString &username, QString &password, bool allowCredentials = true) const {
        username.clear();
        password.clear();
        if (!valid) return LoadResult::Error;
        QLockFile lock(path + ".lock");
        if (!lock.tryLock()) return LoadResult::Error;
        const auto item = active();
        if (!item) return LoadResult::Error;
        if (item->isNull()) return LoadResult::Disabled;
        if (!allowCredentials) return LoadResult::Error;
        if (!backend.load(*item, username, password) || username.isEmpty() || password.isEmpty()) {
            username.clear();
            password.clear();
            return LoadResult::Error;
        }
        return LoadResult::Loaded;
    }

    bool replace(QUuid expected, const QString &username, const QString &password) {
        return change(expected, &username, &password);
    }
    bool remove(QUuid expected) { return change(expected, nullptr, nullptr); }

private:
    struct State { QUuid active, garbage; };
    QString path;
    bool valid;
    LocalSocksAuthBackend &backend;

    std::optional<State> read() const {
        if (!valid) return {};
        QFile file(path);
        if (!file.exists()) return State{};
        if (!file.open(QIODevice::ReadOnly)) return {};
        const auto bytes = file.read(33);
        if (bytes.size() != 32 || file.error() != QFileDevice::NoError) return {};
        State state{QUuid::fromRfc4122(bytes.first(16)), QUuid::fromRfc4122(bytes.last(16))};
        if (!state.active.isNull() && state.active == state.garbage) return {};
        return state;
    }

    bool write(State state) const {
        QSaveFile file(path);
        const auto bytes = state.active.toRfc4122() + state.garbage.toRfc4122();
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
    }

    bool clean(State state) {
        return state.garbage.isNull() ||
               (backend.erase(state.garbage) && write({state.active, {}}));
    }

    bool change(QUuid expected, const QString *username, const QString *password) {
        if (!valid) return false;
        QLockFile lock(path + ".lock");
        if (!lock.tryLock()) return false;
        auto state = read();
        if (!state || state->active != expected || !clean(*state)) return false;
        QUuid next;
        if (username) {
            next = QUuid::createUuid();
            // Journal ownership before creating the item for crash recovery.
            if (!write({expected, next})) return false;
            if (!backend.create(next, *username, *password)) {
                clean({expected, next});
                return false;
            }
        }
        if (!write({next, expected})) {
            if (!next.isNull()) clean({expected, next});
            return false;
        }
        // Once committed, cleanup failure is retried on the next mutation.
        clean({next, expected});
        return true;
    }
};
