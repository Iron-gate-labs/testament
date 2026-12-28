#include "personalstore.h"

#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

PersonalStore::~PersonalStore() { close(); }

void PersonalStore::close() {
    const auto name = db.connectionName();
    db.close();
    db = {};
    if (!name.isEmpty()) QSqlDatabase::removeDatabase(name);
}

bool PersonalStore::fail(const QString &reason) {
    message = reason;
    return false;
}

bool PersonalStore::open(const QString &path) {
    close();
    message.clear();
    if (path.isEmpty() || !QDir().mkpath(QFileInfo(path).absolutePath()))
        return fail("Cannot create the personal database directory.");
    db = QSqlDatabase::addDatabase("QSQLITE", QUuid::createUuid().toString());
    db.setDatabaseName(path);
    db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=3000");
    if (!db.open()) {
        fail(db.lastError().text());
        close();
        return false;
    }
    auto migrate = [this] {
        QSqlQuery query(db);
        auto execute = [&](const QString &sql) {
            return query.exec(sql) || fail(query.lastError().text());
        };
        if (!execute("PRAGMA foreign_keys=ON") || !execute("BEGIN IMMEDIATE")) return false;
        if (!execute("PRAGMA user_version") || !query.next()) return false;
        const int version = query.value(0).toInt();
        query.finish();
        const auto addConnectionKey = [&] {
            return execute("ALTER TABLE entries ADD COLUMN connection_key TEXT NOT NULL DEFAULT ''") &&
                   execute("DROP INDEX entry_key") &&
                   execute("CREATE UNIQUE INDEX entry_key ON entries"
                           "(kind,translation,book,chapter,first_verse,last_verse,end_chapter,"
                           "coalesce(collection_id,0),connection_key)") &&
                   execute("PRAGMA user_version=2");
        };
        const auto addResearch = [&] {
            return execute("CREATE TABLE research_references(collection_id INTEGER NOT NULL REFERENCES collections(id), "
                           "kind TEXT NOT NULL CHECK(length(kind) BETWEEN 1 AND 64), "
                           "resource_id TEXT NOT NULL CHECK(length(resource_id) BETWEEN 1 AND 256), "
                           "title TEXT NOT NULL CHECK(length(title) BETWEEN 1 AND 512), source TEXT NOT NULL, "
                           "created TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP, "
                           "PRIMARY KEY(collection_id,kind,resource_id))") &&
                   execute("PRAGMA user_version=3");
        };
        const auto addJournal = [&] {
            return execute("CREATE TABLE entries_v4(id INTEGER PRIMARY KEY, kind TEXT NOT NULL "
                           "CHECK(kind IN ('bookmark','favorite','highlight','note','history','collection','journal')), "
                           "translation TEXT NOT NULL CHECK(translation<>''), book TEXT NOT NULL CHECK(book<>''), "
                           "chapter INTEGER NOT NULL CHECK(chapter>0), first_verse TEXT NOT NULL, "
                           "last_verse TEXT NOT NULL, end_chapter INTEGER NOT NULL CHECK(end_chapter>=chapter), "
                           "content TEXT NOT NULL, collection_id INTEGER REFERENCES collections(id), "
                           "created TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP, "
                           "modified TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP, "
                           "connection_key TEXT NOT NULL DEFAULT '', "
                           "CHECK((kind='collection')=(collection_id IS NOT NULL)))") &&
                   execute("INSERT INTO entries_v4(id,kind,translation,book,chapter,first_verse,last_verse,end_chapter,"
                           "content,collection_id,created,modified,connection_key) "
                           "SELECT id,kind,translation,book,chapter,first_verse,last_verse,end_chapter,"
                           "content,collection_id,created,modified,connection_key FROM entries") &&
                   execute("CREATE TABLE entry_tags_v4(entry_id INTEGER NOT NULL REFERENCES entries_v4(id) ON DELETE CASCADE, "
                           "tag TEXT NOT NULL, PRIMARY KEY(entry_id,tag))") &&
                   execute("INSERT INTO entry_tags_v4 SELECT entry_id,tag FROM entry_tags") &&
                   execute("DROP TABLE entry_tags") &&
                   execute("DROP TABLE entries") &&
                   execute("ALTER TABLE entries_v4 RENAME TO entries") &&
                   execute("ALTER TABLE entry_tags_v4 RENAME TO entry_tags") &&
                   execute("CREATE UNIQUE INDEX entry_key ON entries"
                           "(kind,translation,book,chapter,first_verse,last_verse,end_chapter,coalesce(collection_id,0),connection_key)") &&
                   execute("CREATE INDEX entry_recency ON entries(kind,modified DESC)") &&
                   execute("PRAGMA user_version=4");
        };
        if (version >= 1 && version <= 4) {
            if (!execute("PRAGMA application_id") || !query.next() || query.value(0).toInt() != 1414746161)
                return fail("Unrecognized personal database.");
            query.finish();
            return (version >= 2 || addConnectionKey()) && (version >= 3 || addResearch())
                && (version >= 4 || addJournal()) && execute("COMMIT");
        }
        if (version != 0) return fail("Unsupported personal database version.");
        if (!execute("SELECT count(*) FROM sqlite_master WHERE name NOT LIKE 'sqlite_%'") ||
            !query.next() || query.value(0).toInt() != 0)
            return fail("Expected an empty personal database.");
        query.finish();
        return execute("CREATE TABLE collections(id INTEGER PRIMARY KEY, name TEXT UNIQUE NOT NULL, "
                       "created TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP)") &&
               execute("CREATE TABLE entries(id INTEGER PRIMARY KEY, kind TEXT NOT NULL "
                       "CHECK(kind IN ('bookmark','favorite','highlight','note','history','collection')), "
                       "translation TEXT NOT NULL CHECK(translation<>''), book TEXT NOT NULL CHECK(book<>''), "
                       "chapter INTEGER NOT NULL CHECK(chapter>0), first_verse TEXT NOT NULL, "
                       "last_verse TEXT NOT NULL, end_chapter INTEGER NOT NULL CHECK(end_chapter>=chapter), "
                       "content TEXT NOT NULL, collection_id INTEGER REFERENCES collections(id), "
                       "created TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP, "
                       "modified TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP, "
                       "CHECK((kind='collection')=(collection_id IS NOT NULL)))") &&
               execute("CREATE UNIQUE INDEX entry_key ON entries"
                       "(kind,translation,book,chapter,first_verse,last_verse,end_chapter,coalesce(collection_id,0))") &&
               execute("CREATE TABLE entry_tags(entry_id INTEGER NOT NULL REFERENCES entries(id) ON DELETE CASCADE, "
                       "tag TEXT NOT NULL, PRIMARY KEY(entry_id,tag))") &&
               execute("CREATE INDEX entry_recency ON entries(kind,modified DESC)") &&
               execute("PRAGMA application_id=1414746161") &&
               addConnectionKey() && addResearch() && addJournal() && execute("COMMIT");
    };
    if (migrate()) return true;
    db.rollback();
    close();
    return false;
}

