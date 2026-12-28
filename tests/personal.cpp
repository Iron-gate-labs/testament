#include "personalstore.h"
#include "userbackup.h"

#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlQuery>
#include <QTextStream>
#include <algorithm>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTextStream log(stdout);
    int failures = 0;
    auto check = [&](bool condition, const char *label) {
        log << (condition ? "PASS " : "FAIL ") << label << Qt::endl;
        failures += !condition;
    };
    QTemporaryDir temp;
    PersonalStore store;
    const auto path = temp.filePath("personal.sqlite");
    check(temp.isValid() && store.open(path), "migration from empty database");
    const StudyPassage passage{"unavailable", "GEN", 1, "2", "4", 2};
    check(store.save({0, "bookmark", passage, {}}), "save bookmark range");
    check(store.save({0, "highlight", passage, "amber"}), "save highlight");
    check(store.save({0, "note", passage, "Café <markup>", 0, {}, {}, {"research", "history"}}),
          "save note and tags transactionally");
    check(!store.save({0, "collection", passage, {}, 999}), "reject invalid collection foreign key");
    check(store.createCollection("Study") &&
          store.save({0, "collection", passage, {}, store.collections().value(0).first}),
          "collection remains usable after rollback");
    const auto collection = store.collections().value(0).first;
    check(store.save({0, "collection", passage, "connection snapshot", collection, {}, {}, {}, "link1"}) &&
          store.entries("collection").size() == 2, "collection connection independent of existing passage");
    const ResearchReference reference{"Lexicon", "G3056", "λόγος", "Fixture attribution"};
    check(!store.saveResearch(999, reference) && store.saveResearch(collection, reference) &&
          store.saveResearch(collection, reference) && store.research(collection).size() == 1,
          "typed collection references enforce foreign key and deduplicate");
    check(store.save({0, "journal", passage, "Prayed for wisdom.", 0, {}, {}, {"prayer"}}),
          "save private journal entry");
    check(store.save({0, "journal", passage, "Second journal entry on the same passage."}),
          "journal entries on the same passage stay independent");
    check(!store.save({0, "journal", passage, "   "}), "empty journal entry is rejected");
    check(store.open(path), "reopen migrated database");
    check(store.renameCollection(collection,"Renamed") && store.collections().value(0).second == "Renamed",
          "rename preserves stable collection identity");
    check(store.research(collection).value(0).source == "Fixture attribution",
          "typed reference remains readable without optional lexicon");
    const auto bookmark = store.entries("bookmark").value(0);
    check(bookmark.passage.translation == "unavailable" && bookmark.passage.endChapter == 2 &&
          bookmark.passage.lastVerse == "4" && !bookmark.created.isEmpty(), "bookmark persistence");
    check(store.entries("highlight").value(0).content == "amber", "highlight persistence");
    const auto journals = store.entries("journal", "wisdom", "prayer");
    check(store.entries("journal").size() == 2 && journals.size() == 1 &&
          journals.value(0).content == "Prayed for wisdom." && journals.value(0).tags.contains("prayer") &&
          !journals.value(0).connectionKey.isEmpty(),
          "journal persistence, search and tags");
    const auto notes = store.entries("note", "Café", "research");
    check(notes.size() == 1 && notes.value(0).content == "Café <markup>" &&
          notes.value(0).tags.size() == 2, "note persistence and tag filter");
    check(store.removeHighlight(passage) && store.entries("highlight").isEmpty(), "remove exact highlight");
    check(store.save({0, "history", passage, {}}) && store.entries("history").size() == 1 &&
          store.removeEntry(store.entries("history").value(0).id, "history") && store.entries("history").isEmpty(),
          "reading history can be removed");
    check(!store.removeResearch(999,"Lexicon","G3056") &&
          store.removeResearch(collection,"Lexicon","G3056") && store.research(collection).isEmpty(),
          "remove research item only in selected collection");
    const auto legacy = temp.filePath("legacy.sqlite");
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", "legacy");
        db.setDatabaseName(legacy);
        check(db.open(), "create disposable v1 fixture");
        QSqlQuery q(db);
        check(q.exec("CREATE TABLE collections(id INTEGER PRIMARY KEY, name TEXT UNIQUE NOT NULL, "
                     "created TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP)") &&
              q.exec("CREATE TABLE entries(id INTEGER PRIMARY KEY, kind TEXT NOT NULL, translation TEXT NOT NULL, "
                     "book TEXT NOT NULL, chapter INTEGER NOT NULL, first_verse TEXT NOT NULL, last_verse TEXT NOT NULL, "
                     "end_chapter INTEGER NOT NULL, content TEXT NOT NULL, collection_id INTEGER, "
                     "created TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP, modified TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP)") &&
              q.exec("CREATE UNIQUE INDEX entry_key ON entries(kind,translation,book,chapter,"
                     "first_verse,last_verse,end_chapter,coalesce(collection_id,0))") &&
              q.exec("CREATE TABLE entry_tags(entry_id INTEGER NOT NULL REFERENCES entries(id) ON DELETE CASCADE, "
                     "tag TEXT NOT NULL, PRIMARY KEY(entry_id,tag))") &&
              q.exec("CREATE INDEX entry_recency ON entries(kind,modified DESC)") &&
              q.exec("INSERT INTO entries(kind,translation,book,chapter,first_verse,last_verse,end_chapter,collection_id,content) "
                     "VALUES('bookmark','engwebp','GEN',1,'1','',1,NULL,'fixture')") &&
              q.exec("PRAGMA user_version=1") && q.exec("PRAGMA application_id=1414746161"),
              "construct old schema and save old data");
    }
    QSqlDatabase::removeDatabase("legacy");
    check(store.open(legacy), qPrintable("migrate v1 to v4 without recreation: " + store.error()));
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", "legacy-check");
        db.setDatabaseName(legacy);
        check(db.open(), "inspect upgraded fixture");
        QSqlQuery q(db);
        check(q.exec("SELECT content,connection_key FROM entries") && q.next() &&
              q.value(0).toString() == "fixture" && q.value(1).toString().isEmpty(),
              "legacy entry and default connection key preserved");
        check(q.exec("PRAGMA user_version") && q.next() && q.value(0).toInt() == 4,
              "legacy database reaches journal schema version 4");
    }
    QSqlDatabase::removeDatabase("legacy-check");
    {
        PersonalStore merging;
        const auto mergePath = temp.filePath("merge.sqlite");
        check(merging.open(mergePath) && merging.createCollection("Gospels") && merging.createCollection("Reading"),
              "merge fixture collections");
        qint64 gospels = 0, reading = 0;
        for (const auto &item : merging.collections()) (item.second == "Gospels" ? gospels : reading) = item.first;
        const StudyPassage range{"engwebp", "JHN", 3, "35", "3", 4};
        const StudyPassage verse{"engwebp", "JHN", 3, "16"};
        const ResearchReference lexicon{"Lexicon", "G26", "agape", "Fixture"};
        check(merging.save({0, "collection", range, "cross-chapter", gospels}) &&
              merging.save({0, "collection", verse, {}, gospels}) && merging.saveResearch(gospels, lexicon) &&
              merging.save({0, "collection", verse, {}, reading}), "merge fixture entries");
        check(!merging.mergeCollection(gospels, reading) && merging.error().contains("already exist") &&
              merging.entries("collection", {}, {}, gospels).size() == 2 && merging.collections().size() == 2,
              "a duplicate destination passage blocks the merge without changes");
        const auto duplicate = merging.entries("collection", {}, {}, reading).value(0).id;
        check(merging.removeEntry(duplicate, "collection") && merging.mergeCollection(gospels, reading) &&
              merging.collections().size() == 1 && merging.entries("collection", {}, {}, reading).size() == 2 &&
              merging.research(reading).size() == 1, "merging moves passages and references, then removes the source");
        const auto moved = merging.entries("collection", {}, {}, reading);
        check(std::any_of(moved.cbegin(), moved.cend(), [](const auto &entry) {
                  return entry.passage.endChapter == 4 && entry.passage.lastVerse == "3" && entry.content == "cross-chapter";
              }), "cross-chapter passages keep their range through a merge");
        check(!merging.mergeCollection(reading, reading) && !merging.mergeCollection(gospels, reading),
              "merging requires two existing collections");
    }
    {
        QTemporaryDir backupRoot;
        const auto archive = backupRoot.filePath("study-backup.tar.gz");
        const auto notePath = backupRoot.filePath("notes.txt");
        QFile note(notePath);
        check(note.open(QIODevice::WriteOnly) && note.write("private note") == 12, "backup fixture note written");
        note.close();
        UserBackupPlan plan;
        plan.appDataDirectory = backupRoot.path();
        const auto created = createUserBackup(archive, plan);
        check(created.ok && QFileInfo::exists(archive) && created.sha256.size() == 64, "personal backup archive created");
        check(QFile::remove(notePath), "fixture note removed before restore");
        const auto restored = restoreUserBackup(archive, plan);
        QFile recovered(notePath);
        check(restored.ok && recovered.open(QIODevice::ReadOnly) && recovered.readAll() == "private note",
              "personal backup restores without credentials");
        QFile evil(backupRoot.filePath("evil.tar.gz"));
        check(!restoreUserBackup(backupRoot.filePath("missing.tar.gz"), plan).ok, "missing backup fails closed");
    }
    return failures ? 1 : 0;
}
