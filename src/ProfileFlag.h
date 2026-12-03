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
        static const QString otherEmoji = [] {
            const auto properties = QStringLiteral(R"(\p{Emoji_Presentation}|\p{Extended_Pictographic})");
            const auto keycap = QStringLiteral(R"([#*0-9]\x{FE0F}?\x{20E3}|)");
            if (QRegularExpression(properties).isValid()) return keycap + properties;

            // Older PCRE2 cannot compile these properties. Use their Unicode 16.0 union.
            return keycap + QStringLiteral(
                R"([\x{A9}\x{AE}\x{203C}\x{2049}\x{2122})"
                R"(\x{2139}\x{2194}-\x{2199}\x{21A9}-\x{21AA}\x{231A}-\x{231B}\x{2328})"
                R"(\x{2388}\x{23CF}\x{23E9}-\x{23F3}\x{23F8}-\x{23FA}\x{24C2})"
                R"(\x{25AA}-\x{25AB}\x{25B6}\x{25C0}\x{25FB}-\x{25FE}\x{2600}-\x{2605})"
                R"(\x{2607}-\x{2612}\x{2614}-\x{2685}\x{2690}-\x{2705}\x{2708}-\x{2712}\x{2714})"
                R"(\x{2716}\x{271D}\x{2721}\x{2728}\x{2733}-\x{2734})"
                R"(\x{2744}\x{2747}\x{274C}\x{274E}\x{2753}-\x{2755})"
                R"(\x{2757}\x{2763}-\x{2767}\x{2795}-\x{2797}\x{27A1}\x{27B0})"
                R"(\x{27BF}\x{2934}-\x{2935}\x{2B05}-\x{2B07}\x{2B1B}-\x{2B1C}\x{2B50})"
                R"(\x{2B55}\x{3030}\x{303D}\x{3297}\x{3299})"
                R"(\x{1F000}-\x{1F0FF}\x{1F10D}-\x{1F10F}\x{1F12F}\x{1F16C}-\x{1F171}\x{1F17E}-\x{1F17F})"
                R"(\x{1F18E}\x{1F191}-\x{1F19A}\x{1F1AD}-\x{1F1FF}\x{1F201}-\x{1F20F}\x{1F21A})"
                R"(\x{1F22F}\x{1F232}-\x{1F23A}\x{1F23C}-\x{1F23F}\x{1F249}-\x{1F53D}\x{1F546}-\x{1F64F})"
                R"(\x{1F680}-\x{1F6FF}\x{1F774}-\x{1F77F}\x{1F7D5}-\x{1F7FF}\x{1F80C}-\x{1F80F}\x{1F848}-\x{1F84F})"
                R"(\x{1F85A}-\x{1F85F}\x{1F888}-\x{1F88F}\x{1F8AE}-\x{1F8FF}\x{1F90C}-\x{1F93A}\x{1F93C}-\x{1F945})"
                R"(\x{1F947}-\x{1FAFF}\x{1FC00}-\x{1FFFD}])");
        }();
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