bool PersonalStore::save(const StudyEntry &entry) {
    if (!ready()) return false;
    StudyEntry stored = entry;
    if (stored.kind == "journal" && stored.connectionKey.isEmpty())
        stored.connectionKey = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!stored.connectionKey.isEmpty() && stored.kind != "collection" && stored.kind != "journal")
        return fail("Only collection and journal entries can contain a connection key.");
    if (stored.kind == "journal" && stored.content.trimmed().isEmpty())
        return fail("A journal entry needs some text.");
    if (!db.transaction()) return fail(db.lastError().text());
    auto abort = [&](const QString &reason) {
        db.rollback();
        return fail(reason);
    };
    QSqlQuery q(db);
    const auto &p = stored.passage;
    const QVariant collection = stored.collection ? QVariant(stored.collection) : QVariant{};
    const int end = p.endChapter ? p.endChapter : p.chapter;
    const QList<QVariant> key = {stored.kind, p.translation, p.book, p.chapter,
                                 p.firstVerse.isNull() ? QString("") : p.firstVerse,
                                 p.lastVerse.isNull() ? QString("") : p.lastVerse, end, collection,
                                 stored.connectionKey.isNull() ? QString("") : stored.connectionKey};
    q.prepare("INSERT INTO entries(kind,translation,book,chapter,first_verse,last_verse,end_chapter,"
              "collection_id,connection_key,content) VALUES(?,?,?,?,?,?,?,?,?,?) "
              "ON CONFLICT DO UPDATE SET content=excluded.content,modified=CURRENT_TIMESTAMP");
    for (const auto &value : key) q.addBindValue(value);
    q.addBindValue(stored.content.isNull() ? QString("") : stored.content);
    if (!q.exec()) return abort(q.lastError().text());
    if (stored.kind == "note" || stored.kind == "journal") {
        q.prepare("SELECT id FROM entries WHERE kind=? AND translation=? AND book=? AND chapter=? "
                  "AND first_verse=? AND last_verse=? AND end_chapter=? AND collection_id IS ? AND connection_key=?");
        for (const auto &value : key) q.addBindValue(value);
        if (!q.exec() || !q.next()) return abort("Unable to retrieve the saved note.");
        const auto id = q.value(0);
        q.finish();
        q.prepare("DELETE FROM entry_tags WHERE entry_id=?");
        q.addBindValue(id);
        if (!q.exec()) return abort(q.lastError().text());
        q.prepare("INSERT OR IGNORE INTO entry_tags VALUES(?,?)");
        for (const auto &tag : stored.tags) {
            if (tag.trimmed().isEmpty()) continue;
            q.bindValue(0, id);
            q.bindValue(1, tag.trimmed());
            if (!q.exec()) return abort(q.lastError().text());
        }
    }
    return db.commit() || abort(db.lastError().text());
}

