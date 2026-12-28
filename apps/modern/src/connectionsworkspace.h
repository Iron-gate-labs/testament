#pragma once

#include "connectionstore.h"
#include "scriptureengine.h"
#include <QWidget>
#include <functional>

class QLabel;
class QListWidget;
class QPlainTextEdit;
class QPushButton;

class ConnectionsWorkspace : public QWidget {
public:
    ConnectionsWorkspace(ScriptureEngine &engine, const QString &path, QWidget *parent);
    void setPassage(const StudyPassage &passage);
    std::function<QString(const StudyPassage &)> citation;
    std::function<void(const StudyPassage &)> openPassage;
    std::function<void(const PassageConnection &)> saveConnection;
private:
    ScriptureEngine &engine;
    ConnectionStore store;
    StudyPassage source;
    QList<PassageConnection> related;
    QLabel *heading, *status;
    QListWidget *list;
    QPlainTextEdit *details;
    QPushButton *add, *open, *compare, *save;
    void refresh();
    void create();
    void comparePassages();
    QString text(const StudyPassage &passage);
};
