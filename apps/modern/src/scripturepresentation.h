#pragma once

#include <QColor>
#include <QFont>
#include <QHash>
#include <QList>
#include <QString>
#include <QTextBrowser>

class QSettings;
class ScriptureReader final : public QTextBrowser {
public:
    using QTextBrowser::QTextBrowser;
    void setComfortableWidth(bool enabled);
    void updateReadingMargins();
protected:
    void resizeEvent(QResizeEvent *event) override;
private:
    bool comfortableWidth = false;
};

enum class ScriptureSurface { Ivory, Parchment, Charcoal, Candlelight };

struct ScriptureTypography {
    QFont font;
    int spacing = 140;
    bool versePerLine = true;
};

void setEditorialMarksFallback(QTextBrowser &browser, bool enabled);
void styleScriptureBrowser(QTextBrowser &browser);
ScriptureSurface modernScriptureSurface(const QSettings &settings);
void setScriptureSurface(QTextBrowser &browser, ScriptureSurface surface);
QList<int> renderScripture(QTextBrowser &browser, const ScriptureTypography &type,
                           const QString &edition, const QList<QPair<QString, QString>> &verses,
                           const QHash<QString, QColor> &highlights, bool rightToLeft = false);
