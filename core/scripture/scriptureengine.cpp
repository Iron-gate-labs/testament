#include "scriptureengine.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QFileInfo>
#include <QUuid>
#include <QRegularExpression>
#include <QStringList>
ScriptureEngine::~ScriptureEngine() { close(); }

void ScriptureEngine::close() {
    const auto name = db.connectionName();
    db.close();
    db = QSqlDatabase();
    if (!name.isEmpty()) QSqlDatabase::removeDatabase(name);
}
bool ScriptureEngine::open(const QString &path) {
    message.clear();
    if (!QFileInfo(path).isFile()) { message="Missing database: "+path; return false; }
    const auto connection=QUuid::createUuid().toString();
    auto next=QSqlDatabase::addDatabase("QSQLITE",connection);
    next.setConnectOptions("QSQLITE_OPEN_READONLY");
    next.setDatabaseName(path);
    if (!next.open()) {
        message=next.lastError().text();
        next=QSqlDatabase();
        QSqlDatabase::removeDatabase(connection);
        return false;
    }
    close();
    db=std::move(next);
    return true;
}
QList<QPair<QString,QString>> ScriptureEngine::translations() {
    QList<QPair<QString,QString>> out;
    for (const auto &translation : translationInfo()) out.append({translation.id, translation.name});
    return out;
}

QList<TranslationInfo> ScriptureEngine::translationInfo() {
    QList<TranslationInfo> out;
    if (!db.isOpen()) return out;
    QSqlQuery query(db);
    if (!query.exec("SELECT id,name,edition,license,source FROM translations ORDER BY name")) {
        message = query.lastError().text();
        return out;
    }
    while (query.next())
        out.append({query.value(0).toString(), query.value(1).toString(), query.value(2).toString(),
                    query.value(3).toString(), query.value(4).toString()});
    return out;
}

QList<ScriptureChapter> ScriptureEngine::chapters(const QString &translation) {
    QList<ScriptureChapter> out;
    if (!db.isOpen()) return out;
    QSqlQuery q(db);
    q.prepare("SELECT b.code,b.name,b.testament,b.canonical_order,v.chapter FROM verses v JOIN books b ON b.code=v.book_code WHERE v.translation_id=? GROUP BY b.code,b.name,b.testament,b.canonical_order,v.chapter ORDER BY b.canonical_order,v.chapter"); q.addBindValue(translation);
    if(!q.exec()) { message=q.lastError().text(); return out; }
    while(q.next()) out.append(ScriptureChapter{q.value(0).toString(),q.value(1).toString(),q.value(2).toString(),q.value(3).toInt(),q.value(4).toInt()}); return out;
}
QList<QPair<QString,QString>> ScriptureEngine::readChapter(const QString &translation,const ScriptureChapter &chapter) {
    QList<QPair<QString,QString>> out;
    if (!db.isOpen()) return out;
    QSqlQuery q(db);
    q.prepare("SELECT verse_label,text FROM verses WHERE translation_id=? AND book_code=? AND chapter=? ORDER BY source_order"); q.addBindValue(translation); q.addBindValue(chapter.book); q.addBindValue(chapter.chapter);
    if(!q.exec()) { message=q.lastError().text(); return out; }
    while(q.next()) out.append(qMakePair(q.value(0).toString(),q.value(1).toString())); return out;
}

QList<OriginalWord> ScriptureEngine::originalWords(const QString &translation, const QString &book,
                                                   int chapter, const QString &verse) {
    QList<OriginalWord> result;
    if (!db.isOpen()) return result;
    QSqlQuery query(db);
    if (!query.prepare("SELECT o.surface,o.pos,o.morphology,o.lemma FROM verses v "
                       "JOIN original_tokens o ON o.verse_id=v.id WHERE v.translation_id=? "
                       "AND v.book_code=? AND v.chapter=? AND v.verse_label=? ORDER BY o.position"))
        return result;
    query.addBindValue(translation);
    query.addBindValue(book);
    query.addBindValue(chapter);
    query.addBindValue(verse);
    if (query.exec())
        while (query.next())
            result.append({query.value(0).toString(), query.value(1).toString(),
                           query.value(2).toString(), query.value(3).toString()});
    return result;
}

QList<WordOccurrence> ScriptureEngine::lemmaOccurrences(const QString &translation, const QString &lemma) {
    QList<WordOccurrence> result;
    if (!db.isOpen() || lemma.isEmpty()) return result;
    QSqlQuery query(db);
    if (!query.prepare("SELECT v.book_code,v.verse_label,o.surface,v.chapter,o.position "
                       "FROM original_tokens o JOIN verses v ON v.id=o.verse_id "
                       "WHERE o.lemma=? AND o.lemma<>'' AND v.translation_id=? "
                       "ORDER BY v.source_order,o.position LIMIT 100"))
        return result;
    query.addBindValue(lemma);
    query.addBindValue(translation);
    if (query.exec())
        while (query.next())
            result.append({query.value(0).toString(), query.value(1).toString(), query.value(2).toString(),
                           query.value(3).toInt(), query.value(4).toInt()});
    return result;
}

namespace {
// Numeric span of a publisher verse label such as "16", "16a" or the combined "16-17".
bool labelSpan(const QString &label, int &first, int &last) {
    static const QRegularExpression pattern(R"(^([0-9]{1,4})[a-z]?(?:[-–]([0-9]{1,4})[a-z]?)?$)");
    const auto match = pattern.match(label);
    if (!match.hasMatch()) return false;
    first = match.captured(1).toInt();
    last = match.captured(2).isEmpty() ? first : match.captured(2).toInt();
    return last >= first;
}
}

