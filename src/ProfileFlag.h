#pragma once

#include <QHash>
#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <QStringList>
#include <QRegularExpression>
#include <QSet>

struct ProfileFlag {
    QString name;
    QIcon icon;

    static ProfileFlag fromName(const QString &name) {
        static const QRegularExpression prefix(QStringLiteral(
            "^(?:([\\x{1F1E6}-\\x{1F1FF}]{2})\\x{FE0F}?|([A-Za-z]{2})(?=$|[\\s:|–—-]))"));
        static const QRegularExpression separator(QStringLiteral("^\\s*[:|–—-]?\\s*"));
        const auto codeOf = [](const QRegularExpressionMatch &match) -> QString {
            if (match.captured(1).isEmpty()) return match.captured(2).toUpper();
            const auto emoji = match.captured(1).toUcs4();
            return QString(QChar(ushort('A' + emoji[0] - 0x1f1e6)))
                + QChar(ushort('A' + emoji[1] - 0x1f1e6));
        };
        const auto leading = prefix.match(name);
        if (!leading.hasMatch()) return {name, {}};
        static const QRegularExpression explicitSeparator(QStringLiteral("^\\s*[:|–—-]"));
        const QString letters = leading.captured(2);
        if (!letters.isEmpty() && letters != letters.toUpper()
            && !explicitSeparator.match(name.mid(leading.capturedEnd())).hasMatch())
            return {name, {}};

        static const QImage atlas(QStringLiteral(":/icons/profile-flags.png"));
        static const QSet<QString> supported = [] {
            const QStringList codes = atlas.text("Codes").split(' ', Qt::SkipEmptyParts);
            return QSet<QString>(codes.begin(), codes.end());
        }();
        const QString code = codeOf(leading);
        if (!supported.contains(code)) return {name, {}};

        static QHash<QString, QIcon> icons;
        auto icon = icons.find(code);
        if (icon == icons.end()) {
            const int x = (code[0].unicode() - 'A') * 32;
            const int y = (code[1].unicode() - 'A') * 22;
            QPixmap tile = QPixmap::fromImage(atlas.copy(x, y, 32, 22));
            tile.setDevicePixelRatio(2);
            icon = icons.insert(code, QIcon(tile));
        }
        QString clean = name.mid(leading.capturedEnd()).remove(separator);
        const auto repeated = prefix.match(clean);
        if (repeated.hasMatch() && codeOf(repeated) == code)
            clean = clean.mid(repeated.capturedEnd()).remove(separator);
        return {clean, icon.value()};
    }
};
