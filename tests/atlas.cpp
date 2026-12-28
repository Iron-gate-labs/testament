#include "atlasdatabase.h"
#include "gazetteer.h"
#include <QElapsedTimer>

#include <QCoreApplication>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTextStream>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir temp;
    const auto path = temp.filePath("atlas.sqlite");
    QTextStream log(stdout);
    int failures = 0;
    auto check = [&](bool condition, const char *label) {
        log << (condition ? "PASS " : "FAIL ") << label << Qt::endl;
        failures += !condition;
    };
    const auto initial = inspectAtlas(path);
    check(temp.isValid() && initial.error.isEmpty() && initial.places == 0, "Atlas starts empty");
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", "atlas-test");
        db.setDatabaseName(path);
        check(db.open(), "open disposable Atlas store");
        QSqlQuery q(db);
        check(q.exec("PRAGMA foreign_keys=ON") &&
              !q.exec("INSERT INTO places VALUES('test','Fixture','Fixture',NULL,NULL,'missing','unknown',1)"),
              "geography requires source attribution");
        check(q.exec("INSERT INTO sources VALUES('test','Synthetic fixture','1','Fixture','')") &&
              !q.exec("INSERT INTO places VALUES('test','Fixture','Fixture',91,0,'test','proposed',1)"),
              "coordinate bounds checked");
        check(q.exec("INSERT INTO places VALUES('test','Fixture','Fixture',NULL,NULL,'test','unknown',1)") &&
              q.exec("INSERT INTO alternate_names VALUES('test','Fixture alias','en')") &&
              q.exec("INSERT INTO scripture_refs VALUES('test','eng-asv','GEN',1,'1','')"),
              "store disputed place without invented coordinates");
    }
    QSqlDatabase::removeDatabase("atlas-test");
    const auto reopened = inspectAtlas(path);
    check(reopened.error.isEmpty() && reopened.places == 1, "reopen Atlas");
    const auto dataset = app.arguments().value(1);
    QElapsedTimer timing;
    timing.start();
    const auto jerusalem = findPlaces(dataset, "Jerusalem");
    log << "Jerusalem search " << timing.nsecsElapsed() / 1000000.0 << " ms" << Qt::endl;
    check(jerusalem.error.isEmpty() && !jerusalem.places.isEmpty() &&
          jerusalem.license == "CC BY 4.0", "geographic name search and attribution");
    auto john = findPlaces(dataset, "Aenon", "JHN", 3);
    check(john.places.size() == 1 && john.places.value(0).hasPoint &&
          !placeReferences(dataset, john.places.value(0).id).isEmpty(), "chapter-to-place and return references");
    auto disputed = findPlaces(dataset, "Adadah");
    check(disputed.places.size() == 1 && disputed.places.value(0).certainty.startsWith("Uncertain"),
          "publisher uncertainty retained");
    check(!findPlaces(temp.filePath("missing")).error.isEmpty(), "missing map dataset handled");
    const auto route = journeyToRome(dataset);
    check(route.size() == 11 && route.first().place.name == "Sidon" &&
          route.last().place.name == "Rome" && route.last().evidence.label == "Acts 28:16",
          "Rome journey follows sourced narrative order");
    check(route.at(1).place.hasPoint && !route.at(6).place.hasPoint &&
          route.at(6).evidence.label == "Acts 28:1", "unmapped stops retain reference without invented point");
    const auto noDataset = journeyToRome(temp.filePath("missing"));
    check(noDataset.size() == route.size() && !noDataset.at(1).place.hasPoint,
          "journey retains textual evidence when gazetteer is unavailable");
    const auto first=atlasJourney(dataset,"acts-first");
    check(first.size()==16 && first.first().place.id==first.last().place.id &&
          first.at(2).place.hasPoint && !first.first().place.hasPoint,
          "Acts 13–14 round trip retains repeated and unmapped stops");
    timing.restart();
    const auto abram=atlasJourney(dataset,"gen-abram");
    const auto jacob=atlasJourney(dataset,"gen-jacob");
    log << "Genesis journey loading " << timing.nsecsElapsed()/1000000.0 << " ms" << Qt::endl;
    check(abram.size()==7 && !abram.value(2).place.hasPoint &&
          abram.value(2).evidence.book=="GEN" && abram.value(2).evidence.firstVerse=="8" &&
          abram.last().place.name=="Hebron","Abram itinerary retains exact evidence and unknown campsite");
    check(jacob.size()==10 && jacob.value(4).place.hasPoint &&
          jacob.value(4).place.certainty.startsWith("Uncertain") && !jacob.value(6).place.hasPoint,
          "Jacob itinerary retains uncertainty and the unresolved Succoth identification");
    check(atlasJourney(dataset,"unknown").isEmpty(),"unknown journey identity");
    return failures ? 1 : 0;
}