bool PersonalStore::removeEntry(qint64 id, const QString &kind) {
    if (!ready() || id <= 0) return fail("Select an available Study entry.");
    QSqlQuery query(db);
    query.prepare("DELETE FROM entries WHERE id=? AND kind=?");
    query.addBindValue(id);
    query.addBindValue(kind);
    if (!query.exec()) return fail(query.lastError().text());
    return query.numRowsAffected() == 1 || fail("Study entry unavailable.");
}

bool PersonalStore::moveCollectionEntry(qint64 entry, qint64 collection) {
    if (!ready() || entry <= 0 || collection <= 0) return fail("Select an entry and a destination collection.");
    QSqlQuery query(db);
    query.prepare("UPDATE OR IGNORE entries SET collection_id=?, modified=CURRENT_TIMESTAMP "
                  "WHERE id=? AND kind='collection' AND collection_id<>? "
                  "AND EXISTS(SELECT 1 FROM collections WHERE id=?)");
    for (const auto id : {collection,entry,collection,collection}) query.addBindValue(id);
    if (!query.exec()) return fail(query.lastError().text());
    return query.numRowsAffected() == 1 ||
           fail("The destination is unavailable, already selected, or already contains this passage.");
}

bool PersonalStore::removeEmptyCollection(qint64 id) {
    if (!ready() || id <= 0) return fail("Select a specific collection.");
    QSqlQuery query(db);
    query.prepare("DELETE FROM collections WHERE id=? "
                  "AND NOT EXISTS(SELECT 1 FROM entries WHERE collection_id=?) "
                  "AND NOT EXISTS(SELECT 1 FROM research_references WHERE collection_id=?)");
    for (int i=0; i<3; ++i) query.addBindValue(id);
    if (!query.exec()) return fail(query.lastError().text());
    return query.numRowsAffected() == 1 || fail("Only an existing empty collection can be removed.");
}

