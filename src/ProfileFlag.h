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
    QString emoji;
    qsizetype offset = -1;
    qsizetype length = 0;
    bool encoded = false;

    static ProfileFlag fromName(const QString &name, bool allowEncoded = true, bool decodeSpaces = false) {
        static const QString literal = QStringLiteral(R"(([\x{1F1E6}-\x{1F1FF}]{2})\x{FE0F}?)");
        static const QString encoded = QStringLiteral(R"((?i:((?:%f0%9f%87%(?:a[6-9a-f]|b[0-9a-f])){2})(?:%ef%b8%8f)?))");
        static const QString otherEmoji = QStringLiteral(R"([#*0-9]\x{FE0F}?\x{20E3}|\p{Emoji_Presentation}|\p{Extended_Pictographic})");
        static const QRegularExpression profile(literal + '|' + encoded + '|' + otherEmoji);
        static const QRegularExpression group(literal + '|' + otherEmoji);
        const auto match = (allowEncoded ? profile : group).match(name);
        QString flag = match.captured(1);
        if (flag.isEmpty() && allowEncoded && !match.captured(2).isEmpty())
            flag = QString::fromUtf8(QByteArray::fromPercentEncoding(match.captured(2).toLatin1()));
        if (flag.isEmpty()) return {name, {}, {}};
        const auto emoji = flag.toUcs4();
        const QString code = QString(QChar(ushort('A' + emoji[0] - 0x1f1e6)))
            + QChar(ushort('A' + emoji[1] - 0x1f1e6));

        static const QImage atlas(QStringLiteral(":/icons/profile-flags.png"));
        static const QSet<QString> supported = [] {
            const QStringList codes = atlas.text("Codes").split(' ', Qt::SkipEmptyParts);
            return QSet<QString>(codes.begin(), codes.end());
        }();
        if (!supported.contains(code)) return {name, {}, {}};

        static QHash<QString, QIcon> icons;
        auto icon = icons.find(code);
        if (icon == icons.end()) {
            const int x = (code[0].unicode() - 'A') * 32;
            const int y = (code[1].unicode() - 'A') * 22;
            QPixmap tile = QPixmap::fromImage(atlas.copy(x, y, 32, 22));
            tile.setDevicePixelRatio(2);
            icon = icons.insert(code, QIcon(tile));
        }
        QString clean = name;
        clean.remove(match.capturedStart(), match.capturedLength());
        if (decodeSpaces && !match.captured(2).isEmpty()) clean.replace("%20", " ");
        return {clean.trimmed(), icon.value(), flag, match.capturedStart(), match.capturedLength(), !match.captured(2).isEmpty()};
    }
};
