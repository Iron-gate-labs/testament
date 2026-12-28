#include "lexicon.h"
#include "datasetconnection.h"

#include <QRegularExpression>
#include <QSqlError>

LexiconResults findLexicalEntries(const QString &database, const QString &text, const QString &language) {
    LexiconResults result;
    DatasetConnection connection(database, 1414746166);
    if (!connection.valid) {
        result.error = "No qualified lexicon is installed.";
        return result;
    }
    const auto input = text.trimmed().left(128);
    static const QRegularExpression identifier("^[HGhg]0*([0-9]{1,5})([A-Za-z]?)$");
    static const QRegularExpression marks("\\p{M}");
    const auto match = identifier.match(input);
    auto folded = input.toCaseFolded().normalized(QString::NormalizationForm_D).remove(marks);
    if (folded.isEmpty()) return result;
    QString sql = "SELECT e.id,language,lemma,transliteration,morphology,definition,derivation,gloss,"
                  "attribution,version,license,url FROM entries e JOIN editions d ON d.id=e.edition "
                  "WHERE (?='' OR language=?) AND ";
    QSqlQuery query(connection.db);
    if (match.hasMatch()) sql += "e.id=?";
    else sql += "instr(search_text,?)>0 ORDER BY length(lemma),length(e.id),e.id LIMIT 100";
    query.prepare(sql);
    const auto scope = language.isNull() ? QString("") : language;
    query.addBindValue(scope);
    query.addBindValue(scope);
    query.addBindValue(match.hasMatch() ? QString(input.at(0).toUpper()) + match.captured(1) + match.captured(2).toUpper() : folded);
    if (!query.exec()) { result.error = query.lastError().text(); return result; }
    while (query.next())
        result.entries.append({query.value(0).toString(),query.value(1).toString(),query.value(2).toString(),
                               query.value(3).toString(),query.value(4).toString(),query.value(5).toString(),
                               query.value(6).toString(),query.value(7).toString(),query.value(8).toString(),
                               query.value(9).toString(),query.value(10).toString(),query.value(11).toString()});
    return result;
}
