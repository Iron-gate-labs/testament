#pragma once
#include <QByteArray>
#include <QHash>
#include <QStringList>

enum class MappingStatus { Unresolved, Exact, Range, Missing, Ambiguous, Rejected };

struct VerseMapping {
    MappingStatus status = MappingStatus::Unresolved;
    QStringList source, target;
    QString provenance;
    bool navigable() const { return status == MappingStatus::Exact || status == MappingStatus::Range; }
};

class VersificationMap {
public:
    bool load(const QByteArray &document);
    VerseMapping resolve(const QString &from, const QString &to, const QString &sourceReference) const;
private:
    // Indexes an explicitly listed member of a mapping. No identity inference.
    QHash<QString, QHash<QString, QHash<QString, VerseMapping>>> mappings;
};
