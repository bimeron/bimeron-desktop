#pragma once

#include <QCheckBox>
#include <QCoreApplication>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include "LocalSocksAuthBinding.h"
#include <functional>

class LocalSocksAuthForm : public QWidget {
public:
    // The caller binds both operations to one stable profile identifier.
    // A successful operation includes committing the private profile reference.
    struct Store {
        std::function<bool(const QString &, const QString &)> replace;
        std::function<bool()> remove;
    };

    LocalSocksAuthForm(bool manual, bool active, Store store = {}, QWidget *parent = nullptr)
        : QWidget(parent) {
        auto *form = new QFormLayout(this);
        form->setContentsMargins(0, 0, 0, 0);
        auto *toggle = new QCheckBox(label("Require local SOCKS5 credentials"));
        auto *status = new QLabel;
        form->addRow(toggle);
        toggle->setChecked(active);
        if (manual || !store.replace || !store.remove) {
            toggle->setEnabled(false);
            status->setText(manual ? label("Credentials configured in profile")
                                   : label("Secure credential storage is unavailable"));
            form->addRow(status);
            return;
        }
        auto *username = new QLineEdit;
        auto *password = new QLineEdit;
        password->setEchoMode(QLineEdit::Password);
        form->addRow(label("Username"), username);
        form->addRow(label("New password"), password);
        form->addRow(status);
        auto refresh = [=](bool enabled) {
            username->setEnabled(enabled);
            password->setEnabled(enabled);
            if (!enabled) {
                username->clear();
                password->clear();
            }
        };
        refresh(active);
        connect(toggle, &QCheckBox::toggled, this, refresh);
        dirty = [=] { return toggle->isChecked() != active || !username->text().isEmpty() || !password->text().isEmpty(); };
        commit = [=]() mutable {
            const bool enable = toggle->isChecked();
            if (enable == active && username->text().isEmpty() && password->text().isEmpty()) return true;
            if (enable && (!valid(username->text()) || !valid(password->text()))) {
                status->setText(label("Enter valid SOCKS5 credentials"));
                return false;
            }
            const bool ok = enable ? store.replace(username->text(), password->text())
                                   : !active || store.remove();
            password->clear();
            if (ok) { active = enable; username->clear(); }
            toggle->setChecked(active);
            status->setText(ok ? label("Credential settings saved") : label("Credential change failed"));
            return ok;
        };
    }

    bool changed() const { return dirty && dirty(); }
    bool save() { return !commit || commit(); }

    // The editor closes after a successful save. Rejecting it discards the draft.
    static Store bind(LocalSocksAuthBinding &binding, QUuid expected) {
        return {[&binding, expected](const QString &u, const QString &p) { return binding.replace(expected, u, p); },
                [&binding, expected] { return binding.remove(expected); }};
    }

private:
    std::function<bool()> commit, dirty;
    static QString label(const char *source) {
        return QCoreApplication::translate("LocalSocksAuthForm", source);
    }

    static bool valid(const QString &value) {
        if (value.isEmpty() || value.toUtf8().size() > 255 || !value.isValidUtf16()) return false;
        for (QChar c : value)
            if (c.category() == QChar::Other_Control) return false;
        return true;
    }
};
