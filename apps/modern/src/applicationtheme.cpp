#include "applicationtheme.h"
#include <QApplication>
#include <QFile>
#include <QHash>
#include <QPalette>
#include <QRegularExpression>
#include <QSettings>

QList<ThemeChoice> applicationThemes() {
    return {{ApplicationTheme::Illuminated, "illuminated", "Ornate Cathedral"},
            {ApplicationTheme::Cathedral, "cathedral", "Modern Cathedral"},
            {ApplicationTheme::Scriptorium, "scriptorium", "Scriptorium"},
            {ApplicationTheme::Midnight, "midnight", "Midnight Abbey"}};
}

ApplicationTheme selectedApplicationTheme() {
    const auto selected = QSettings().value("appearance/theme").toString();
    for (const auto &choice : applicationThemes()) if (choice.id == selected) return choice.theme;
    return ApplicationTheme::Illuminated;
}

namespace {
QHash<QString, QString> replacements(ApplicationTheme theme) {
    if (theme == ApplicationTheme::Scriptorium) return {
        {"#121418","#e4d5b9"},{"#1c1f24","#f8f0dc"},{"#f1efe8","#2b2119"},{"#515761","#938060"},
        {"#f4c542","#67481d"},{"#272b31","#ede0c5"},{"#343941","#e2d1ad"},{"#a1a6af","#635747"},
        {"#76551b","#c6a474"},{"#ffe17a","#503711"},{"#fff0a0","#5e4019"},{"#20242a","#e3d8c0"},
        {"#3b4149","#aa9879"},{"#69717d","#90795c"},{"#fff4d1","#241a13"},{"#e5e3db","#362820"},
        {"#221e19","#f5e9cf"},{"#756246","#90734f"},{"#e7bf69","#725022"},{"#f0cb7c","#684719"},
        {"#f4e9d4","#322418"},{"#a58652","#957745"},{"#3b3022","#e5d0a9"}};
    if (theme == ApplicationTheme::Midnight) return {
        {"#121418","#101725"},{"#1c1f24","#182337"},{"#f1efe8","#ecf0f6"},{"#515761","#53657d"},
        {"#f4c542","#ddc388"},{"#272b31","#233149"},{"#343941","#2b3e58"},{"#a1a6af","#b1bfd1"},
        {"#76551b","#45516b"},{"#ffe17a","#ead7a7"},{"#fff0a0","#f1db9f"},{"#20242a","#1b2739"},
        {"#3b4149","#3c4c65"},{"#69717d","#697f9b"},{"#fff4d1","#fff1d2"},{"#e5e3db","#dbe4ee"},
        {"#221e19","#202a40"},{"#756246","#61728e"},{"#e7bf69","#d6ba7c"},{"#f0cb7c","#e4c88f"},
        {"#f4e9d4","#e9edf4"},{"#a58652","#a9946e"},{"#3b3022","#354360"}};
    return {};
}
}

QString applicationThemeSheet(ApplicationTheme theme) {
    QFile source(":/testament-artwork/modern.qss");
    if (!source.open(QIODevice::ReadOnly)) return {};
    const auto original = QString::fromUtf8(source.readAll());
    if (theme == ApplicationTheme::Illuminated) {
        QFile cathedral(":/testament-cathedral/illuminated.qss");
        if (cathedral.open(QIODevice::ReadOnly))
            return original + '\n' + QString::fromUtf8(cathedral.readAll());
        return original;
    }
    const auto colors = replacements(theme);
    if (colors.isEmpty()) return original;
    static const QRegularExpression color("#[0-9A-Fa-f]{6}(?![0-9A-Fa-f])");
    auto tokens = color.globalMatch(original);
    QString result;
    qsizetype end = 0;
    while (tokens.hasNext()) {
        const auto match = tokens.next();
        result += original.mid(end, match.capturedStart() - end);
        result += colors.value(match.captured().toLower(), match.captured());
        end = match.capturedEnd();
    }
    result += original.mid(end);
    return result;
}

MenuTheme applicationMenuTheme(ApplicationTheme theme) {
    if (theme == ApplicationTheme::Illuminated)
        return {QColor("#764317"),QColor("#513416"),QColor("#28180f"),QColor("#f9c977"),
                QColor("#fae8bf"),QColor("#ffda8c"),QColor("#c69352")};
    if (theme == ApplicationTheme::Scriptorium)
        return {QColor("#c6a474"),QColor("#dfc99f"),QColor("#ede0c5"),QColor("#725022"),
                QColor("#2b2119"),QColor("#503711"),QColor("#725022")};
    if (theme == ApplicationTheme::Midnight)
        return {QColor("#45516b"),QColor("#354360"),QColor("#233149"),QColor("#d6ba7c"),
                QColor("#ecf0f6"),QColor("#ead7a7"),QColor("#b1bfd1")};
    return {QColor("#76551b"),QColor("#443829"),QColor("#272b31"),QColor("#e8b85e"),
            QColor("#e6dfd2"),QColor("#ffd384"),QColor("#b29462")};
}

void applyApplicationTheme(ApplicationTheme theme) {
    const auto sheet = applicationThemeSheet(theme);
    if (sheet.isEmpty() || qApp->styleSheet() == sheet) return;
    static const auto originalPalette = qApp->palette();
    auto palette = originalPalette;
    if (theme == ApplicationTheme::Illuminated) {
        palette.setColor(QPalette::Window, QColor("#2a190f"));
        palette.setColor(QPalette::WindowText, QColor("#f8e8c6"));
        palette.setColor(QPalette::Base, QColor("#f3ddb4"));
        palette.setColor(QPalette::Text, QColor("#2f1a10"));
        palette.setColor(QPalette::AlternateBase, QColor("#e9d0a6"));
        palette.setColor(QPalette::Button, QColor("#352116"));
        palette.setColor(QPalette::ButtonText, QColor("#f8e8c6"));
        palette.setColor(QPalette::Highlight, QColor("#8b4c16"));
        palette.setColor(QPalette::HighlightedText, QColor("#fff8dc"));
        palette.setColor(QPalette::Link, QColor("#674815"));
        palette.setColor(QPalette::Disabled, QPalette::ButtonText, QColor("#c3ab88"));
    } else if (theme != ApplicationTheme::Cathedral) {
        const auto colors = replacements(theme);
        const auto tint = [&colors](const char *value) { return QColor(colors.value(value)); };
        for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::ToolTipText})
            palette.setColor(role, tint("#f1efe8"));
        palette.setColor(QPalette::Window, tint("#121418"));
        palette.setColor(QPalette::Base, tint("#1c1f24"));
        palette.setColor(QPalette::AlternateBase, tint("#272b31"));
        palette.setColor(QPalette::Button, tint("#272b31"));
        palette.setColor(QPalette::ToolTipBase, tint("#272b31"));
        palette.setColor(QPalette::Highlight, tint("#76551b"));
        palette.setColor(QPalette::HighlightedText, tint("#f1efe8"));
        palette.setColor(QPalette::Link, tint("#f4c542"));
        for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
            palette.setColor(QPalette::Disabled, role, tint("#a1a6af"));
    }
    qApp->setPalette(palette);
    qApp->setStyleSheet(sheet);
}
