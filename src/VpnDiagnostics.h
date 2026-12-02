#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QStringList>
#include <QDateTime>
#include <QCryptographicHash>
#include <QRegularExpression>

struct VpnDiagnostics {
    QJsonObject binding;
    QSet<QString> actions;
    bool available = false;
    QString archivedJob;
    QJsonObject job;
    QJsonObject ping;
    bool bindWarning = false;
    QString report;
    QString reportCursor;
    QString reportJob;
    qint64 reportRevision = -1;
    QStringList entries;
    QSet<QString> seenCursors;

    static QJsonObject generation(const QString &instance, const QJsonObject &status) {
        const auto session = status.value("Session").toObject();
        return {{"instance", instance}, {"session", session.value("id").toString()},
                {"attempt", status.value("Attempt").toInt()}};
    }

    bool matches(const QJsonObject &object) const {
        return !binding.isEmpty() && object.value("instance") == binding.value("instance")
            && object.value("session") == binding.value("session") && object.value("attempt") == binding.value("attempt");
    }

    void acceptWarning(const QJsonObject &warning) {
        bindWarning = matches(warning) && warning.value("code").toString() == "bind_10055_confirmed"
            && QDateTime::fromString(warning.value("observed_at").toString(), Qt::ISODateWithMs).isValid();
    }

    void advertise(const QJsonObject &capability) {
        actions.clear();
        available = capability.value("version") == QJsonValue(1);
        if (available)
            for (const auto &action : capability.value("actions").toArray())
                if (action.isString()) actions.insert(action.toString());
    }

    bool active() const {
        const auto phase = job.value("phase").toString();
        return phase == "running" || phase == "stopping" || phase == "queued";
    }

    bool acceptJob(const QJsonObject &incoming) {
        if (incoming.value("phase") == QJsonValue(QStringLiteral("idle"))) {
            job = {};
            return true;
        }
        const auto id = incoming.value("job_id").toString();
        const auto revision = incoming.value("revision").toInteger(-1);
        if (!matches(incoming) || id.isEmpty() || revision < 1 || !incoming.value("phase").isString()) return false;
        if (id == job.value("job_id").toString() && revision <= job.value("revision").toInteger()) return false;
        job = incoming;
        return true;
    }

    bool acceptPing(const QJsonObject &incoming) {
        if (!matches(incoming)) return false;
        const auto outcome = incoming.value("outcome").toString();
        if (outcome != "unavailable" && outcome != "timeout" && outcome != "measured") return false;
        if (outcome == "measured" && incoming.value("elapsed_ms").toInteger(-1) < 0) return false;
        ping = incoming;
        return true;
    }

    void resetPages() {
        entries.clear();
        seenCursors.clear();
        reportCursor.clear();
        reportJob.clear();
        reportRevision = -1;
    }

