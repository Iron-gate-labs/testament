#pragma once

#include "feedreader.h"
#include "scriptureengine.h"
#include <QWidget>
#include <functional>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;

class FeedWorkspace : public QWidget {
public:
    FeedWorkspace(ScriptureEngine &engine, QWidget *parent, bool podcastsOnly=false);
    std::function<void(const QUrl &)> queueEnclosure;
    std::function<void(const QString &, const ScriptureReference &)> savePassage;
    std::function<void(const QString &, const ScriptureReference &)> openPassage;
private:
    void editFeed(bool adding);
    void populate(const QString &selected = {});
    void displayArticle();
    void persist();
    QString feedId() const;
    int selectedIndex() const;
    ScriptureEngine &engine;
    FeedReader reader;
    bool podcasts;
    QComboBox *feeds;
    QLineEdit *search;
    QListWidget *list;
    QLabel *status, *metadata;
    QPlainTextEdit *summary, *preview;
    QPushButton *mark, *favorite, *browser, *enclosure, *save, *open;
    QList<FeedArticle> articles;
    QString refreshingId, refreshingUrl;
    ScriptureReference reference;
    QString previewEdition;
};
