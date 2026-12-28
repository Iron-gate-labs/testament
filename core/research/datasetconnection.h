#pragma once

#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

class DatasetConnection {
public:
    DatasetConnection(const QString &path, int applicationId) {
        if (!QFileInfo(path).isFile()) return;
        db = QSqlDatabase::addDatabase("QSQLITE", QUuid::createUuid().toString());
        db.setConnectOptions("QSQLITE_OPEN_READONLY");
        db.setDatabaseName(path);
        if (!db.open()) return;
        QSqlQuery query(db);
        valid = query.exec("PRAGMA application_id") && query.next() && query.value(0).toInt() == applicationId &&
                query.exec("PRAGMA user_version") && query.next() && query.value(0).toInt() == 1;
    }
    ~DatasetConnection() {
        const auto name = db.connectionName();
        db = {};
        if (!name.isEmpty()) QSqlDatabase::removeDatabase(name);
    }
    DatasetConnection(const DatasetConnection &) = delete;
    DatasetConnection &operator=(const DatasetConnection &) = delete;
    QSqlDatabase db;
    bool valid = false;
};
