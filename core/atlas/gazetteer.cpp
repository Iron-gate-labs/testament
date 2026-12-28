#include "gazetteer.h"
#include <QHash>
#include "datasetconnection.h"
#include <QSqlError>

GazetteerResult findPlaces(const QString &database, const QString &search, const QString &book, int chapter) {
    GazetteerResult result;
    DatasetConnection connection(database, 1414746165);
    if (!connection.valid) {
        result.error = "No qualified geographic dataset is installed.";
        return result;
    }
    QSqlQuery query(connection.db);
    if (!query.exec("SELECT source,version,url,license FROM provenance") || !query.next()) {
        result.error = "Atlas provenance unavailable.";
        return result;
    }
    result.source = query.value(0).toString();
    result.version = query.value(1).toString();
    result.url = query.value(2).toString();
    result.license = query.value(3).toString();
    query.finish();
    query.prepare("SELECT id,name,alternate,certainty,coordinate_text,note,lat,lon FROM places "
                  "WHERE (?='' OR instr(lower(name || ' ' || alternate),lower(?))>0) "
                  "AND (?='' OR id IN (SELECT place_id FROM refs WHERE book=? AND chapter=?)) "
                  "ORDER BY name,id LIMIT 2000");
    const auto needle = search.isNull() ? QString("") : search.left(120);
    const auto code = book.isNull() ? QString("") : book;
    for (const auto &value : QList<QVariant>{needle, needle, code, code, chapter}) query.addBindValue(value);
    if (!query.exec()) { result.error = query.lastError().text(); return result; }
    while (query.next()) {
        result.places.append({query.value(0).toString(), query.value(1).toString(), query.value(2).toString(),
                              query.value(3).toString(), query.value(4).toString(), query.value(5).toString(),
                              query.value(6).toDouble(), query.value(7).toDouble(), !query.value(6).isNull()});
    }
    return result;
}

QList<AtlasReference> placeReferences(const QString &database, const QString &place) {
    QList<AtlasReference> result;
    DatasetConnection connection(database, 1414746165);
    if (!connection.valid) return result;
    QSqlQuery query(connection.db);
    query.prepare("SELECT original,book,chapter FROM refs WHERE place_id=? ORDER BY rowid");
    query.addBindValue(place);
    if (query.exec())
        while (query.next())
            result.append({query.value(0).toString(), query.value(1).toString(), query.value(2).toInt()});
    return result;
}