    bool acceptPage(const QJsonObject &page) {
        const auto id = page.value("job_id").toString();
        const auto revision = page.value("revision").toInteger(-1);
        if (page.value("schema_version") != QJsonValue(1) || id.isEmpty() || revision < 1
            || !page.value("entries").isArray()) return false;
        if (!reportCursor.isEmpty() && (id != reportJob || revision != reportRevision)) return false;
        const auto codeText = [](const QJsonValue &value) {
            static const QRegularExpression pattern(QStringLiteral("^[a-z][a-z0-9_]{0,63}$"));
            const QString text = value.toString();
            return pattern.match(text).hasMatch() ? text : QStringLiteral("unknown");
        };
        QStringList lines;
        if (reportCursor.isEmpty()) {
            lines << QStringLiteral("Report schema 1, revision %1").arg(revision);
            for (const char *key : {"phase", "step", "mode"}) {
                if (page.contains(key)) lines << QString("%1: %2").arg(key, codeText(page.value(key)));
            }
            for (const char *key : {"utc_offset_seconds", "attempt"}) {
                if (page.value(key).isDouble()) lines << QString("%1: %2").arg(key).arg(page.value(key).toInteger());
            }
            const auto facts = page.value("facts").toObject();
            for (const char *key : {"udp_bind", "upstream_udp", "upstream_tcp", "virtual_udp", "virtual_tcp",
                                    "control_tls", "site_tls", "port_owner", "msi_restart", "remaining_symptom",
                                    "dns_policy", "system_action"}) {
                if (facts.contains(key)) lines << QString("%1: %2").arg(key, codeText(facts.value(key)));
            }
            const auto core = page.value("core").toObject();
            static const QRegularExpression buildToken(QStringLiteral("^[a-zA-Z0-9.+_-]{1,80}$"));
            for (const char *key : {"version", "revision", "go_version", "architecture", "platform"}) {
                const auto value = core.value(key).toString();
                if (buildToken.match(value).hasMatch()) lines << QString("core.%1: %2").arg(key, value);
            }
            if (core.value("modified").isBool()) lines << QString("core.modified: %1").arg(core.value("modified").toBool());
            const auto windows = page.value("windows_version").toString();
            static const QRegularExpression windowsBuild(QStringLiteral("^[0-9]{1,5}(?:\\.[0-9]{1,6}){2,3}$"));
            if (windowsBuild.match(windows).hasMatch()) lines << QString("windows_version: %1").arg(windows);
            bool hasPorts = false;
            const auto ports = facts.value("msi_unique_ports").toString().toUInt(&hasPorts);
            if (hasPorts && ports <= 65536) lines << QString("msi_unique_ports: %1").arg(ports);
            for (const char *key : {"profile_id", "instance", "session", "job_id"}) {
                const auto value = page.value(key).toString();
                if (!value.isEmpty()) lines << QString("%1: %2").arg(key, QString::fromLatin1(
                    QCryptographicHash::hash(value.toUtf8(), QCryptographicHash::Sha256).toHex().left(12)));
            }
            for (const char *key : {"started_at", "finished_at"}) {
                const auto time = QDateTime::fromString(page.value(key).toString(), Qt::ISODateWithMs);
                if (time.isValid()) lines << QString("%1: %2").arg(key, time.toUTC().toString(Qt::ISODateWithMs));
            }
            const auto elapsed = page.value("elapsed_ms").toInteger(-1);
            if (elapsed >= 0) lines << QString("elapsed_ms: %1").arg(elapsed);
            const auto outcomes = page.value("outcomes").toObject();
            for (const char *key : {"address", "nodata", "nxdomain", "timeout", "error", "missed"}) {
                const auto count = outcomes.value(key).toInteger(-1);
                if (count >= 0) lines << QString("%1: %2").arg(key).arg(count);
            }
        }
        for (const auto &value : page.value("entries").toArray()) {
            const auto entry = value.toObject();
            const auto code = entry.value("code").toString();
            if (code.isEmpty() || code.size() > 100 || entries.size() + lines.size() >= 1024) return false;
            QStringList fields;
            const int slot = entry.value("slot").toInt();
            if (slot > 0) fields << QString("slot %1").arg(slot);
            const auto time = QDateTime::fromString(entry.value("time").toString(), Qt::ISODateWithMs);
            if (time.isValid()) fields << time.toUTC().toString(Qt::ISODateWithMs);
            fields << codeText(code);
            if (entry.value("record_type").toString() == "A") fields << "A";
            if (entry.contains("source")) fields << codeText(entry.value("source"));
            const auto catalogue = entry.value("catalogue_id").toString();
            static const QRegularExpression catalogueId(QStringLiteral("^dns-a-[0-9]{2}$"));
            if (catalogueId.match(catalogue).hasMatch()) fields << catalogue;
            for (const char *key : {"scheduled_at", "deadline", "received_at"}) {
                const auto at = QDateTime::fromString(entry.value(key).toString(), Qt::ISODateWithMs);
                if (at.isValid()) fields << QString("%1=%2").arg(key, at.toUTC().toString(Qt::ISODateWithMs));
            }
            if (entry.contains("reason")) fields << codeText(entry.value("reason"));
            const auto elapsed = entry.value("elapsed_ms").toInteger(-1);
            if (elapsed >= 0) fields << QString("%1 ms").arg(elapsed);
            if (entry.value("late").toBool()) fields << QStringLiteral("late");
            lines.append(fields.join("  "));
        }
        const QString next = page.value("next_cursor").toString();
        if (!next.isEmpty() && (next.size() > 128 || seenCursors.contains(next) || seenCursors.size() >= 128)) return false;
        entries.append(lines);
        reportCursor = next;
        reportJob = id;
        reportRevision = revision;
        if (next.isEmpty()) {
            report = entries.join('\n');
            resetPages();
        } else {
            seenCursors.insert(next);
        }
        return true;
    }
};