qint64 ScriptureEngine::verseOrder(const QString &translation, const QString &book, int chapter,
                                   const QString &verse, bool end) {
    if (!db.isOpen()) return -1;
    QSqlQuery q(db);
    if (verse.isEmpty()) {
        q.prepare(QString("SELECT %1(source_order) FROM verses WHERE translation_id=? AND book_code=? AND chapter=?")
                      .arg(end ? "max" : "min"));
        q.addBindValue(translation); q.addBindValue(book); q.addBindValue(chapter);
        if (!q.exec() || !q.next() || q.value(0).isNull()) return -1;
        return q.value(0).toLongLong();
    }
    q.prepare("SELECT source_order FROM verses WHERE translation_id=? AND book_code=? AND chapter=? AND verse_label=?");
    q.addBindValue(translation); q.addBindValue(book); q.addBindValue(chapter); q.addBindValue(verse);
    if (q.exec() && q.next()) return q.value(0).toLongLong();
    // A translation may combine or subdivide verses. Accept a label whose numeric span covers it.
    int wanted = 0, wantedLast = 0;
    if (!labelSpan(verse, wanted, wantedLast)) return -1;
    QSqlQuery labels(db);
    labels.prepare("SELECT verse_label,source_order FROM verses WHERE translation_id=? AND book_code=? "
                   "AND chapter=? ORDER BY source_order");
    labels.addBindValue(translation); labels.addBindValue(book); labels.addBindValue(chapter);
    if (!labels.exec()) return -1;
    qint64 found = -1;
    while (labels.next()) {
        int first = 0, last = 0;
        if (!labelSpan(labels.value(0).toString(), first, last)) continue;
        const int target = end ? wantedLast : wanted;
        if (target < first || target > last) continue;
        found = labels.value(1).toLongLong();
        if (!end) break;
    }
    return found;
}

PassageText ScriptureEngine::passage(const QString &translation, const ScriptureReference &ref) {
    PassageText result{translation, ref, {}, {}};
    if (!db.isOpen()) { result.error = "Scripture database unavailable."; return result; }
    if (!ref.problem.isEmpty()) { result.error = ref.problem; return result; }
    if (ref.book.isEmpty() || ref.chapter <= 0) { result.error = "Enter a reference such as John 3:16 or John 3:35–4:3."; return result; }
    if (ref.endChapter && ref.endChapter < ref.chapter) {
        result.error = "The passage ends before it begins.";
        return result;
    }
    const int lastChapter = ref.finalChapter();
    const qint64 start = verseOrder(translation, ref.book, ref.chapter, ref.firstVerse, false);
    if (start < 0) {
        result.error = ref.firstVerse.isEmpty()
            ? QString("Chapter %1 is unavailable in this translation.").arg(ref.chapter)
            : QString("Verse %1:%2 is unavailable in this translation.").arg(ref.chapter).arg(ref.firstVerse);
        return result;
    }
    // A single verse ends where it starts. A chapter or open-ended range ends with its last chapter.
    const bool single = !ref.crossChapter() && ref.lastVerse.isEmpty() && !ref.firstVerse.isEmpty();
    const qint64 end = single ? start : verseOrder(translation, ref.book, lastChapter, ref.lastVerse, true);
    if (end < 0) {
        result.error = ref.lastVerse.isEmpty()
            ? QString("Chapter %1 is unavailable in this translation.").arg(lastChapter)
            : QString("Verse %1:%2 is unavailable in this translation.").arg(lastChapter).arg(ref.lastVerse);
        return result;
    }
    if (end < start) { result.error = "The passage ends before it begins."; return result; }
    if (end - start >= PassageText::maxVerses) {
        result.error = QString("The passage is longer than %1 verses. Choose a shorter range.").arg(PassageText::maxVerses);
        return result;
    }
    QSqlQuery q(db);
    q.prepare("SELECT book_code,chapter,verse_label,text FROM verses WHERE translation_id=? "
              "AND source_order BETWEEN ? AND ? ORDER BY source_order");
    q.addBindValue(translation); q.addBindValue(start); q.addBindValue(end);
    if (!q.exec()) { result.error = q.lastError().text(); return result; }
    QList<PassageVerse> verses;
    while (q.next()) {
        PassageVerse verse{q.value(0).toString(), q.value(1).toInt(), q.value(2).toString(), q.value(3).toString()};
        if (verse.book != ref.book || verse.chapter < ref.chapter || verse.chapter > lastChapter) {
            result.error = "This translation orders the passage outside the requested chapters. Open each chapter separately.";
            return result;
        }
        verses.append(verse);
    }
    if (verses.isEmpty()) { result.error = "The passage is unavailable in this translation."; return result; }
    result.verses = std::move(verses);
    return result;
}

int ScriptureEngine::compareVerses(const QString &translation, const QString &book, int chapter, const QString &verse,
                                   const QString &otherBook, int otherChapter, const QString &otherVerse) {
    const auto a = verseOrder(translation, book, chapter, verse, false);
    const auto b = verseOrder(translation, otherBook, otherChapter, otherVerse, false);
    if (a < 0 || b < 0) return 0;
    return a < b ? -1 : a > b ? 1 : 2;
}

QString PassageText::plainText(bool numbers) const {
    QStringList lines;
    int chapter = -1;
    for (const auto &verse : verses) {
        if (!numbers) lines.append(verse.text);
        else if (verse.chapter != chapter && reference.crossChapter())
            lines.append(QString::number(verse.chapter) + ':' + verse.label + ' ' + verse.text);
        else lines.append(verse.label + ' ' + verse.text);
        chapter = verse.chapter;
    }
    return lines.join('\n');
}
