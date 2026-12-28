#include "sourcedconnections.h"
#include "datasetconnection.h"

#include <QSqlError>

SourcedResults findSourcedConnections(const QString &database, int bookOrder, int chapter,
                                      int verse, bool incoming, int testament, int relatedBook, int minimumVotes) {
    SourcedResults result;
    DatasetConnection connection(database, 1414746164);
    if (!connection.valid) {
        result.error = "Qualified cross-reference dataset unavailable.";
        return result;
    }
    if (bookOrder < 1 || bookOrder > 66 || chapter < 1 || chapter > 999 ||
        verse < -1 || verse > 999 || testament < 0 || testament > 2 || relatedBook < 0 || relatedBook > 66 || minimumVotes < 0 || minimumVotes > 1000000) {
        result.error = "Enter a chapter and optional publisher verse.";
        return result;
    }
    const int base = bookOrder * 1000000 + chapter * 1000;
    const int first = base + qMax(0, verse);
    const int last = verse < 0 ? base + 999 : first;
    QSqlQuery query(connection.db);
    if (!query.exec("SELECT source,version,url,license FROM provenance") || !query.next()) {
        result.error = "Cross-reference provenance unavailable.";
        return result;
    }
    result.source = query.value(0).toString();
    result.version = query.value(1).toString();
    result.url = query.value(2).toString();
    result.license = query.value(3).toString();
    query.finish();

    QString predicate = "source_key BETWEEN ? AND ?";
    if (incoming)
        predicate = "id IN (SELECT id FROM relationships WHERE target_first BETWEEN ? AND ? AND target_last>=? "
                    "UNION ALL SELECT relationship_id FROM long_ranges WHERE first_key<? AND last_key>=?)";
    const QString relatedColumn = incoming ? "source_key" : "target_first";
    if (testament) predicate += " AND " + relatedColumn + (testament == 1 ? "<40000000" : ">=40000000");
    if (relatedBook) predicate += " AND " + relatedColumn + " BETWEEN ? AND ?";
    if (minimumVotes) predicate += " AND votes>=?";
    query.prepare("SELECT source_ref,target_ref,votes FROM relationships WHERE " + predicate +
                  " ORDER BY votes DESC,id LIMIT 150");
    if (incoming) {
        const int chapterFirst = base;
        query.addBindValue(chapterFirst);
        query.addBindValue(last);
        query.addBindValue(first);
        query.addBindValue(chapterFirst);
        query.addBindValue(first);
    } else {
        query.addBindValue(first);
        query.addBindValue(last);
    }
    if (relatedBook) {
        query.addBindValue(relatedBook * 1000000);
        query.addBindValue((relatedBook + 1) * 1000000 - 1);
    }
    if (minimumVotes) query.addBindValue(minimumVotes);
    if (!query.exec()) {
        result.error = "Cross-reference query failed. " + query.lastError().text();
        return result;
    }
    while (query.next())
        result.relationships.append({query.value(0).toString(), query.value(1).toString(), query.value(2).toInt()});
    return result;
}
