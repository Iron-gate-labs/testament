#include "scriptureinstall.h"
#include "scriptureengine.h"
#include "transferqueue.h"
#include <QEventLoop>
#include <QTimer>
#include <QElapsedTimer>
#include <cstdio>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QTemporaryDir>
#include <QSqlDatabase>
#include <QSqlQuery>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc == 5 && QByteArray(argv[1]) == "--publish-rv1909") {
        // Release tooling: add the reviewed local RV1909 archive to a bundle database through the
        // application's own reviewed installer, so the result matches an in-app installation.
        QString error;
        const bool ok = installReviewedScripture(QString::fromLocal8Bit(argv[2]), QString::fromLocal8Bit(argv[3]),
                                                 QString::fromLocal8Bit(argv[4]), error);
        std::fputs(ok ? "published spaRV1909\n" : (error + "\n").toLocal8Bit().constData(), ok ? stdout : stderr);
        return ok ? 0 : 1;
    }
    if (argc != 3 && argc != 4)
        return 1;
    QTemporaryDir profile;
    const auto output = profile.filePath("installed.sqlite");
    QFile wrong(profile.filePath("wrong.zip"));
    if (!wrong.open(QIODevice::WriteOnly) || wrong.write("bad") != 3)
        return 2;
    wrong.close();
    QString source = QString::fromLocal8Bit(argv[2]);
    QElapsedTimer timer;
    TransferQueue queue(profile.filePath("staging"));
    if (argc == 4) {
        const QUrl url(QString::fromLocal8Bit(argv[3]));
        if (url != QUrl("https://ebible.org/Scriptures/spaRV1909_vpl.zip"))
            return 9;
        const auto id = queue.addUrl(url,reviewedScriptureDigest(),false,4403456);
        if (id.isEmpty() || queue.jobs().front().state != "Queued" || queue.activeCount())
            return 10;
        QEventLoop loop;
        QTimer::singleShot(25000,&loop,&QEventLoop::quit);
        QObject::connect(&queue,&TransferQueue::changed,&loop,[&] {
            const auto state = queue.jobs().front().state;
            if (state == "Completed" || state == "Failed") loop.quit();
        });
        timer.start();
        if (!queue.start(id)) return 11;
        if (queue.activeCount()) loop.exec();
        source = queue.verifiedPath(id);
        if (source.isEmpty()) {
            std::fprintf(stderr,"%s\n",qPrintable(queue.jobs().front().error));
            return 12;
        }
        std::printf("Shared queue HTTPS and stage verification: %lld ms\n",static_cast<long long>(timer.elapsed()));
    }
    QString error;
    if (installReviewedScripture(wrong.fileName(), argv[1], output, error) || QFile::exists(output))
        return 3;
    timer.start();
    if (!installReviewedScripture(source, argv[1], output, error)) {
        std::fprintf(stderr,"%s\n",qPrintable(error));
        return 4;
    }
    std::printf("Snapshot install and FTS validation: %lld ms\n",static_cast<long long>(timer.elapsed()));
    if (installReviewedScripture(source, argv[1], output, error))
        return 5;
    auto db = QSqlDatabase::addDatabase("QSQLITE");
    db.setConnectOptions("QSQLITE_OPEN_READONLY");
    db.setDatabaseName(output);
    if (!db.open())
        return 6;
    QSqlQuery query(db);
    if (!query.exec("SELECT count(*),count(distinct translation_id) FROM verses") ||
        !query.next() || query.value(0).toInt() != 248932 || query.value(1).toInt() != 9)
        return 7;
    if (!query.exec("SELECT count(*) FROM verse_fts JOIN verses ON verses.id=verse_fts.rowid "
                    "WHERE verse_fts MATCH 'Jehová' AND translation_id='spaRV1909'") ||
        !query.next() || query.value(0).toInt() <= 0)
        return 8;
    ScriptureEngine engine;
    if (!engine.open(output) || engine.translations().size()!=9 ||
        engine.chapters("spaRV1909").size()!=1189 ||
        engine.readChapter("spaRV1909",{"GEN",{}, {},1,1}).size()!=31 ||
        engine.readChapter("engwebp",{"GEN",{}, {},1,1}).size()!=31)
        return 13;
    if (argc==4) return 0;
    const QByteArray verses("GEN 1:1a Synthetic fixture A\nGEN 1:1b Synthetic fixture B\n");
    const auto digest=QString::fromLatin1(QCryptographicHash::hash(verses,QCryptographicHash::Sha256).toHex());
    const ScriptureEditionManifest fixture{"synthetic06g3","Synthetic test edition","Fixture","Synthetic fixture",
        "https://example.invalid/fixture","Generated test rows","fixture.vpl",digest,digest,{},2,1,1};
    const auto synthetic=profile.filePath("synthetic.sqlite");
    if (!publishScriptureEdition(fixture,verses,output,synthetic,error)) return 14;
    ScriptureEngine other;
    if (!other.open(synthetic) || other.translations().size()!=10 ||
        other.readChapter("synthetic06g3",{"GEN",{},{},1,1}).last().first!="1b")
        return 15;
    auto invalid=fixture;
    const QByteArray duplicate("GEN 1:1 fixture\nGEN 1:1 duplicate\n");
    invalid.verseDigest=QString::fromLatin1(QCryptographicHash::hash(duplicate,QCryptographicHash::Sha256).toHex());
    const auto rejected=profile.filePath("rejected.sqlite");
    if (publishScriptureEdition(invalid,duplicate,output,rejected,error) || QFile::exists(rejected))
        return 16;
    return 0;
}