QList<JourneyStop> atlasJourney(const QString &database, const QString &id) {
    // Ordered selection from the narrative of Acts 27–28. The gazetteer
    // IDs identify places and supply point estimates independently.
    struct Step { const char *id, *name, *label, *role; int chapter; const char *book="ACT", *verse=""; };
    static const Step rome[] = {
        {"02e47edb9aa06c5cdb74", "Sidon", "Acts 27:3", "Port call", 27},
        {"5f1162c57ecf998190d4", "Cyprus", "Acts 27:4", "Passed under its lee", 27},
        {"fd9199745082e09dccdc", "Myra", "Acts 27:5", "Transfer port", 27},
        {"9d9cb85adc4717baaff0", "Crete", "Acts 27:7", "Passed under its lee", 27},
        {"b9a86b33a781c5286806", "Fair Havens", "Acts 27:8", "Arrival", 27},
        {"af8e68c41c268952a2a3", "Cauda", "Acts 27:16", "Passed under its lee", 27},
        {"71e9eb10755c8232974d", "Malta", "Acts 28:1", "Landfall after the shipwreck", 28},
        {"2fb59fa38a6a9d2e5a62", "Syracuse", "Acts 28:12", "Port call", 28},
        {"d06f2c34827d26227bd8", "Rhegium", "Acts 28:13", "Arrival", 28},
        {"fbd825b3e7202ac7d688", "Puteoli", "Acts 28:13", "Arrival", 28},
        {"d0d22019186582c6a842", "Rome", "Acts 28:16", "Destination", 28},
    };
    static const Step first[] = {
        {"d031b1679ec3af315109","Syrian Antioch","Acts 13:1–3","Departure",13},
        {"feb9471f6837c6086be4","Seleucia","Acts 13:4","Port of departure",13},
        {"5f1162c57ecf998190d4","Cyprus","Acts 13:4","Island reached",13},
        {"567aab5f0f620c6abeef","Salamis","Acts 13:5","Proclamation",13},
        {"6fb2c7a386612699b11c","Paphos","Acts 13:6","Crossed the island",13},
        {"b19468e7516952d452e0","Perga","Acts 13:13","Arrival in Pamphylia",13},
        {"4d88daeafc31b143a203","Pisidian Antioch","Acts 13:14","Synagogue visit",13},
        {"70a21d4490e58e02e352","Iconium","Acts 13:51–14:1","Arrival and proclamation",13},
        {"8b7a5e9d449a857d1bff","Lystra","Acts 14:6–20","Proclamation",14},
        {"ac65303a3c5394fdbe80","Derbe","Acts 14:20–21","Proclamation and return",14},
        {"8b7a5e9d449a857d1bff","Lystra","Acts 14:21","Return visit",14},
        {"70a21d4490e58e02e352","Iconium","Acts 14:21","Return visit",14},
        {"4d88daeafc31b143a203","Pisidian Antioch","Acts 14:21","Return visit",14},
        {"b19468e7516952d452e0","Perga","Acts 14:25","Return visit",14},
        {"6b31465b7088994ca576","Attalia","Acts 14:25","Port of departure",14},
        {"d031b1679ec3af315109","Syrian Antioch","Acts 14:26–28","Return",14},
    };
    static const Step abram[] = {
        {"a7c098927cb9c58e6e73","Haran","Genesis 12:4","Departure",12,"GEN","4"},
        {"02cbcde8a7e0529d432a","Shechem","Genesis 12:6","Arrival at the oak of Moreh",12,"GEN","6"},
        {"","Between Bethel and Ai","Genesis 12:8","Campsite location unspecified",12,"GEN","8"},
        {"557c1599d9a04895d381","Egypt","Genesis 12:10","Sojourn during famine",12,"GEN","10"},
        {"","The South","Genesis 13:1","Region entered on return from Egypt",13,"GEN","1"},
        {"","Between Bethel and Ai","Genesis 13:3","Return to the earlier campsite",13,"GEN","3"},
        {"19370a7b79831409f1ab","Hebron","Genesis 13:18","Settled by the oaks of Mamre",13,"GEN","18"},
    };
    static const Step jacob[] = {
        {"9f1f7efb93bbd1264fc2","Beersheba","Genesis 28:10","Departure",28,"GEN","10"},
        {"f5aff33fac71809207eb","Bethel (Luz)","Genesis 28:19","Named the place Bethel",28,"GEN","19"},
        {"f1d6674080be37130fcf","Paddan Aram","Genesis 31:18","Region where Jacob had acquired livestock",31,"GEN","18"},
        {"e0daf80648783ef01545","Gilead","Genesis 31:21","Journey toward the hill country",31,"GEN","21"},
        {"8971a7360cf10e7fc9c9","Mahanaim","Genesis 32:2","Named the place Mahanaim",32,"GEN","2"},
        {"57ea101f722bf10853ec","Peniel","Genesis 32:30","Named the place Peniel",32,"GEN","30"},
        {"d1fbb1fa594221b55ae5","Succoth","Genesis 33:17","Built shelters. No source point is available.",33,"GEN","17"},
        {"02cbcde8a7e0529d432a","Shechem","Genesis 33:18","Camped before the city",33,"GEN","18"},
        {"f5aff33fac71809207eb","Bethel (Luz)","Genesis 35:6","Returned to Bethel",35,"GEN","6"},
        {"19370a7b79831409f1ab","Hebron","Genesis 35:27","Rejoined Isaac",35,"GEN","27"},
    };
    const auto *steps=id=="acts-rome" ? rome : id=="acts-first" ? first :
                      id=="gen-abram" ? abram : id=="gen-jacob" ? jacob : nullptr;
    if (!steps) return {};
    const auto count=id=="acts-rome" ? std::size(rome) : id=="acts-first" ? std::size(first) :
                     id=="gen-abram" ? std::size(abram) : std::size(jacob);
    const auto gazetteer = findPlaces(database);
    QHash<QString, AtlasPlace> byId;
    for (const auto &place : gazetteer.places) byId.insert(place.id, place);
    QList<JourneyStop> result;
    for (size_t i=0;i<count;++i) {
        const auto &step=steps[i];
        auto place = byId.value(step.id, {step.id, step.name});
        place.name=step.name;
        if (place.certainty.isEmpty()) place.certainty = "No qualified point available";
        result.append({place, {step.label, step.book, step.chapter,step.verse}, step.role});
    }
    return result;
}

QList<JourneyStop> journeyToRome(const QString &database) { return atlasJourney(database,"acts-rome"); }
