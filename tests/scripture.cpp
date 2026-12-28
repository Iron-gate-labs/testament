#include "scriptureengine.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTextStream>
#include <algorithm>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTextStream log(stdout);
    int failures = 0;
    auto check = [&](bool ok, const char *test) {
        log << (ok ? "PASS " : "FAIL ") << test << Qt::endl;
        failures += !ok;
    };
    QTemporaryDir temp;
    ScriptureEngine engine;
    check(temp.isValid() && !engine.open(temp.filePath("missing.db")), "missing database");
    const auto path = app.arguments().value(1);
    check(engine.open(path), "read-only WEB database");
    const auto books = engine.books();
    check(books.size() == 66 && books.first().book == "GEN" && books.last().book == "REV",
          "canonical book order");
    const auto chapters = engine.chapters("engwebp");
    check(chapters.size() == 1189 && chapters.value(49).chapter == 50 &&
          chapters.value(50).book == "EXO" && chapters.value(50).chapter == 1,
          "canonical chapter order and cross-book boundary");
    check(engine.readChapter("engwebp", chapters.value(0)).size() == 31, "chapter retrieval");
    check(engine.readChapter("absent", chapters.value(0)).isEmpty(), "unknown translation");
    check(engine.reference("Ps 23").book == "PSA" && engine.reference("Matt 11:28").firstVerse == "28"
          && engine.reference("1 Corinthians 13").book == "1CO"
          && engine.reference("Romans 8:28-39").lastVerse == "39"
          && engine.reference("Jo 3").book.isEmpty()
          && engine.reference("Jn 3:16").book == "JHN" && engine.reference("Jn 3:16").firstVerse == "16"
          && engine.reference("Genesis 1").book == "GEN" && engine.reference("Genesis 1").chapter == 1
          && engine.reference("Psalm 23").book == "PSA",
          "book names, aliases, ranges and ambiguity");
    auto search = [&](QString query, bool relevance = false) {
        QElapsedTimer timer;
        timer.start();
        auto page = engine.search({query, "engwebp", {}, {}, relevance});
        log << query << " | " << page.total << " hits | " << timer.nsecsElapsed() / 1000000.0
            << " ms | " << page.error << Qt::endl;
        return page;
    };
    auto faith = search("faith");
    check(faith.total == 232 && faith.hits.size() == 50 && faith.hits.first().html().contains("<span"),
          "indexed word, count, page size and highlighting");
    check(search("\"fear not\"").total == 0 && search("\"in the beginning\"").total > 0 &&
          search("\"beginning the in\"").total == 0, "exact phrase and token order");
    check(search("faith AND works").total > 0 &&
          search("faith OR works", true).total > faith.total &&
          search("love NOT money").total < search("love").total, "Boolean operators and rank");
    check(search("faith works").total == search("faith AND works").total, "implicit AND");
    check(search("forgive*").total >= search("forgive").total, "prefix");
    check(search("faith AND").error.size() && search("\"fear").error.size()
          && search("faith:works").error.size(), "malformed expressions");
    check(search("John 3:16").total == 1 && search("Romans 8:28-39").total == 12
          && search("Isaiah 53:5").total == 1 && search("Ps 23").total == 6
          && search("Matt 11:28").total == 1 && search("1 Corinthians 13").total == 13,
          "exact verse, chapter and range lookups");
    check(search("John.3.16").total == 1 &&
          search("Bible:1Cor.13").total == 13 &&
          search("Bible:Rom.8.28-Rom.8.39").total == 12 &&
          engine.reference("Exod.4.27-Exod.5.1").firstVerse == "27" &&
          engine.reference("Exod.4.27-Exod.5.1").endChapter == 5 &&
          engine.reference("Exod.4.27-Exod.5.1").lastVerse == "1",
          "publisher OSIS chapter, verse, range and cross-chapter range");
    {
        const auto john = engine.reference("John 3:35–4:3");
        const auto plain = engine.reference("John 3:35-4:3");
        const auto osis = engine.reference("Bible:John.3.35-John.4.3");
        check(john.book == "JHN" && john.chapter == 3 && john.firstVerse == "35" && john.endChapter == 4 &&
              john.lastVerse == "3" && plain.endChapter == 4 && osis.endChapter == 4 && osis.lastVerse == "3",
              "cross-chapter range parsing in prose, ASCII and OSIS forms");
        const auto chaptersRange = engine.reference("John 3-4");
        const auto spelled = engine.reference("John 3:35 – John 4:3");
        check(chaptersRange.endChapter == 4 && chaptersRange.firstVerse.isEmpty() && chaptersRange.lastVerse.isEmpty() &&
              spelled.endChapter == 4 && spelled.lastVerse == "3", "chapter ranges and repeated book names");
        const auto reversed = engine.reference("John 4:3-3:35");
        const auto backwards = engine.reference("John 3:18-16");
        const auto books = engine.reference("Gen 50:26-Exod 1:1");
        const auto osisBooks = engine.reference("Gen.50.26-Exod.1.1");
        check(!reversed.chapter && !reversed.problem.isEmpty() && !backwards.chapter && !backwards.problem.isEmpty() &&
              !books.chapter && books.problem.contains("another book") && osisBooks.problem.contains("another book"),
              "reversed and cross-book ranges are refused with an explanation");
        const auto single = engine.passage("engwebp", engine.reference("John 3:16"));
        const auto short_ = engine.passage("engwebp", engine.reference("John 3:16-18"));
        const auto cross = engine.passage("engwebp", john);
        const auto whole = engine.passage("engwebp", engine.reference("John 3"));
        const auto several = engine.passage("engwebp", engine.reference("John 3:35-6:2"));
        check(single.error.isEmpty() && single.verses.size() == 1 && single.verses.first().label == "16",
              "single verse passage");
        check(short_.verses.size() == 3 && short_.verses.last().label == "18", "John 3:16–18 passage");
        check(cross.error.isEmpty() && cross.verses.size() == 5 && cross.verses.first().chapter == 3 &&
              cross.verses.first().label == "35" && cross.verses.last().chapter == 4 && cross.verses.last().label == "3" &&
              cross.plainText().startsWith("3:35 ") && cross.plainText().contains("\n4:1 "),
              "John 3:35–4:3 spans the chapter boundary in canonical order");
        check(whole.verses.size() == 36 && several.verses.size() == 2 + 54 + 47 + 2 &&
              several.verses.last().chapter == 6, "whole chapter and multi-chapter passages");
        const auto missing = engine.passage("engwebp", engine.reference("John 3:35-4:99"));
        const auto missingChapter = engine.passage("engwebp", engine.reference("John 21-22"));
        const auto absent = engine.passage("absent", john);
        check(missing.verses.isEmpty() && missing.error.contains("4:99") && missingChapter.verses.isEmpty() &&
              missingChapter.error.contains("22") && absent.verses.isEmpty() && !absent.error.isEmpty(),
              "missing endpoints are reported rather than truncated");
        check(search("John 3:35-4:3").total == 5 && search("Bible:John.3.35-John.4.3").total == 5 &&
              search("John 3-4").total == 36 + 54 && search("Gen 50:26-Exod 1:1").error.contains("another book"),
              "search resolves cross-chapter ranges and refuses cross-book ranges");
        check(engine.compareVerses("engwebp", "JHN", 4, "3", "JHN", 3, "35") == 1 &&
              engine.compareVerses("engwebp", "JHN", 3, "35", "JHN", 4, "3") == -1, "canonical verse ordering");
    }
    const auto second = engine.search({"faith", "engwebp", {}, {}, false, 1});
    check(second.total == faith.total && second.hits.size() == 50 &&
          second.hits.first().citation() != faith.hits.first().citation(), "pagination");
    check(engine.search({"faith", "engwebp", "NT", "GEN"}).total == 0 &&
          engine.search({"faith", "absent", {}, {}}).total == 0, "testament, book and translation filters");

    const auto fixture = temp.filePath("synthetic.sqlite");
    check(QFile::copy(path, fixture), "disposable Scripture fixture");
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", "fixture");
        db.setDatabaseName(fixture);
        check(db.open(), "open fixture for writing");
        QSqlQuery sql(db);
        auto exec = [&](const QString &statement) {
            const bool ok = sql.exec(statement);
            if (!ok) log << sql.lastError().text() << Qt::endl;
            return ok;
        };
        check(exec("INSERT INTO translations SELECT 'synthetic','Synthetic test fixture',edition,license,source,about_html FROM translations") &&
              exec("INSERT INTO verses(translation_id,book_code,chapter,verse_label,source_order,text) "
                   "VALUES('synthetic','GEN',1,'2-4',1,'café <b> & text'),"
                   "('synthetic','GEN',1,'7a',2,'日本語')") &&
              exec("INSERT INTO verse_fts(verse_fts) VALUES('rebuild')"), "seed synthetic translation");
    }
    QSqlDatabase::removeDatabase("fixture");
    check(engine.open(fixture) && engine.translations().size() == 2, "multiple translation selection");
    const auto accented = engine.search({"café", "synthetic", {}, {}});
    check(accented.total == 1 && accented.hits.value(0).html().contains("&lt;b&gt; &amp;") &&
          engine.search({"日本語", "synthetic", {}, {}}).total == 1, "Unicode and HTML escaping");
    check(engine.search({"Gen 1:2-4", "synthetic", {}, {}}).total == 1 &&
          engine.search({"Gen 1:3", "synthetic", {}, {}}).total == 1 &&
          engine.search({"Gen 1:3", "synthetic", {}, {}}).hits.value(0).verse == "2-4" &&
          engine.passage("synthetic", engine.reference("Gen 1:3")).verses.value(0).label == "2-4" &&
          engine.search({"Gen 1:7a", "synthetic", {}, {}}).total == 1, "combined publisher labels resolve like passage lookup");
    const auto combined = app.arguments().value(2);
    if (!combined.isEmpty()) {
        check(engine.open(combined) && engine.translations().size() == 2, "qualified WEB+ASV snapshot");
        const auto asv = engine.search({"faith", "eng-asv", {}, {}});
        check(asv.total == 230 && engine.search({"faith", "engwebp", {}, {}}).total == 232,
              "independent ASV/WEB FTS qualification");
        const auto blank = engine.search({"Matt 17:21", "eng-asv", {}, {}});
        check(blank.total == 1 && blank.hits.value(0).text.isEmpty(), "ASV publisher empty record preserved");
        const auto brackets = engine.search({"Gen 1:11", "eng-asv", {}, {}});
        check(brackets.hits.value(0).text.contains("[and]"), "ASV publisher brackets preserved");
        for (const auto &request : QList<SearchRequest>{
                 {"faith", "engwebp"}, {"\"fear not\"", "eng-asv"},
                 {"faith AND works", {}}, {"love NOT money", {}}, {"forgive*", {}},
                 {"Romans 8:28-39", {}}, {"faith OR works", {}, {}, {}, true}, {"the", {}}}) {
            QList<double> measurements;
            int count = 0;
            bool success = true;
            for (int attempt = 0; attempt < 20; ++attempt) {
                QElapsedTimer timer;
                timer.start();
                ScriptureEngine connection;
                success &= connection.open(combined);
                const auto result = connection.search(request);
                measurements.append(timer.nsecsElapsed() / 1000000.0);
                success &= result.error.isEmpty();
                count = result.total;
            }
            std::sort(measurements.begin(), measurements.end());
            log << "BENCH " << request.query << " | " << count << " hits | median "
                << (measurements[9] + measurements[10]) / 2 << " ms | p95 "
                << measurements[18] << " ms | max " << measurements.last() << " ms" << Qt::endl;
            failures += !success;
        }
    }
    const auto expanded = app.arguments().value(3);
    check(engine.open(expanded) && engine.translations().size() == 3, "qualified WEB+ASV+YLT snapshot");
    check(engine.chapters("engylt").size() == 1189 && engine.search({"faith", "engylt"}).total == 228 &&
          engine.search({"John 3:16", "engylt"}).hits.value(0).text.contains("did so love"),
          "YLT chapter, source text and index qualification");
    QElapsedTimer chapterTimer;
    chapterTimer.start();
    const ScriptureChapter psalm{"PSA", "Psalms", "OT", 19, 119};
    for (int i = 0; i < 50; ++i)
        if (engine.readChapter("engwebp", psalm).size() != 176) ++failures;
    log << "Psalm 119 mean chapter retrieval " << chapterTimer.nsecsElapsed() / 50000000.0 << " ms" << Qt::endl;
    QList<double> common;
    for (int i = 0; i < 20; ++i) {
        QElapsedTimer timer;
        timer.start();
        ScriptureEngine connection;
        if (!connection.open(expanded) || !connection.search({"the"}).error.isEmpty()) ++failures;
        common.append(timer.nsecsElapsed() / 1000000.0);
    }
    std::sort(common.begin(), common.end());
    log << "Three-edition the median " << (common[9] + common[10]) / 2 << " ms" << Qt::endl;
    const auto darby = app.arguments().value(4);
    check(engine.open(darby) && engine.translations().size() == 4 &&
          engine.chapters("engDBY").size() == 1189 && engine.search({"faith","engDBY"}).total == 230,
          "qualified Darby release and index");
    QList<double> fourEdition;
    int hits = 0;
    for (int i = 0; i < 20; ++i) {
        QElapsedTimer timer;
        timer.start();
        ScriptureEngine connection;
        if (!connection.open(darby)) ++failures;
        const auto page = connection.search({"the"});
        hits = page.total;
        if (!page.error.isEmpty() || hits <= 47061) ++failures;
        fourEdition.append(timer.nsecsElapsed() / 1000000.0);
    }
    std::sort(fourEdition.begin(), fourEdition.end());
    log << "Four-edition the median " << (fourEdition[9] + fourEdition[10]) / 2
        << " ms | " << hits << " hits" << Qt::endl;
    const auto webster = app.arguments().value(5);
    check(engine.open(webster) && engine.translations().size() == 5 &&
          engine.chapters("engwebster").size() == 1189 &&
          engine.search({"faith", "engwebster"}).total == 231,
          "qualified Noah Webster release and index");
    const auto greek = app.arguments().value(6);
    check(engine.open(greek) && engine.chapters("sblgnt").size() == 260 &&
          engine.search({"λόγος", "sblgnt"}).total > 0, "SBLGNT corpus and Greek FTS");
    const auto words = engine.originalWords("sblgnt", "MAT", 1, "1");
    check(words.size() == 8 && words.value(0).surface == QString::fromUtf8("Βίβλος") &&
          words.value(0).lemma == QString::fromUtf8("βίβλος") &&
          words.value(0).morphology == "----NSF-", "source-verified Greek word and annotation");
    check(!engine.lemmaOccurrences("sblgnt", words.value(0).lemma).isEmpty() &&
          engine.lemmaOccurrences("engwebp", words.value(0).lemma).isEmpty(), "lemma occurrences are edition-specific");
    const auto pericope = engine.originalWords("sblgnt", "JHN", 8, "1");
    check(!pericope.isEmpty() && pericope.value(0).lemma.isEmpty(),
          "publisher additions retained without assumed older annotations");
    const auto oshb = app.arguments().value(7);
    const auto genesis = ScriptureChapter{"GEN","Genesis","OT",1,1};
    check(engine.open(oshb) && engine.chapters("oshb").size() == 929 &&
          engine.readChapter("oshb", genesis).value(0).second.contains(QString::fromUtf8("בְּ/רֵאשִׁ֖ית")),
          "OSHB reader edition preserves publisher segmentation and diacritics");
    check(engine.open(app.arguments().value(8)) && engine.translations().size() == 8 &&
          engine.chapters("fraLSG").size() == 1189 && engine.search({"foi", "fraLSG"}).total == 235,
          "Louis Segond French edition and indexed search");
    {
        // Translation-specific versification: Louis Segond has no Acts 19:41.
        ScriptureEngine segond;
        const bool opened = segond.open(app.arguments().value(8));
        const auto range = segond.reference("Acts 19:40-20:1");
        const auto english = segond.passage("engwebp", range);
        const auto french = segond.passage("fraLSG", range);
        const auto absentStart = segond.passage("fraLSG", segond.reference("Acts 19:41-20:1"));
        check(opened && english.verses.size() == 3 && french.verses.size() == 2 &&
              french.verses.last().chapter == 20 && absentStart.verses.isEmpty() && absentStart.error.contains("19:41"),
              "cross-chapter passages follow each translation's versification");
    }
    return failures ? 1 : 0;
}
