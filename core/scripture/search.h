#pragma once

#include <QList>
#include <QString>

// A reference within one book. `endChapter` is zero for references inside one chapter.
// For a cross-chapter range, `lastVerse` belongs to `endChapter` (empty means its last verse)
// and an empty `firstVerse` starts at the first verse of `chapter`.
struct ScriptureReference {
    QString book;
    int chapter = 0;
    QString firstVerse, lastVerse;
    int endChapter = 0;
    // Set when the input was recognized as a reference that cannot be opened, such as a
    // reversed range or one crossing books. `chapter` stays zero in that case.
    QString problem;
    bool crossChapter() const { return endChapter > chapter; }
    int finalChapter() const { return crossChapter() ? endChapter : chapter; }
    bool range() const { return crossChapter() || !lastVerse.isEmpty(); }
};

struct PassageVerse {
    QString book;
    int chapter = 0;
    QString label, text;
};

// The text of a reference in one translation. When `error` is set no verses are returned:
// a requested range is never silently shortened.
struct PassageText {
    QString translation;
    ScriptureReference reference;
    QList<PassageVerse> verses;
    QString error;
    static constexpr int maxVerses = 3000;
    // Plain text with chapter:verse labels at chapter boundaries and verse labels otherwise.
    QString plainText(bool numbers = true) const;
};

struct SearchRequest {
    QString query, translation, testament, book;
    bool relevance = false;
    int page = 0;
    static constexpr int pageSize = 50;
    static constexpr int maxPages = 200;
};

struct SearchHit {
    QString translation, edition, book, name, chapter, verse, text, marked;
    QString citation() const;
    QString html() const;
};

struct SearchPage {
    QList<SearchHit> hits;
    QString error;
    int total = 0;
};
