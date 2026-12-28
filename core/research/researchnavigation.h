#pragma once

#include <QList>
#include <QString>

enum class ResearchKind {
    Workspace, Passage, Chapter, Verse, CrossReference, LexicalEntry, Place, Person,
    Lineage, Event, Commentary, Dictionary, Artwork, Media, Collection, Note, Journey, Transfer, Book
};

struct ResearchTarget {
    ResearchKind kind = ResearchKind::Workspace;
    QString dataset, id, book, first, last;
    int chapter = 0;
    int endChapter = 0; // Cross-chapter Scripture passages end in this chapter.
    bool operator==(const ResearchTarget &other) const;
    bool valid() const;
    bool scripture() const;
};

struct ResearchStop {
    ResearchTarget target;
    QString label, comparison;
    int primaryScroll = -1, comparisonScroll = -1;
    bool parallel = false;
};

class ResearchNavigation {
public:
    bool visit(const ResearchStop &stop);
    ResearchStop *current();
    const ResearchStop *back() const;
    const ResearchStop *forward() const;
    void move(int direction);
    void rememberCurrent();
    const QList<ResearchStop> &recent() const { return recentStops; }
private:
    static constexpr int limit = 48;
    QList<ResearchStop> stops, recentStops;
    int index = -1;
};

ResearchTarget savedResearchTarget(const QString &legacyKind, const QString &id);
