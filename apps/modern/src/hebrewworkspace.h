#pragma once
#include "hebrewtext.h"
#include <QWidget>
#include <functional>

class QComboBox;
class QTextBrowser;
class QLabel;
class QPushButton;

class HebrewWorkspace : public QWidget {
public:
    explicit HebrewWorkspace(const QString &path, QWidget *parent);
    bool available() const { return !verses.isEmpty(); }
    void selectBook(const QString &osis);
    void selectChapter(int chapter);
    void selectVerse(const QString &label);
    std::function<void(const QString &)> openLexical;
private:
    QList<HebrewVerse> verses;
    QString sourceDirectory;
    QComboBox *books;
    QComboBox *chapters;
    QTextBrowser *text;
    QLabel *detail;
    QPushButton *lookUp;
    QHash<QString, HebrewToken> displayed;
    QString selectedStrong;
    void loadBook();
    void render();
};