bool PersonalStore::mergeCollection(qint64 source, qint64 destination) {
    if (!ready() || source <= 0 || destination <= 0 || source == destination)
        return fail("Choose a different destination collection.");
    if (!db.transaction()) return fail(db.lastError().text());
    auto abort = [&](const QString &reason) { db.rollback(); return fail(reason); };
    QSqlQuery q(db);
    q.prepare("SELECT (SELECT count(*) FROM collections WHERE id IN (?,?)),"
              "(SELECT count(*) FROM entries s JOIN entries d ON d.collection_id=? AND d.kind=s.kind AND "
              "d.translation=s.translation AND d.book=s.book AND d.chapter=s.chapter AND d.first_verse=s.first_verse AND "
              "d.last_verse=s.last_verse AND d.end_chapter=s.end_chapter AND d.connection_key=s.connection_key "
              "WHERE s.collection_id=?),"
              "(SELECT count(*) FROM research_references s JOIN research_references d ON d.collection_id=? AND "
              "d.kind=s.kind AND d.resource_id=s.resource_id WHERE s.collection_id=?)");
    for (const auto id : {source, destination, destination, source, destination, source}) q.addBindValue(id);
    if (!q.exec() || !q.next()) return abort(q.lastError().text());
    if (q.value(0).toInt() != 2) return abort("One of the collections no longer exists.");
    const int duplicates = q.value(1).toInt() + q.value(2).toInt();
    q.finish();
    if (duplicates)
        return abort(QString("%1 saved item(s) already exist in the destination. Remove or move them first; "
                             "nothing was changed.").arg(duplicates));
    for (const auto *table : {"entries", "research_references"}) {
        q.prepare(QString("UPDATE %1 SET collection_id=? WHERE collection_id=?").arg(QString::fromLatin1(table)));
        q.addBindValue(destination);
        q.addBindValue(source);
        if (!q.exec()) return abort(q.lastError().text());
    }
    q.prepare("DELETE FROM collections WHERE id=?");
    q.addBindValue(source);
    if (!q.exec() || q.numRowsAffected() != 1) return abort("The emptied collection could not be removed.");
    if (!db.commit()) return abort(db.lastError().text());
    return true;
}

bool PersonalStore::removeHighlight(const StudyPassage &p) {
    if (!ready()) return false;
    QSqlQuery q(db);
    q.prepare("DELETE FROM entries WHERE kind='highlight' AND translation=? AND book=? AND chapter=? "
              "AND first_verse=? AND last_verse=? AND end_chapter=?");
    for (const auto &value : QList<QVariant>{p.translation, p.book, p.chapter, p.firstVerse,
              p.lastVerse.isNull() ? QString("") : p.lastVerse, p.endChapter ? p.endChapter : p.chapter})
        q.addBindValue(value);
    return q.exec() || fail(q.lastError().text());
}

QList<StudyEntry> PersonalStore::entries(const QString &kind, const QString &text,
                                       const QString &tag, qint64 collection, int limit) {
    QList<StudyEntry> output;
    if (!ready()) return output;
    QSqlQuery q(db);
    q.prepare("SELECT id,kind,translation,book,chapter,first_verse,last_verse,end_chapter,content,"
              "collection_id,created,modified,connection_key FROM entries e WHERE kind=? "
              "AND instr(lower(content),lower(?))>0 AND (?=0 OR collection_id=?) "
              "AND (?='' OR EXISTS(SELECT 1 FROM entry_tags WHERE entry_id=e.id AND tag=?)) "
              "ORDER BY modified DESC,id DESC LIMIT ?");
    const auto needle = text.isNull() ? QString("") : text;
    const auto tagName = tag.isNull() ? QString("") : tag;
    for (const auto &value : QList<QVariant>{kind, needle, collection, collection, tagName, tagName, limit})
        q.addBindValue(value);
    if (!q.exec()) {
        fail(q.lastError().text());
        return output;
    }
    while (q.next()) {
        output.append({q.value(0).toLongLong(), q.value(1).toString(),
                       {q.value(2).toString(), q.value(3).toString(), q.value(4).toInt(),
                        q.value(5).toString(), q.value(6).toString(), q.value(7).toInt()},
                       q.value(8).toString(), q.value(9).toLongLong(), q.value(10).toString(),
                       q.value(11).toString(), {}, q.value(12).toString()});
    }
    q.finish();
    if (kind == "note" || kind == "journal") {
        q.prepare("SELECT tag FROM entry_tags WHERE entry_id=? ORDER BY tag");
        for (auto &entry : output) {
            q.bindValue(0, entry.id);
            if (q.exec()) while (q.next()) entry.tags.append(q.value(0).toString());
        }
    }
    return output;
}

