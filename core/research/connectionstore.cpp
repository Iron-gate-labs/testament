#include "connectionstore.h"

#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

namespace {
constexpr int applicationId = 1414746162;

QList<QVariant> fields(const StudyPassage &p) {
    return {p.translation, p.book, p.chapter, p.firstVerse.isNull() ? QString("") : p.firstVerse,
            p.lastVerse.isNull() ? QString("") : p.lastVerse, p.endChapter ? p.endChapter : p.chapter};
}

StudyPassage passage(const QSqlQuery &query, int column) {
    return {query.value(column).toString(), query.value(column + 1).toString(),
            query.value(column + 2).toInt(), query.value(column + 3).toString(),
            query.value(column + 4).toString(), query.value(column + 5).toInt()};
}
}

ConnectionStore::~ConnectionStore() { close(); }

void ConnectionStore::close() {
    const auto name = db.connectionName();
    db.close();
    db = {};
    if (!name.isEmpty()) QSqlDatabase::removeDatabase(name);
}

QStringList ConnectionStore::categories() {
    return {"Direct quotation", "Explicit textual reference", "Prophecy and proposed fulfillment",
            "Typology", "Thematic relationship", "Historical relationship", "Traditional interpretation",
            "User-created connection"};
}

bool ConnectionStore::open(const QString &path) {
    close();
    message.clear();
    if (path.isEmpty() || !QDir().mkpath(QFileInfo(path).absolutePath())) {
        message = "Cannot create the Connections database directory.";
        return false;
    }
    db = QSqlDatabase::addDatabase("QSQLITE", QUuid::createUuid().toString());
    db.setDatabaseName(path);
    db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=3000");
    if (!db.open()) {
        message = db.lastError().text();
        close();
        return false;
    }
    auto migrate = [this] {
        QSqlQuery q(db);
        auto exec = [&](const QString &statement) {
            if (q.exec(statement)) return true;
            message = q.lastError().text();
            return false;
        };
        if (!exec("BEGIN IMMEDIATE") || !exec("PRAGMA user_version") || !q.next()) return false;
        const auto version = q.value(0).toInt();
        q.finish();
        if (version == 1) {
            if (!exec("PRAGMA application_id") || !q.next() || q.value(0).toInt() != applicationId)
                return false;
            q.finish();
            return exec("COMMIT");
        }
        if (version != 0 || !exec("SELECT count(*) FROM sqlite_master WHERE name NOT LIKE 'sqlite_%'") ||
            !q.next() || q.value(0).toInt() != 0) return false;
        q.finish();
        return exec("CREATE TABLE connections(id INTEGER PRIMARY KEY,"
                    "s_translation TEXT NOT NULL CHECK(s_translation<>''),s_book TEXT NOT NULL CHECK(s_book<>''),"
                    "s_chapter INTEGER NOT NULL CHECK(s_chapter>0),s_start TEXT NOT NULL,s_end TEXT NOT NULL,"
                    "s_end_chapter INTEGER NOT NULL CHECK(s_end_chapter>=s_chapter),"
                    "t_translation TEXT NOT NULL CHECK(t_translation<>''),t_book TEXT NOT NULL CHECK(t_book<>''),"
                    "t_chapter INTEGER NOT NULL CHECK(t_chapter>0),t_start TEXT NOT NULL,t_end TEXT NOT NULL,"
                    "t_end_chapter INTEGER NOT NULL CHECK(t_end_chapter>=t_chapter),"
                    "category TEXT NOT NULL,attribution TEXT NOT NULL,evidence TEXT NOT NULL,editorial_notes TEXT NOT NULL,"
                    "verification TEXT NOT NULL,dataset_version TEXT NOT NULL,license TEXT NOT NULL,"
                    "created TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP)") &&
               exec("CREATE INDEX by_source ON connections(s_translation,s_book,s_chapter,s_start)") &&
               exec("PRAGMA user_version=1") &&
               exec("PRAGMA application_id=" + QString::number(applicationId)) && exec("COMMIT");
    };
    if (migrate()) return true;
    if (message.isEmpty()) message = "Unrecognized Connections database version or layout.";
    db.rollback();
    close();
    return false;
}

bool ConnectionStore::addPersonal(const StudyPassage &source, const StudyPassage &target, const QString &notes) {
    return executeBatch({{source, target, "User-created connection", "Personal interpretation",
                         "", notes, "Personal • Unverified", "", "Private user content"}});
}

bool ConnectionStore::addSourced(const QList<PassageConnection> &entries) {
    if (entries.size() > 10000) {
        message = "Import batch contains more than 10,000 records.";
        return false;
    }
    const auto types = categories();
    for (const auto &entry : entries) {
        if (!types.contains(entry.category) || entry.category == types.last() ||
            entry.attribution.trimmed().isEmpty() || entry.license.trimmed().isEmpty() ||
            entry.verification.trimmed().isEmpty() || entry.datasetVersion.trimmed().isEmpty()) {
            message = "Sourced connections require a category, attribution, review status, dataset version and license.";
            return false;
        }
    }
    return executeBatch(entries);
}

bool ConnectionStore::executeBatch(const QList<PassageConnection> &entries) {
    if (!db.isOpen() || !db.transaction()) return false;
    QSqlQuery q(db);
    q.prepare("INSERT INTO connections(s_translation,s_book,s_chapter,s_start,s_end,s_end_chapter,"
              "t_translation,t_book,t_chapter,t_start,t_end,t_end_chapter,"
              "category,attribution,evidence,editorial_notes,verification,dataset_version,license)"
              " VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
    for (const auto &entry : entries) {
        auto values = fields(entry.source) + fields(entry.target);
        for (auto value : {entry.category, entry.attribution, entry.evidence, entry.editorialNotes,
                           entry.verification, entry.datasetVersion, entry.license})
            values.append(value.isNull() ? QString("") : value);
        for (int i = 0; i < values.size(); ++i) q.bindValue(i, values.at(i));
        if (!q.exec()) {
            message = q.lastError().text();
            db.rollback();
            return false;
        }
    }
    if (db.commit()) return true;
    message = db.lastError().text();
    db.rollback();
    return false;
}

QList<PassageConnection> ConnectionStore::related(const StudyPassage &source) {
    QList<PassageConnection> result;
    if (!db.isOpen()) return result;
    QSqlQuery q(db);
    q.prepare("SELECT s_translation,s_book,s_chapter,s_start,s_end,s_end_chapter,"
              "t_translation,t_book,t_chapter,t_start,t_end,t_end_chapter,"
              "category,attribution,evidence,editorial_notes,verification,dataset_version,license "
              "FROM connections WHERE s_translation=? AND s_book=? AND s_chapter=? "
              "AND (?='' OR s_start='' OR s_start=?) ORDER BY id DESC LIMIT 500");
    q.addBindValue(source.translation);
    q.addBindValue(source.book);
    q.addBindValue(source.chapter);
    const auto verse = source.firstVerse.isNull() ? QString("") : source.firstVerse;
    q.addBindValue(verse);
    q.addBindValue(verse);
    if (!q.exec()) {
        message = q.lastError().text();
        return result;
    }
    while (q.next())
        result.append({passage(q, 0), passage(q, 6), q.value(12).toString(), q.value(13).toString(),
                       q.value(14).toString(), q.value(15).toString(), q.value(16).toString(),
                       q.value(17).toString(), q.value(18).toString()});
    return result;
}
