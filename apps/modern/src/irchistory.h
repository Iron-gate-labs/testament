#pragma once
#include <QList>
#include <QPair>
#include <QSqlDatabase>
#include <QString>

class IrcHistory {
public:
    IrcHistory() = default;
    ~IrcHistory();
    bool open();
    QList<QPair<QString,QString>> recent(const QString &network);
    void append(const QString &network, const QString &room, const QString &line);
private:
    QSqlDatabase db;
};