QList<QPair<qint64, QString>> PersonalStore::collections() {
    QList<QPair<qint64, QString>> output;
    if (!ready()) return output;
    QSqlQuery q(db);
    if (q.exec("SELECT id,name FROM collections ORDER BY name"))
        while (q.next()) output.append({q.value(0).toLongLong(), q.value(1).toString()});
    return output;
}

bool PersonalStore::createCollection(const QString &name) {
    if (!ready() || name.trimmed().isEmpty()) return fail("A collection name is required.");
    QSqlQuery q(db);
    q.prepare("INSERT INTO collections(name) VALUES(?)");
    q.addBindValue(name.trimmed());
    return q.exec() || fail(q.lastError().text());
}

bool PersonalStore::saveResearch(qint64 collection, const ResearchReference &reference) {
    if (!ready()) return false;
    QSqlQuery query(db);
    query.prepare("INSERT INTO research_references(collection_id,kind,resource_id,title,source) VALUES(?,?,?,?,?) "
                  "ON CONFLICT(collection_id,kind,resource_id) DO NOTHING");
    for (const auto &value : QList<QVariant>{collection, reference.kind, reference.id, reference.title,
                                            reference.source.isNull() ? QString("") : reference.source.left(2048)})
        query.addBindValue(value);
    return query.exec() || fail(query.lastError().text());
}

QList<ResearchReference> PersonalStore::research(qint64 collection) {
    QList<ResearchReference> references;
    if (!ready()) return references;
    QSqlQuery query(db);
    query.prepare("SELECT kind,resource_id,title,source FROM research_references "
                  "WHERE (?=0 OR collection_id=?) ORDER BY title,kind,resource_id");
    query.addBindValue(collection);
    query.addBindValue(collection);
    if (query.exec())
        while (query.next())
            references.append({query.value(0).toString(), query.value(1).toString(),
                               query.value(2).toString(), query.value(3).toString()});
    return references;
}

bool PersonalStore::renameCollection(qint64 id, const QString &name) {
    if (!ready() || id <= 0 || name.trimmed().isEmpty() || name.size() > 128)
        return fail("Choose a collection and enter a name of up to 128 characters.");
    QSqlQuery query(db);
    query.prepare("UPDATE collections SET name=? WHERE id=?");
    query.addBindValue(name.trimmed());
    query.addBindValue(id);
    if (!query.exec()) return fail(query.lastError().text());
    return query.numRowsAffected() == 1 || fail("Collection unavailable.");
}

bool PersonalStore::removeResearch(qint64 collection, const QString &kind, const QString &id) {
    if (!ready() || collection <= 0) return fail("Choose a specific collection first.");
    QSqlQuery query(db);
    query.prepare("DELETE FROM research_references WHERE collection_id=? AND kind=? AND resource_id=?");
    query.addBindValue(collection);
    query.addBindValue(kind);
    query.addBindValue(id);
    if (!query.exec()) return fail(query.lastError().text());
    return query.numRowsAffected() == 1 || fail("Research reference unavailable.");
}
