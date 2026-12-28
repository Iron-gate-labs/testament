#include "referenceworks.h"
#include "hebrewtext.h"
#include "localmedia.h"
#include <QFile>
#include <QFileInfo>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTextStream>
#include <QTemporaryDir>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>

int main(int argc, char **argv) {
    QCoreApplication app(argc,argv);
    QTextStream log(stdout);
    bool pass = true;
    auto check = [&](bool ok, const char *name) {
        log << (ok ? "PASS " : "FAIL ") << name << Qt::endl;
        pass &= ok;
    };
    const auto path = app.arguments().value(1);
    const auto chapters = listArticles(path,"henry",{},"GEN",1);
    const auto commentary = readArticle(path,"henry",chapters.value(0).id);
    check(chapters.size() == 1 && commentary.chapter == 1 && commentary.book == "GEN" &&
          commentary.author == "Matthew Henry" && commentary.refs.contains("Bible:Gen.1"),
          "chapter-linked commentary preserves citations and attribution");
    const auto completion = app.arguments().value(3);
    const auto revelation = listArticles(completion,"henry",{},"REV",22);
    const auto shifted = listArticles(completion,"henry",{},"2CH",28);
    check(revelation.size()==1 && readArticle(completion,"henry",revelation.first().id).refs.contains("Rev.22"),
          "full commentary reaches Revelation 22");
    check(shifted.size()==1 && readArticle(completion,"henry",shifted.first().id).refs.startsWith("Bible:2Chr.27"),
          "printed chapter routing preserves conflicting publisher tags");
    QElapsedTimer timer;
    timer.start();
    const auto matches = listArticles(path,"henry","creation");
    log << "Henry creation lookup " << timer.nsecsElapsed()/1000000.0 << " ms" << Qt::endl;
    check(!matches.isEmpty() && matches.size() <= 80, "bounded commentary text search");
    // Dictionary behaviour is exercised on an isolated synthetic dictionary, so the suite does not
    // depend on held review content (Easton). 124 entries give one full page of 80 and a last page of 44.
    QTemporaryDir temp;
    const auto dictionaryPath = temp.filePath("synthetic-dictionary.sqlite");
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", "synthetic-dictionary");
        db.setDatabaseName(dictionaryPath);
        bool built = db.open();
        QSqlQuery sql(db);
        for (const auto *statement : {
                 "PRAGMA application_id=1414746167", "PRAGMA user_version=1",
                 "CREATE TABLE sources(id TEXT PRIMARY KEY,title TEXT NOT NULL, author TEXT NOT NULL,"
                 " edition TEXT NOT NULL, license TEXT NOT NULL, url TEXT NOT NULL, digest TEXT NOT NULL)",
                 "CREATE TABLE articles(id INTEGER PRIMARY KEY, module TEXT NOT NULL REFERENCES sources(id),"
                 " publisher_id TEXT NOT NULL,title TEXT NOT NULL,body TEXT NOT NULL,book TEXT NOT NULL,"
                 " chapter INTEGER NOT NULL,source_refs TEXT NOT NULL, UNIQUE(module,publisher_id))",
                 "CREATE VIRTUAL TABLE article_fts USING fts5(title,body,content=articles,content_rowid=id)",
                 "INSERT INTO sources VALUES('synthetic','Synthetic Dictionary','Fixture','1897 synthetic edition',"
                 "'Public domain','https://example.invalid/fixture','0')"})
            if (!sql.exec(QString::fromLatin1(statement))) {
                built = false;
                log << "fixture statement failed: " << sql.lastError().text() << Qt::endl;
            }
        for (int i = 0; i < 124; ++i) {
            sql.prepare("INSERT INTO articles(module,publisher_id,title,body,book,chapter,source_refs) VALUES(?,?,?,?,?,?,?)");
            sql.addBindValue("synthetic");
            sql.addBindValue(QString("entry-%1").arg(i, 3, 10, QChar('0')));
            sql.addBindValue(i == 0 ? QString("Aaron") : QString("Entry %1").arg(i, 3, 10, QChar('0')));
            sql.addBindValue(i == 0 ? QString("Aaron, the elder brother of Moses.") : QString("Synthetic article %1.").arg(i));
            sql.addBindValue(QStringLiteral(""));   // book (empty string, not NULL)
            sql.addBindValue(0);
            sql.addBindValue(QStringLiteral(""));   // source_refs
            if (!sql.exec()) {
                built = false;
                log << "fixture insert failed: " << sql.lastError().text() << Qt::endl;
                break;
            }
        }
        built &= sql.exec("INSERT INTO article_fts(article_fts) VALUES('rebuild')");
        sql.finish();
        db.close();
        check(built, "isolated synthetic dictionary fixture");
    }
    QSqlDatabase::removeDatabase("synthetic-dictionary");
    const auto terms = listArticles(dictionaryPath,"synthetic","aaron");
    const auto term = readArticle(dictionaryPath,"synthetic",terms.value(0).id);
    check(terms.size() == 1 && term.body.contains("Aaron",Qt::CaseInsensitive) &&
          term.edition.contains("1897") && term.license == "Public domain", "dictionary FTS and licensing");
    check(listArticles(dictionaryPath,"synthetic",{}, {},0,0).size() == 80 &&
          listArticles(dictionaryPath,"synthetic",{}, {},0,1).size() == 44, "full and last dictionary pages");
    check(readArticle(dictionaryPath,"unknown",term.id).id.isEmpty() &&
          readArticle(path,"synthetic",term.id).id.isEmpty(), "module identity protects stable IDs");
    check(listArticles(temp.filePath("absent"),"synthetic").isEmpty(), "optional database missing safely");
    // Without the held review databases (a public source archive), the shipped reference data
    // must not carry held works either.
    if (!QFileInfo(app.arguments().value(4)).isFile())
        check(listArticles(path,"easton").isEmpty() && listArticles(path,"henry-concise").isEmpty(),
              "public reference data carries no held works");
    const auto ruth = readHebrewRuth(app.arguments().value(2));
    int words = 0;
    for (const auto &verse : ruth) for (const auto &token : verse.tokens) words += token.word;
    check(ruth.size() == 85 && words == 1294 &&
          ruth.value(0).tokens.value(0).text == "וַ/יְהִ֗י", "Ruth source tokens and combining marks preserved");
    check(ruth.value(0).tokens.value(2).strongs() == "H8199" &&
          ruth.value(0).tokens.value(0).strongs().isEmpty(), "only explicit simple lemma IDs linked");
    const auto hebrewDirectory = QFileInfo(app.arguments().value(2)).absolutePath();
    int chapterCount = 0, verseCount = 0, wordCount = 0;
    for (const auto &book : hebrewBooks()) {
        const auto text = readHebrewBook(hebrewDirectory + '/' + book.osis + ".xml", book);
        check(text.size() == book.verses, "OSHB source book digest and inventory");
        if (text.isEmpty()) continue;
        chapterCount += book.chapters;
        verseCount += text.size();
        for (const auto &verse : text)
            for (const auto &token : verse.tokens) wordCount += token.word;
    }
    check(hebrewBooks().size() == 39 && chapterCount == 929 && verseCount == 23213 && wordCount == 305507,
          "complete pinned OSHB corpus coverage");
    QFile media(temp.filePath("-literal filename.mp4"));
    check(media.open(QIODevice::WriteOnly), "disposable local path fixture");
    media.close();
    const auto local = inspectLocalMedia(media.fileName());
    const auto command = localPlaybackArguments(local);
    check(!local.id.isEmpty() && command.contains("-protocol_whitelist") &&
          command.last() == media.fileName(), "local media argument stays a literal path");
    check(inspectLocalMedia("https://example.invalid/audio.mp3").id.isEmpty() &&
          inspectLocalMedia(temp.path()).id.isEmpty() && localPlaybackArguments({"wrong",local.path,local.title}).isEmpty(),
          "remote, directory and mismatched media targets rejected");
    const auto concise=app.arguments().value(4);
    if (QFileInfo(concise).isFile()) {
        // Held review data (Henry Concise) is present only in review trees, not in public archives.
        const auto genesisArticle=listArticles(concise,"henry-concise",{},"GEN",1);
        check(genesisArticle.size()==1 && !readArticle(concise,"henry-concise",genesisArticle.first().id).body.isEmpty() &&
              !listArticles(concise,"henry-concise","creation").isEmpty(),"Concise commentary source and FTS");
        check(listArticles(concise,"henry-concise",{},"2KI",1).isEmpty() &&
              !listArticles(concise,"henry",{},"2KI",1).isEmpty(),"separate editions retain publisher coverage gap");
    } else {
        log << "SKIP Concise commentary checks: held review data is not part of this source distribution" << Qt::endl;
    }
    return pass ? 0 : 1;
}
