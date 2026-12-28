#include "scriptureengine.h"

#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>
#include <QHash>
#include <algorithm>
#include <iterator>

namespace {
const QChar openMark(1);
const QChar closeMark(2);

QString bookKey(QString name) {
    static const QRegularExpression punctuation("[.\\s]");
    return name.toCaseFolded().remove(punctuation);
}

QString compileQuery(const QString &input) {
    // Quote every operand. Only the grammar below can emit FTS operators.
    static const QRegularExpression token(
        R"rx(\G\s*(?:"([^"]+)"|([\p{L}\p{M}\p{N}][\p{L}\p{M}\p{N}'’_-]*)(\*)?))rx");
    static const QRegularExpression letterOrNumber(R"([\p{L}\p{N}])");
    QStringList parts;
    bool expectsOperand = true;
    qsizetype offset = 0;
    while (offset < input.size() && parts.size() < 48) {
        const auto match = token.match(input, offset);
        if (!match.hasMatch() || match.capturedStart() != offset) return {};
        offset = match.capturedEnd();
        if (offset < input.size() && !input.at(offset).isSpace()) return {};
        const auto word = match.captured(2);
        if (word == "AND" || word == "OR" || word == "NOT") {
            if (expectsOperand || !match.captured(3).isEmpty()) return {};
            parts.append(word);
            expectsOperand = true;
        } else {
            const auto value = word.isEmpty() ? match.captured(1) : word;
            if (!value.contains(letterOrNumber)) return {};
            if (!expectsOperand) parts.append("AND");
            parts.append('"' + value + '"' + match.captured(3));
            expectsOperand = false;
        }
    }
    return offset == input.size() && !expectsOperand ? parts.join(' ') : QString{};
}
}

QString SearchHit::citation() const {
    return name + ' ' + chapter + ':' + verse + " (" + edition + ')';
}

QString SearchHit::html() const {
    if (text.contains(openMark) || text.contains(closeMark) || marked.isEmpty())
        return text.toHtmlEscaped();
    auto html = marked.toHtmlEscaped();
    html.replace(openMark, "<span style='background-color:#e5bc59;color:#311a0e'>");
    return html.replace(closeMark, "</span>");
}

QList<ScriptureChapter> ScriptureEngine::books() {
    QList<ScriptureChapter> results;
    if (!db.isOpen()) return results;
    QSqlQuery query(db);
    if (query.exec("SELECT code,name,testament,canonical_order FROM books ORDER BY canonical_order")) {
        while (query.next())
            results.append({query.value(0).toString(), query.value(1).toString(),
                            query.value(2).toString(), query.value(3).toInt(), 0});
    }
    return results;
}

const QStringList &ScriptureEngine::canonicalOsisBooks() {
    static const QStringList books = QString(
    "Gen Exod Lev Num Deut Josh Judg Ruth 1Sam 2Sam 1Kgs 2Kgs 1Chr 2Chr Ezra Neh Esth Job Ps Prov "
    "Eccl Song Isa Jer Lam Ezek Dan Hos Joel Amos Obad Jonah Mic Nah Hab Zeph Hag Zech Mal Matt Mark Luke "
    "John Acts Rom 1Cor 2Cor Gal Eph Phil Col 1Thess 2Thess 1Tim 2Tim Titus Phlm Heb Jas 1Pet 2Pet 1John "
    "2John 3John Jude Rev").split(' ');
    return books;
}

ScriptureReference ScriptureEngine::reference(const QString &input) {
    if (input.size() > 256) return {};
    const auto text = input.trimmed();
    static const QRegularExpression osis(
        R"(^([123]?[A-Za-z]+)\.([1-9][0-9]{0,3})(?:\.([0-9]{1,4}[a-z]?))?(?:-([123]?[A-Za-z]+)\.([1-9][0-9]{0,3})(?:\.([0-9]{1,4}[a-z]?))?)?$)",
        QRegularExpression::CaseInsensitiveOption);
    auto citation = text;
    if (citation.startsWith("Bible:",Qt::CaseInsensitive)) citation.remove(0,6);
    const auto &names = canonicalOsisBooks();
    auto osisCode = [&](const QString &name) -> QString {
        const auto found = std::find_if(names.cbegin(),names.cend(),[&](const auto &entry) {
            return entry.compare(name,Qt::CaseInsensitive) == 0;
        });
        if (found == names.cend()) return {};
        const int order = int(std::distance(names.cbegin(),found)) + 1;
        for (const auto &entry : books()) if (entry.order == order) return entry.book;
        return {};
    };
    auto finish = [](ScriptureReference ref) {
        // Validate ordering without consulting a translation; versification is checked on read.
        if (ref.endChapter == ref.chapter) ref.endChapter = 0;
        if (ref.endChapter && ref.endChapter < ref.chapter) {
            ScriptureReference invalid;
            invalid.problem = "The passage ends before it begins.";
            return invalid;
        }
        if (!ref.endChapter && !ref.lastVerse.isEmpty() && !ref.firstVerse.isEmpty()) {
            if (ref.lastVerse == ref.firstVerse) ref.lastVerse.clear();
            else if (ref.lastVerse.toInt() && ref.firstVerse.toInt() &&
                     QString(ref.lastVerse).remove(QRegularExpression("[a-z]$")).toInt() <
                     QString(ref.firstVerse).remove(QRegularExpression("[a-z]$")).toInt()) {
                ScriptureReference invalid;
                invalid.problem = "The passage ends before it begins.";
                return invalid;
            }
        }
        return ref;
    };
    const auto tagged = osis.match(citation);
    if (tagged.hasMatch()) {
        const auto code = osisCode(tagged.captured(1));
        if (code.isEmpty()) return {};
        ScriptureReference ref{code, tagged.captured(2).toInt(), tagged.captured(3).toLower(), {}};
        if (!tagged.captured(4).isEmpty()) {
            const auto endCode = osisCode(tagged.captured(4));
            if (endCode.isEmpty()) return {};
            if (endCode != code) {
                ScriptureReference invalid;
                invalid.problem = "Passages that continue into another book are not supported. "
                                  "Open each book's portion separately.";
                return invalid;
            }
            ref.endChapter = tagged.captured(5).toInt();
            ref.lastVerse = tagged.captured(6).toLower();
            if (ref.firstVerse.isEmpty() != ref.lastVerse.isEmpty() && ref.endChapter == ref.chapter)
                return {};
        }
        return finish(ref);
    }
    static const QRegularExpression syntax(
        R"(^((?:[123]\s*)?[\p{L}][\p{L}.\s]*?)\s*([1-9][0-9]{0,3})(?::([0-9]{1,4}[a-z]?))?(?:\s*[-–—]\s*(?:([1-9][0-9]{0,3}):)?([0-9]{1,4}[a-z]?))?$)",
        QRegularExpression::CaseInsensitiveOption);
    auto bookCode = [&](const QString &name) -> QString {
        const auto key = bookKey(name);
        QString code;
        for (const auto &book : books()) {
            auto entry = bookKey(book.name);
            if (entry == key || bookKey(book.book) == key) return book.book;
            if (key.size() >= 2 && entry.startsWith(key)) code = code.isEmpty() ? book.book : QString("?");
        }
        if (key == "psalm" || key == "psalms") return "PSA";
        static const QHash<QString, QString> abbreviations{
            {"gen","GEN"},{"ge","GEN"},{"gn","GEN"},{"ex","EXO"},{"exo","EXO"},{"exod","EXO"},
            {"lev","LEV"},{"le","LEV"},{"lv","LEV"},{"num","NUM"},{"nu","NUM"},{"nm","NUM"},
            {"deut","DEU"},{"deu","DEU"},{"dt","DEU"},{"josh","JOS"},{"jos","JOS"},{"jsh","JOS"},
            {"judg","JDG"},{"jdg","JDG"},{"jg","JDG"},{"rut","RUT"},{"rth","RUT"},
            {"1sam","1SA"},{"1sa","1SA"},{"2sam","2SA"},{"2sa","2SA"},
            {"1kgs","1KI"},{"1ki","1KI"},{"2kgs","2KI"},{"2ki","2KI"},
            {"1chr","1CH"},{"1ch","1CH"},{"2chr","2CH"},{"2ch","2CH"},
            {"ezr","EZR"},{"neh","NEH"},{"est","EST"},{"esth","EST"},
            {"jb","JOB"},{"ps","PSA"},{"psa","PSA"},{"prov","PRO"},{"pro","PRO"},{"prv","PRO"},
            {"eccl","ECC"},{"ecc","ECC"},{"song","SNG"},{"sos","SNG"},{"isa","ISA"},{"is","ISA"},
            {"jer","JER"},{"lam","LAM"},{"ezek","EZK"},{"eze","EZK"},{"dan","DAN"},{"dn","DAN"},
            {"hos","HOS"},{"jl","JOL"},{"am","AMO"},{"obad","OBA"},{"ob","OBA"},{"jon","JON"},
            {"mic","MIC"},{"nah","NAM"},{"hab","HAB"},{"zeph","ZEP"},{"zep","ZEP"},
            {"hag","HAG"},{"zech","ZEC"},{"zec","ZEC"},{"mal","MAL"},
            {"matt","MAT"},{"mat","MAT"},{"mt","MAT"},{"mk","MRK"},{"mrk","MRK"},
            {"lk","LUK"},{"luk","LUK"},{"jn","JHN"},{"joh","JHN"},{"jhn","JHN"},
            {"ac","ACT"},{"rom","ROM"},{"ro","ROM"},{"1cor","1CO"},{"1co","1CO"},
            {"2cor","2CO"},{"2co","2CO"},{"gal","GAL"},{"eph","EPH"},{"phil","PHP"},{"php","PHP"},
            {"col","COL"},{"1thess","1TH"},{"1th","1TH"},{"2thess","2TH"},{"2th","2TH"},
            {"1tim","1TI"},{"1ti","1TI"},{"2tim","2TI"},{"2ti","2TI"},{"tit","TIT"},{"phlm","PHM"},{"phm","PHM"},
            {"heb","HEB"},{"jas","JAS"},{"jm","JAS"},{"1pet","1PE"},{"1pe","1PE"},{"2pet","2PE"},{"2pe","2PE"},
            {"1jn","1JN"},{"1jo","1JN"},{"2jn","2JN"},{"2jo","2JN"},{"3jn","3JN"},{"3jo","3JN"},
            {"jud","JUD"},{"rev","REV"},{"re","REV"}
        };
        if (abbreviations.contains(key)) {
            const auto wanted = abbreviations.value(key);
            for (const auto &book : books()) if (book.book == wanted) return book.book;
        }
        return code == "?" ? QString{} : code;
    };
    const auto match = syntax.match(text);
    if (!match.hasMatch()) {
        // Recognize a range continuing into a second book so it can be refused explicitly.
        static const QRegularExpression crossBook(
            R"(^((?:[123]\s*)?[\p{L}][\p{L}.\s]*?\s*[1-9][0-9]{0,3}(?::[0-9]{1,4}[a-z]?)?)\s*[-–—]\s*((?:[123]\s*)?[\p{L}][\p{L}.\s]*?\s*[1-9][0-9]{0,3}(?::[0-9]{1,4}[a-z]?)?)$)",
            QRegularExpression::CaseInsensitiveOption);
        const auto pair = crossBook.match(text);
        if (pair.hasMatch()) {
            const auto first = reference(pair.captured(1)), last = reference(pair.captured(2));
            if (first.chapter && last.chapter) {
                if (first.book == last.book) {
                    ScriptureReference ref{first.book, first.chapter, first.firstVerse, last.firstVerse,
                                           last.chapter};
                    if (ref.firstVerse.isEmpty() != ref.lastVerse.isEmpty() && last.chapter == first.chapter)
                        return {};
                    return finish(ref);
                }
                ScriptureReference invalid;
                invalid.problem = "Passages that continue into another book are not supported. "
                                  "Open each book's portion separately.";
                return invalid;
            }
        }
        return {};
    }
    const auto code = bookCode(match.captured(1));
    if (code.isEmpty()) return {};
    ScriptureReference ref{code, match.captured(2).toInt(), match.captured(3).toLower(), {}};
    const auto endChapter = match.captured(4), endVerse = match.captured(5).toLower();
    if (!endVerse.isEmpty()) {
        if (!endChapter.isEmpty()) {
            ref.endChapter = endChapter.toInt();
            ref.lastVerse = endVerse;
        } else if (ref.firstVerse.isEmpty()) {
            // "John 3-4" is a chapter range.
            if (!endVerse.toInt() || endVerse.back().isLetter()) return {};
            ref.endChapter = endVerse.toInt();
        } else {
            ref.lastVerse = endVerse;
        }
    }
    return finish(ref);
}

SearchPage ScriptureEngine::search(const SearchRequest &request) {
    SearchPage result;
    if (!db.isOpen()) {
        result.error = message.isEmpty() ? QString("Scripture database unavailable.") : message;
        return result;
    }
    const auto input = request.query.trimmed();
    if (input.isEmpty()) return result;
    if (input.size() > 256 || request.page < 0 || request.page >= SearchRequest::maxPages) {
        result.error = "Search limit exceeded.";
        return result;
    }
    const auto ref = reference(input);
    QString from = " FROM verses v JOIN books b ON b.code=v.book_code "
                   "JOIN translations t ON t.id=v.translation_id";
    QStringList predicates;
    QList<QVariant> bindings;
    auto filter = [&](const QString &expression, const QVariant &value) {
        predicates.append(expression);
        bindings.append(value);
    };
    if (!request.translation.isEmpty()) filter("v.translation_id=?", request.translation);
    if (!request.testament.isEmpty()) filter("b.testament=?", request.testament);
    if (!request.book.isEmpty()) filter("b.code=?", request.book);

    if (!ref.problem.isEmpty()) {
        result.error = ref.problem;
        return result;
    }
    if (ref.crossChapter()) {
        // Both endpoints must exist in the translation; a missing endpoint yields no rows.
        filter("v.book_code=?", ref.book);
        auto endpoint = [&](int chapter, const QString &verse, bool end) {
            const QString base = " FROM verses WHERE translation_id=v.translation_id AND book_code=? AND chapter=?";
            bindings << ref.book << chapter;
            if (verse.isEmpty()) return QString("(SELECT %1(source_order)").arg(end ? "max" : "min") + base + ')';
            bindings << verse;
            return "(SELECT source_order" + base + " AND verse_label=?)";
        };
        const auto first = endpoint(ref.chapter, ref.firstVerse, false);
        const auto last = endpoint(ref.endChapter, ref.lastVerse, true);
        predicates.append("v.source_order BETWEEN " + first + " AND " + last);
    } else if (ref.chapter) {
        filter("v.book_code=?", ref.book);
        filter("v.chapter=?", ref.chapter);
        if (!ref.lastVerse.isEmpty()) {
            // Prefer an exact publisher verse label (including combined labels).
            // Otherwise both range endpoints must exist in this translation/chapter.
            // A missing endpoint may still resolve when a combined or subdivided label covers it.
            const QString sameChapter = " FROM verses WHERE translation_id=v.translation_id "
                                        "AND book_code=v.book_code AND chapter=v.chapter AND verse_label=?";
            const QString combined = ref.firstVerse + '-' + ref.lastVerse;
            QString firstLabel = ref.firstVerse, lastLabel = ref.lastVerse;
            if (!request.translation.isEmpty()) {
                const auto covering = [&](const QString &wanted) {
                    QSqlQuery labels(db);
                    labels.prepare("SELECT verse_label FROM verses WHERE translation_id=? AND book_code=? AND chapter=? "
                                   "ORDER BY source_order");
                    labels.addBindValue(request.translation);
                    labels.addBindValue(ref.book);
                    labels.addBindValue(ref.chapter);
                    if (!labels.exec()) return wanted;
                    bool exact = false;
                    QString covered;
                    static const QRegularExpression span(R"(^([0-9]{1,4})[a-z]?(?:[-–]([0-9]{1,4})[a-z]?)?$)");
                    const auto want = span.match(wanted);
                    if (!want.hasMatch()) return wanted;
                    const int target = want.captured(1).toInt();
                    while (labels.next()) {
                        const auto label = labels.value(0).toString();
                        if (label == wanted) exact = true;
                        const auto match = span.match(label);
                        if (!match.hasMatch()) continue;
                        const int first = match.captured(1).toInt();
                        const int last = match.captured(2).isEmpty() ? first : match.captured(2).toInt();
                        if (covered.isEmpty() && target >= first && target <= last) covered = label;
                    }
                    return exact || covered.isEmpty() ? wanted : covered;
                };
                firstLabel = covering(ref.firstVerse);
                lastLabel = covering(ref.lastVerse);
            }
            filter("(v.verse_label=? OR (NOT EXISTS(SELECT 1" + sameChapter +
                   ") AND v.source_order BETWEEN (SELECT source_order" + sameChapter +
                   ") AND (SELECT source_order" + sameChapter + ")))", combined);
            bindings << combined << firstLabel << lastLabel;
        } else if (!ref.firstVerse.isEmpty()) {
            // Match the publisher label, or a combined/subdivided label that covers the requested verse
            // when this translation has no exact label. This follows ScriptureEngine::passage().
            QStringList covered;
            QSqlQuery labels(db);
            QString sql = "SELECT DISTINCT verse_label FROM verses WHERE book_code=? AND chapter=?";
            if (!request.translation.isEmpty()) sql += " AND translation_id=?";
            labels.prepare(sql);
            labels.addBindValue(ref.book);
            labels.addBindValue(ref.chapter);
            if (!request.translation.isEmpty()) labels.addBindValue(request.translation);
            static const QRegularExpression span(R"(^([0-9]{1,4})[a-z]?(?:[-–]([0-9]{1,4})[a-z]?)?$)");
            const auto want = span.match(ref.firstVerse);
            if (want.hasMatch() && labels.exec()) {
                const int target = want.captured(1).toInt();
                while (labels.next()) {
                    const auto label = labels.value(0).toString();
                    if (label == ref.firstVerse) continue;
                    const auto match = span.match(label);
                    if (!match.hasMatch()) continue;
                    const int first = match.captured(1).toInt();
                    const int last = match.captured(2).isEmpty() ? first : match.captured(2).toInt();
                    if (target >= first && target <= last && !covered.contains(label)) covered.append(label);
                }
            }
            if (covered.isEmpty()) {
                filter("v.verse_label=?", ref.firstVerse);
            } else {
                QStringList marks;
                for (int i = 0; i < covered.size(); ++i) marks << "?";
                predicates.append("(v.verse_label=? OR (NOT EXISTS(SELECT 1 FROM verses exact "
                                  "WHERE exact.translation_id=v.translation_id AND exact.book_code=v.book_code "
                                  "AND exact.chapter=v.chapter AND exact.verse_label=?) AND v.verse_label IN (" +
                                  marks.join(',') + ")))");
                bindings << ref.firstVerse << ref.firstVerse;
                for (const auto &label : covered) bindings << label;
            }
        }
    } else {
        const auto expression = compileQuery(input);
        if (expression.isEmpty()) {
            result.error = "Enter words, a quoted phrase, a prefix, or a Scripture reference. "
                           "Use uppercase AND, OR and NOT between operands.";
            return result;
        }
        // CROSS JOIN fixes the order: text index first. SQLite 3.46 (Debian 13) otherwise scans every
        // verse and probes the index for each one, which takes seconds.
        from = " FROM verse_fts CROSS JOIN verses v ON v.id=verse_fts.rowid "
               "CROSS JOIN books b ON b.code=v.book_code CROSS JOIN translations t ON t.id=v.translation_id";
        filter("verse_fts MATCH ?", expression);
    }

    from += " WHERE " + predicates.join(" AND ");
    auto execute = [&](QSqlQuery &query, const QString &sql, const QList<QVariant> &values) {
        if (query.prepare(sql)) {
            for (const auto &value : values) query.addBindValue(value);
            if (query.exec()) return true;
        }
        result.error = "Search failed. " + query.lastError().text();
        return false;
    };
    QSqlQuery count(db);
    // Global indexed counts need row existence and MATCH, but no book or edition labels.
    const bool allIndexed = !ref.chapter && request.translation.isEmpty() &&
                            request.testament.isEmpty() && request.book.isEmpty();
    const QString countFrom = allIndexed
        ? " FROM verse_fts CROSS JOIN verses v ON v.id=verse_fts.rowid WHERE verse_fts MATCH ?"
        : from;
    if (!execute(count, "SELECT count(*)" + countFrom, bindings) || !count.next()) return result;
    result.total = count.value(0).toInt();
    count.finish();
    if (!result.total) return result;

    QSqlQuery query(db);
    const QString marked = ref.chapter ? "''" : "highlight(verse_fts,0,char(1),char(2))";
    const QString rank = request.relevance && !ref.chapter ? "rank," : "";
    bindings << SearchRequest::pageSize << request.page * SearchRequest::pageSize;
    if (!execute(query, "SELECT t.id,t.name,b.code,b.name,v.chapter,v.verse_label,v.text," + marked +
                 from + " ORDER BY " + rank +
                 "b.canonical_order,v.chapter,v.source_order,t.id LIMIT ? OFFSET ?", bindings))
        return result;
    while (query.next()) {
        result.hits.append({query.value(0).toString(), query.value(1).toString(),
                            query.value(2).toString(), query.value(3).toString(),
                            query.value(4).toString(), query.value(5).toString(),
                            query.value(6).toString(), query.value(7).toString()});
    }
    return result;
}
