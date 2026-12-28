#pragma once

#include "search.h"
#include <QWidget>
#include <functional>
#include <future>

struct LibraryTextResults;
class QComboBox;
class QLabel;
class QPushButton;
class QTextBrowser;
class QTimer;

class SearchWorkspace : public QWidget {
public:
    SearchWorkspace(const QString &path, QWidget *parent);
    void focusQuery();
    bool busy() const { return pending.valid(); }
    void setScriptureDatabase(const QString &path);
    std::function<void(const SearchHit &)> openHit;
    std::function<void(const QString &)> searched;
    std::function<LibraryTextResults(const QString &)> searchLibrary;
    std::function<void(const QString &)> openLibraryText;

private:
    QString databasePath;
    QComboBox *input, *translation, *testament, *book, *order;
    QPushButton *submit, *back, *forward;
    QLabel *status;
    QTextBrowser *results;
    QTimer *poll;
    SearchRequest request;
    SearchPage page;
    std::future<SearchPage> pending;
    void load(int number);
    void showResults();
};
