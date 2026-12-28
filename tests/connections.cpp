#include "connectionstore.h"
#include "sourcedconnections.h"
#include <QElapsedTimer>

#include <QCoreApplication>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTextStream>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir temp;
    const auto path = temp.filePath("connections.sqlite");
    QTextStream log(stdout);
    int failures = 0;
    auto check = [&](bool condition, const char *label) {
        log << (condition ? "PASS " : "FAIL ") << label << Qt::endl;
        failures += !condition;
    };
    ConnectionStore store;
    check(temp.isValid() && store.open(path), "Connections migration");
    const StudyPassage origin{"engwebp", "GEN", 1, "1"}, target{"eng-asv", "JHN", 1, "1"};
    check(store.related(origin).isEmpty(), "no invented entries in new store");
    check(store.addPersonal(origin, target, "Synthetic test <notes>"), "personal connection write");
    check(store.open(path), "reopen versioned store");
    const auto rows = store.related(origin);
    check(rows.size() == 1 && rows.first().editorialNotes == "Synthetic test <notes>" &&
          rows.first().verification.contains("Unverified") && rows.first().target.translation == "eng-asv",
          "personal provenance and target versification persist");
    PassageConnection accepted{origin, target, "Thematic relationship", "Fixture publisher",
                               "Fixture evidence", "", "Unreviewed", "1", "Synthetic fixture"};
    auto broken = accepted;
    broken.target.chapter = 0;
    check(!store.addSourced({accepted, broken}) && store.related(origin).size() == 1,
          "failed sourced batch rolls back");
    check(store.addSourced({accepted}) && store.related(origin).size() == 2, "qualified import API preserves origin");
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", "probe");
        db.setDatabaseName(path);
        check(db.open(), "open disposable DB integrity probe");
        QSqlQuery query(db);
        check(query.exec("PRAGMA integrity_check") && query.next() && query.value(0).toString() == "ok",
              "SQLite connection database integrity");
    }
    QSqlDatabase::removeDatabase("probe");
    const auto dataset = app.arguments().value(1);
    check(!findSourcedConnections(temp.filePath("missing"), 1, 1, 1, false).error.isEmpty(),
          "missing optional reference dataset");
    QElapsedTimer timer;
    timer.start();
    const auto outgoing = findSourcedConnections(dataset, 1, 1, 1, false);
    log << "Sourced Genesis 1:1 retrieval " << timer.nsecsElapsed() / 1000000.0 << " ms" << Qt::endl;
    check(outgoing.error.isEmpty() && outgoing.version == "2026-11-23" && outgoing.license == "CC BY 4.0",
          "qualified dataset and provenance");
    bool intact = false;
    for (const auto &link : outgoing.relationships)
        intact |= link.from == "Gen.1.1" && link.to == "Rom.1.19-Rom.1.20";
    check(intact, "publisher range labels preserved");
    const auto incoming = findSourcedConnections(dataset, 45, 1, 20, true, 1);
    bool overlap = false;
    for (const auto &link : incoming.relationships)
        overlap |= link.from == "Gen.1.1" && link.to == "Rom.1.19-Rom.1.20";
    const auto romans = findSourcedConnections(dataset, 1, 1, 1, false, 0, 45);
    check(!romans.relationships.isEmpty() && romans.relationships.first().to.startsWith("Rom."),
          "related book filter");
    check(overlap, "incoming query overlaps target range and respects Testament filter");
    const auto weighted=findSourcedConnections(dataset,1,1,1,false,0,0,20);
    const auto suppressed=findSourcedConnections(dataset,1,1,1,false,0,0,1000000);
    bool obeysFilter=weighted.error.isEmpty() && !weighted.relationships.isEmpty();
    for (const auto &link : weighted.relationships) obeysFilter &= link.votes>=20;
    check(obeysFilter && suppressed.error.isEmpty() && suppressed.relationships.isEmpty(),
          "publisher weight filter applies before limiting results");
    check(!findSourcedConnections(dataset, 1, 0, 1, false).error.isEmpty(), "invalid reference rejected");
    return failures ? 1 : 0;
}
