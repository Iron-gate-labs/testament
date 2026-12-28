#pragma once
#include "personalstore.h"

#include "scriptureengine.h"
#include "sourcedconnections.h"
#include <QWidget>
#include <functional>

class QComboBox;
class QGraphicsScene;
class QGraphicsView;
class QLabel;
class QListWidget;
class QPlainTextEdit;
class QSpinBox;
class QPushButton;

class SourcedConnectionsWorkspace : public QWidget {
public:
    SourcedConnectionsWorkspace(ScriptureEngine &engine, QString database, QWidget *parent);
    bool openRelationship(const QString &id);
    void setChapter(const QString &bookCode, int chapter, const QString &edition = {}, const QString &verseLabel = {});
    std::function<void(const QString &, int, const QString &)> openChapter;
    std::function<void(const ResearchReference &)> saveResearch;
private:
    QString database, edition;
    ScriptureEngine &scripture;
    QList<ScriptureChapter> books;
    QComboBox *book, *direction, *testament, *targetBook;
    QSpinBox *chapter, *verse;
    QLabel *status;
    QListWidget *rows;
    QPlainTextEdit *detail;
    QPushButton *jump, *follow;
    SourcedResults results;
    int minimumVotes=0;
    bool resultIncoming = false;
    QGraphicsScene *graph;
    QGraphicsView *graphView;
    int rootRows = 0, branchRow = -1;
    void populateGraph();
    void expandBranch();
    void collapseBranch();
    void refresh();
    QString relatedReference(int row) const;
};
