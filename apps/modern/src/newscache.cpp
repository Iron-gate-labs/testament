#include "newscache.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlQuery>
#include <QUuid>

NewsCache::NewsCache(const QString &path) {
    if (QFileInfo(path).isSymLink() || !QDir().mkpath(QFileInfo(path).absolutePath())) return;
    db=QSqlDatabase::addDatabase("QSQLITE",QUuid::createUuid().toString());
    db.setDatabaseName(path);
    if (!db.open()) return;
    if (!QFile::setPermissions(path,QFileDevice::ReadOwner|QFileDevice::WriteOwner)) { db.close(); return; }
    QSqlQuery query(db);
    query.exec("CREATE TABLE IF NOT EXISTS groups (id TEXT PRIMARY KEY, refreshed TEXT NOT NULL)");
    query.exec("CREATE TABLE IF NOT EXISTS headers (group_id TEXT NOT NULL, number TEXT NOT NULL,"
               " subject TEXT, author TEXT, date TEXT, message_id TEXT, refs TEXT, PRIMARY KEY(group_id,number))");
    query.exec("CREATE TABLE IF NOT EXISTS raw_articles (id TEXT PRIMARY KEY, raw BLOB NOT NULL, saved TEXT NOT NULL)");
    query.exec("CREATE TABLE IF NOT EXISTS bodies (id TEXT PRIMARY KEY, body TEXT NOT NULL, saved TEXT NOT NULL)");
}

NewsCache::~NewsCache() {
    const auto name=db.connectionName();
    db=QSqlDatabase();
    if (!name.isEmpty()) QSqlDatabase::removeDatabase(name);
}

QList<NewsHeader> NewsCache::headers(const QString &group) const {
    if (!db.isOpen()) return {};
    QSqlQuery query(db);
    query.prepare("SELECT number,subject,author,date,message_id,refs FROM headers WHERE group_id=? LIMIT 200");
    query.addBindValue(group);
    QList<NewsHeader> rows;
    if (query.exec()) while (query.next())
        rows.append({query.value(0).toString().toULongLong(),query.value(1).toString(),
                     query.value(2).toString(),query.value(3).toString(),query.value(4).toString(),
                     query.value(5).toString().split(' ',Qt::SkipEmptyParts)});
    return rows;
}

void NewsCache::setHeaders(const QString &group,const QList<NewsHeader> &headers) {
    if (!db.isOpen() || !db.transaction()) return;
    QSqlQuery query(db);
    query.prepare("INSERT OR REPLACE INTO groups VALUES (?,?)");
    query.addBindValue(group);
    query.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    bool ok=query.exec();
    query.prepare("DELETE FROM headers WHERE group_id=?");
    query.addBindValue(group);
    ok=ok && query.exec();
    query.prepare("INSERT OR REPLACE INTO headers VALUES (?,?,?,?,?,?,?)");
    for (const auto &header : headers) {
        query.bindValue(0,group);
        query.bindValue(1,QString::number(header.number));
        query.bindValue(2,header.subject);
        query.bindValue(3,header.author);
        query.bindValue(4,header.date);
        query.bindValue(5,header.id);
        query.bindValue(6,header.references.join(' '));
        ok=ok && query.exec();
    }
    ok=ok && query.exec("DELETE FROM groups WHERE id NOT IN (SELECT id FROM groups ORDER BY refreshed DESC LIMIT 24)")
        && query.exec("DELETE FROM headers WHERE group_id NOT IN (SELECT id FROM groups)");
    if (!ok || !db.commit()) db.rollback();
}

std::optional<QString> NewsCache::body(const QString &id) const {
    if (!db.isOpen() || id.isEmpty()) return {};
    QSqlQuery query(db);
    query.prepare("SELECT body FROM bodies WHERE id=?");
    query.addBindValue(id);
    if (query.exec() && query.next()) return query.value(0).toString();
    return {};
}

void NewsCache::setBody(const QString &id,const QString &text) {
    if (!db.isOpen() || id.isEmpty() || text.toUtf8().size()>512*1024 || !db.transaction()) return;
    QSqlQuery query(db);
    query.prepare("INSERT OR REPLACE INTO bodies VALUES (?,?,?)");
    query.addBindValue(id);
    query.addBindValue(text);
    query.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    if (!query.exec() ||
        !query.exec("DELETE FROM bodies WHERE id NOT IN (SELECT id FROM bodies ORDER BY saved DESC LIMIT 48)") ||
        !db.commit()) db.rollback();
}

QString NewsCache::lastRefresh(const QString &group) const {
    if (!db.isOpen()) return {};
    QSqlQuery query(db);
    query.prepare("SELECT refreshed FROM groups WHERE id=?");
    query.addBindValue(group);
    return query.exec() && query.next() ? query.value(0).toString() : QString{};
}


QByteArray NewsCache::rawArticle(const QString &id) const {
    if (!db.isOpen() || id.isEmpty()) return {};
    QSqlQuery query(db);
    query.prepare("SELECT raw FROM raw_articles WHERE id=?");
    query.addBindValue(id);
    return query.exec() && query.next() ? query.value(0).toByteArray() : QByteArray{};
}

void NewsCache::setRawArticle(const QString &id, const QByteArray &raw) {
    if (!db.isOpen() || id.isEmpty() || raw.isEmpty() || raw.size() > 1024 * 1024 || !db.transaction()) return;
    QSqlQuery query(db);
    query.prepare("INSERT OR REPLACE INTO raw_articles VALUES(?,?,?)");
    query.addBindValue(id);
    query.addBindValue(raw);
    query.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    if (!query.exec() ||
        !query.exec("DELETE FROM raw_articles WHERE id NOT IN "
                    "(SELECT id FROM raw_articles ORDER BY saved DESC LIMIT 16)") || !db.commit()) db.rollback();
}
