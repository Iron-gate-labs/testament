#pragma once

#include <QList>
#include <QString>

struct SourcedRelationship {
    QString from, to;
    int votes = 0;
};

struct SourcedResults {
    QList<SourcedRelationship> relationships;
    QString source, version, url, license, error;
};

SourcedResults findSourcedConnections(const QString &database, int bookOrder, int chapter,
                                      int verse, bool incoming, int testament = 0, int relatedBook = 0, int minimumVotes = 0);
