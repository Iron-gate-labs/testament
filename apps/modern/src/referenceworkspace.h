#pragma once
#include "personalstore.h"
#include "referenceworks.h"
#include "scriptureengine.h"
#include <QWidget>
#include <functional>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;

class ReferenceWorkspace : public QWidget {
public:
    ReferenceWorkspace(QString path, QWidget *parent);
    void setModule(const QString &module);
    void lookup(const QString &word);
    bool openArticle(const QString &id);
    std::function<void(const QString &, int)> openChapter;
    std::function<void(const QString &)> openCitation;
    std::function<void(const ResearchReference &)> saveResearch;
private:
    QString database, module, currentDatabase;
    QLabel *provenance;
    QComboBox *edition;
    QLineEdit *search;
    QListWidget *list, *references;
    QPlainTextEdit *body;
    QPushButton *back, *next, *jump, *save;
    int page = 0;
    ReferenceArticle selected;
    QString databaseFor(const QString &name) const;
    void refresh();
    void showArticle(const ReferenceArticle &article);
};
