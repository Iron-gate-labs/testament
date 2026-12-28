#include "referenceworks.h"
#include "datasetconnection.h"

QList<ArticleSummary> listArticles(const QString &db, const QString &module, const QString &text,
                                  const QString &book, int chapter, int page) {
    QList<ArticleSummary> rows;
    DatasetConnection connection(db, 1414746167);
    if (!connection.valid || page < 0 || page > 100) return rows;
    QString sql = "SELECT publisher_id,a.title FROM articles a";
    const auto needle = text.trimmed().left(120);
    if (!needle.isEmpty()) sql += " JOIN article_fts ON article_fts.rowid=a.id";
    sql += " WHERE module=?";
    if (!book.isEmpty()) sql += " AND book=? AND chapter=?";
    if (!needle.isEmpty()) sql += " AND article_fts MATCH ?";
    sql += " ORDER BY a.id LIMIT 80 OFFSET ?";
    QSqlQuery query(connection.db);
    query.prepare(sql);
    query.addBindValue(module);
    if (!book.isEmpty()) {
        query.addBindValue(book);
        query.addBindValue(chapter);
    }
    if (!needle.isEmpty()) {
        auto escaped = needle;
        escaped.replace('"', "\"\"");
        query.addBindValue('"' + escaped + '"');
    }
    query.addBindValue(80 * page);
    if (query.exec()) while (query.next()) rows.append({query.value(0).toString(), query.value(1).toString()});
    return rows;
}

ReferenceArticle readArticle(const QString &db, const QString &module, const QString &id) {
    DatasetConnection connection(db, 1414746167);
    if (!connection.valid) return {};
    QSqlQuery query(connection.db);
    query.prepare("SELECT a.title,body,book,source_refs,author,edition,license,url,chapter "
                  "FROM articles a JOIN sources s ON a.module=s.id WHERE module=? AND publisher_id=?");
    query.addBindValue(module);
    query.addBindValue(id);
    if (!query.exec() || !query.next()) return {};
    return {module, id, query.value(0).toString(),query.value(1).toString(),query.value(2).toString(),
            query.value(3).toString(),query.value(4).toString(),query.value(5).toString(),
            query.value(6).toString(),query.value(7).toString(),query.value(8).toInt()};
}
