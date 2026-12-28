#pragma once

#include "scriptureengine.h"
#include "scripturepresentation.h"
#include <QColor>
#include <QHash>
#include <QWidget>
#include <functional>

class QComboBox;
class QLabel;
class QMenu;
class QCheckBox;
class QScrollBar;
class QTextBrowser;

// Displays the existing primary reader beside an independent comparison column.
class ParallelWorkspace : public QWidget {
public:
    ParallelWorkspace(ScriptureEngine &engine, QTextBrowser *primary, QWidget *parent);
    QComboBox *comparisonSelector() const { return translation; }
    void setParallel(bool enabled);
    int comparisonPosition() const;
    void restorePosition(int primaryPosition, int secondaryPosition, const QString &edition);
    void refreshEditions() { primaryId.clear(); }
    void beginChapterUpdate() { updating = true; }
    void showChapter(const ScriptureChapter &chapter, const QString &primaryTranslation,
                     const ScriptureTypography &type);
    std::function<QHash<QString, QColor>(const QString &, const ScriptureChapter &)> chapterHighlights;
    std::function<void(QMenu &, const QString &, const ScriptureChapter &,
                       const QPair<QString, QString> &)> verseActions;

private:
    ScriptureEngine &engine;
    QComboBox *translation;
    QLabel *limitation;
    QTextBrowser *comparison, *primaryReader;
    QCheckBox *linked;
    bool updating = false, syncing = false;
    ScriptureTypography typography;
    void syncScroll(QScrollBar *from, QScrollBar *to);
    QWidget *rightColumn;
    ScriptureChapter chapter{};
    QString primaryId;
    QList<QPair<QString, QString>> verses;
    QList<int> verseStarts;
    void render();
};
