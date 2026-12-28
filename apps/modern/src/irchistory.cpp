#include "irchistory.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QUuid>

bool IrcHistory::open() {
    if (db.isOpen()) return true;
    const auto directory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/fellowship";
    const auto file = directory + "/irc.sqlite";
    if (QFileInfo(file).isSymLink() || !QDir().mkpath(directory) ||
        !QFile::setPermissions(directory, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner)) return false;
    if (!db.isValid()) {
        db = QSqlDatabase::addDatabase("QSQLITE", QUuid::createUuid().toString());
        db.setDatabaseName(file);
        db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=1000");
    }
    if (!db.open() || !QFile::setPermissions(file, QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
        db.close();
        return false;
    }
    QSqlQuery query(db);
    if (query.exec("CREATE TABLE IF NOT EXISTS irc_messages "
                   "(id INTEGER PRIMARY KEY, network TEXT NOT NULL, room TEXT NOT NULL, line TEXT NOT NULL)") &&
        query.exec("CREATE INDEX IF NOT EXISTS irc_network ON irc_messages(network,id)")) return true;
    db.close();
    return false;
}

IrcHistory::~IrcHistory() {
    const auto name = db.connectionName();
    db = {};
    if (!name.isEmpty()) QSqlDatabase::removeDatabase(name);
}

QList<QPair<QString,QString>> IrcHistory::recent(const QString &network) {
    QList<QPair<QString,QString>> rows;
    if (network.isEmpty() || !open()) return rows;
    QSqlQuery query(db);
    query.prepare("SELECT room,line FROM (SELECT id,room,line FROM irc_messages WHERE network=? "
                  "ORDER BY id DESC LIMIT 1600) ORDER BY id ASC");
    query.addBindValue(network);
    if (query.exec()) while (query.next()) rows.append({query.value(0).toString(), query.value(1).toString()});
    return rows;
}

void IrcHistory::append(const QString &network, const QString &room, const QString &line) {
    if (network.isEmpty() || !db.isOpen() || !db.transaction()) return;
    QSqlQuery query(db);
    query.prepare("INSERT INTO irc_messages(network,room,line) VALUES(?,?,?)");
    query.addBindValue(network);
    query.addBindValue(room);
    query.addBindValue(line);
    if (query.exec()) {
        query.prepare("DELETE FROM irc_messages WHERE network=? AND id < "
                      "(SELECT id FROM irc_messages WHERE network=? ORDER BY id DESC LIMIT 1 OFFSET 1999)");
        query.addBindValue(network);
        query.addBindValue(network);
        if (query.exec() && db.commit()) return;
    }
    db.rollback();
}
