#pragma once

#include <QList>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>
#include "search.h"

struct StudyPassage {
    QString translation, book;
    int chapter = 0;
    QString firstVerse, lastVerse;
    int endChapter = 0;
};

// Carries a parsed reference, including a cross-chapter end, into Study storage.
inline StudyPassage studyPassage(const QString &translation, const ScriptureReference &ref) {
    return {translation, ref.book, ref.chapter, ref.firstVerse, ref.lastVerse, ref.crossChapter() ? ref.endChapter : 0};
}

inline ScriptureReference scriptureReference(const StudyPassage &p) {
    return {p.book, p.chapter, p.firstVerse, p.lastVerse, p.endChapter > p.chapter ? p.endChapter : 0, {}};
}

struct StudyEntry {
    qint64 id = 0;
    QString kind;
    StudyPassage passage;
    QString content;
    qint64 collection = 0;
    QString created, modified;
    QStringList tags;
    QString connectionKey;
};

struct ResearchReference {
    QString kind, id, title, source;
};

class PersonalStore {
public:
    PersonalStore() = default;
    ~PersonalStore();
    PersonalStore(const PersonalStore &) = delete;
    PersonalStore &operator=(const PersonalStore &) = delete;
    bool open(const QString &path);
    bool ready() const { return db.isOpen(); }
    QString error() const { return message; }
    bool save(const StudyEntry &entry);
    bool removeEntry(qint64 id, const QString &kind);
    bool moveCollectionEntry(qint64 entry, qint64 collection);
    bool removeEmptyCollection(qint64 id);
    // Moves every passage and research reference into another collection, then removes the
    // emptied collection, all in one transaction. Nothing is deleted when any item already
    // exists in the destination.
    bool mergeCollection(qint64 source, qint64 destination);
    bool removeHighlight(const StudyPassage &passage);
    QList<StudyEntry> entries(const QString &kind, const QString &text = {},
                              const QString &tag = {}, qint64 collection = 0, int limit = -1);
    QList<QPair<qint64, QString>> collections();
    bool createCollection(const QString &name);
    bool renameCollection(qint64 id, const QString &name);
    bool removeResearch(qint64 collection, const QString &kind, const QString &id);
    bool saveResearch(qint64 collection, const ResearchReference &reference);
    QList<ResearchReference> research(qint64 collection = 0);
private:
    QSqlDatabase db;
    QString message;
    void close();
    bool fail(const QString &reason);
};
