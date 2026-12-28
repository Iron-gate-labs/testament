#include "atlasdatabase.h"

#include <QDir>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

namespace {
AtlasSummary migrateAndInspect(QSqlDatabase &db) {
    QSqlQuery q(db);
    auto version = [&](const QString &pragma) {
        if (!q.exec(pragma) || !q.next()) return -1;
        const int value = q.value(0).toInt();
        q.finish();
        return value;
    };
    auto sqlError = [&] { return AtlasSummary{0, q.lastError().text()}; };
    if (!q.exec("PRAGMA foreign_keys=ON") || !q.exec("BEGIN IMMEDIATE")) return sqlError();
    const int revision = version("PRAGMA user_version");
    const int appId = version("PRAGMA application_id");
    if (revision == 0 && appId == 0) {
        if (!q.exec("SELECT count(*) FROM sqlite_master WHERE name NOT LIKE 'sqlite_%'")) return sqlError();
        if (!q.next() || q.value(0).toInt() != 0) return {0, "Expected an empty Atlas database."};
        q.finish();
        if (!q.exec("CREATE TABLE sources(id TEXT PRIMARY KEY, attribution TEXT NOT NULL, "
                    "dataset_version TEXT NOT NULL, license TEXT NOT NULL, source_url TEXT NOT NULL)") ||
            !q.exec("CREATE TABLE places(id TEXT PRIMARY KEY, name TEXT NOT NULL, period TEXT NOT NULL, "
                    "latitude REAL CHECK(latitude BETWEEN -90 AND 90), "
                    "longitude REAL CHECK(longitude BETWEEN -180 AND 180), "
                    "source_id TEXT NOT NULL REFERENCES sources(id), certainty TEXT NOT NULL "
                    "CHECK(certainty IN ('established','approximate','proposed','unknown')), "
                    "disputed INTEGER NOT NULL CHECK(disputed IN (0,1)), "
                    "CHECK((latitude IS NULL)=(longitude IS NULL)))") ||
            !q.exec("CREATE TABLE alternate_names(place_id TEXT NOT NULL REFERENCES places(id),"
                    "name TEXT NOT NULL, language TEXT NOT NULL, PRIMARY KEY(place_id,name,language))") ||
            !q.exec("CREATE TABLE scripture_refs(place_id TEXT NOT NULL REFERENCES places(id), "
                    "translation TEXT NOT NULL, book TEXT NOT NULL, chapter INTEGER NOT NULL CHECK(chapter>0), "
                    "start_label TEXT NOT NULL,end_label TEXT NOT NULL, "
                    "PRIMARY KEY(place_id,translation,book,chapter,start_label,end_label))") ||
            !q.exec("PRAGMA application_id=1414746163") || !q.exec("PRAGMA user_version=1")) return sqlError();
    } else if (revision != 1 || appId != 1414746163) {
        return {0, "Unrecognized Atlas database version or application ID."};
    }
    if (!q.exec("COMMIT") || !q.exec("SELECT count(*) FROM places") || !q.next()) return sqlError();
    return {q.value(0).toInt(), {}};
}
}

AtlasSummary inspectAtlas(const QString &path) {
    if (path.isEmpty() || !QDir().mkpath(QFileInfo(path).absolutePath()))
        return {0, "Cannot create the Atlas database directory."};
    const auto name = QUuid::createUuid().toString();
    AtlasSummary result;
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", name);
        db.setDatabaseName(path);
        db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=3000");
        result = db.open() ? migrateAndInspect(db) : AtlasSummary{0, db.lastError().text()};
        if (!result.error.isEmpty()) db.rollback();
    }
    QSqlDatabase::removeDatabase(name);
    return result;
}
