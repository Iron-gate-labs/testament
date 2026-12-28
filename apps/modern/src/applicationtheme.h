#pragma once
#include <QColor>
#include <QList>
#include <QString>

enum class ApplicationTheme { Illuminated, Cathedral, Scriptorium, Midnight };
struct ThemeChoice { ApplicationTheme theme; QString id, title; };
struct MenuTheme { QColor focused, current, background, marker, text, heading, branch; };

QList<ThemeChoice> applicationThemes();
ApplicationTheme selectedApplicationTheme();
QString applicationThemeSheet(ApplicationTheme theme);
MenuTheme applicationMenuTheme(ApplicationTheme theme);
void applyApplicationTheme(ApplicationTheme theme);
