#include "modulestore.h"
#include "resourcecatalog.h"
#include <QJsonArray>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTextStream>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTextStream out(stdout);
    QTemporaryDir temporary;
    if (!temporary.isValid()) return 1;
    const auto source = temporary.filePath("source");
    if (!QDir().mkpath(source)) return 1;
    ModuleStore library(temporary.filePath("installed"));
    const auto path = source + "/manifest.json";
    const QByteArray data("Synthetic test fixture <markup>\n");
    QJsonObject manifest{{"version", 1}, {"type", "utf8-text"}, {"id", "sample"},
                         {"category", "Historical resources"}, {"name", "Test fixture"},
                         {"edition", "1"}, {"language", "English"}, {"publisher", "Test suite"},
                         {"source", "https://example.invalid/"}, {"license", "Synthetic fixture"},
                         {"payload", "resource.txt"}, {"sha256", QString::fromLatin1(
                             QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex())}};
    auto write = [](const QString &fileName, const QByteArray &bytes) {
        QFile file(fileName);
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
    };
    auto save = [&] { return write(path, QJsonDocument(manifest).toJson()); };
    int failures = 0;
    auto check = [&](bool result, const char *label) {
        out << (result ? "PASS " : "FAIL ") << label << Qt::endl;
        failures += !result;
    };
    check(write(source + "/resource.txt", data) && save(), "write disposable module fixture");
    QElapsedTimer timer;
    timer.start();
    check(library.install(path), "validate and stage text module");
    out << "Small text module install " << timer.nsecsElapsed() / 1000000.0 << " ms" << Qt::endl;
    const auto installed = library.installed().value(0);
    check(installed.id == "sample" && library.readText(installed) == QString::fromUtf8(data),
          "registered module round trip");
    check(library.setEnabled(installed, false) && !library.installed().value(0).enabled &&
          library.readText(installed).isEmpty() && library.setEnabled(installed, true), "disable and re-enable");
    check(!library.install(path) && library.installed().size() == 1, "preserve previous module version");
    check(library.archive(installed) && library.installed().isEmpty() && library.archived().size()==1 &&
          !library.install(path),"reversible retirement protects archived identity");
    check(library.restore(library.archived().front()) && library.archived().isEmpty() &&
          library.readText(library.installed().front())==QString::fromUtf8(data),"atomic restore revalidates archived module");
    manifest["id"]="portable";
    manifest["license"]="CC0";
    check(save() && library.install(path),"install explicitly redistributable text fixture");
    LocalModule portable;
    for (const auto &item:library.installed()) if (item.id=="portable") portable=item;
    const auto exported=temporary.filePath("export.tpack");
    ModuleStore isolated(temporary.filePath("second-library"));
    check(library.exportPack(portable,exported) && !isolated.previewPack(exported).isEmpty() &&
          isolated.installPack(exported) && isolated.installed().size()==1 &&
          isolated.readText(isolated.installed().front())==QString::fromUtf8(data),
          "single-payload pack export and isolated offline reimport");
    check(!isolated.installPack(exported),"duplicate portable resource rejected");
    check(!library.exportPack(installed,temporary.filePath("unqualified.tpack")),"unqualified export denied");
    QFile packed(exported);
    if (!packed.open(QIODevice::ReadOnly)) return 1;
    auto malicious=QJsonDocument::fromJson(packed.readAll()).object();
    auto maliciousManifest=malicious.value("resource").toObject();
    maliciousManifest["payload"]="../escaped.txt";
    malicious["resource"]=maliciousManifest;
    const auto badPack=temporary.filePath("unsafe.tpack");
    check(write(badPack,QJsonDocument(malicious).toJson()) && !isolated.installPack(badPack) &&
          !QFile::exists(temporary.filePath("escaped.txt")),"pack rejects traversal before staging");
    check(library.archive(portable),"retire extra fixture for original tests");
    manifest["id"] = "invalid";
    manifest["version"] = 2;
    check(save() && !library.install(path), "reject unsupported manifest version");
    manifest["version"] = 1;
    manifest["payload"] = "../resource.txt";
    check(save() && !library.install(path), "reject traversal path");
    manifest["payload"] = "/tmp/resource.txt";
    check(save() && !library.install(path), "reject absolute path");
    check(QFile::link(source + "/resource.txt", source + "/link.txt"), "create disposable symlink");
    manifest["payload"] = "link.txt";
    check(save() && !library.install(path), "reject symlink");
    manifest["payload"] = "resource.txt";
    manifest["sha256"] = QString(64, '0');
    check(save() && !library.install(path) && library.installed().size() == 1 &&
          !QFile::exists(temporary.filePath("installed/invalid")), "reject digest mismatch without registration");
    const auto archive = source + "/traversal.zip";
    // Empty stored ZIP member named ../outside.txt. No archive reaches an extractor.
    const auto zip = QByteArray::fromHex(
        "504b0304140000000000000021000000000000000000000000000e0000002e2e2f6f757473"
        "6964652e747874504b01021403140000000000000021000000000000000000000000000e00"
        "000000000000000000008001000000002e2e2f6f7574736964652e747874504b0506000000"
        "00010001003c0000002c0000000000"
    );
    check(write(archive, zip) && !library.install(archive) && !QFile::exists(temporary.filePath("outside.txt")),
          "reject archive containing a traversal member");
    auto base=maliciousManifest;
    base["payload"]="resource.txt";
    base["id"]="dependency";
    base["license"]="CC0";
    base["attribution"]="Synthetic collection fixture";
    base["resourceVersion"]="1.2";
    auto child=base;
    child["id"]="dependent";
    child["dependencies"]=QJsonArray{"dependency"};
    auto makeItem=[&](const QJsonObject &object) {
        return QJsonObject{{"manifest",object},{"size",double(data.size())},{"data",QString::fromLatin1(data.toBase64())}};
    };
    QJsonObject collection{{"format","testament-resource-pack"},{"version",2},{"id","synthetic-pack"},
        {"title","Offline test collection"},{"packVersion","1"},{"created","2026-11-28"},
        {"resources",QJsonArray{makeItem(base),makeItem(child)}}};
    const auto collectionPath=temporary.filePath("collection.tpack");
    ModuleStore collections(temporary.filePath("collection-library"));
    check(write(collectionPath,QJsonDocument(collection).toJson()) &&
          collections.packResources(collectionPath).size()==2 && collections.installed().isEmpty(),
          "multi-resource preview leaves the registry unchanged");
    check(!collections.installPack(collectionPath,{"dependent"}) && collections.installed().isEmpty(),
          "missing selected dependency prevents any publication");
    timer.restart();
    check(collections.installPack(collectionPath) && collections.installed().size()==2,
          "publish a verified collection as one transaction");
    out<<"MEASURE two-resource pack install "<<timer.nsecsElapsed()/1000000.0<<" ms"<<Qt::endl;
    const auto dependency=collections.installed().first();
    check(dependency.id=="dependency" && !collections.archive(dependency) &&
          !collections.setEnabled(dependency,false),"enabled dependents protect their prerequisite");
    check(!collections.installPack(collectionPath) && collections.installed().size()==2,
          "collection conflicts preserve existing resources");
    const auto roundTrip=temporary.filePath("roundtrip.tpack");
    timer.restart();
    check(collections.exportCollection(collections.installed(),roundTrip,"Portable selection"),
          "selected redistributable collection exports");
    out<<"MEASURE two-resource pack export "<<timer.nsecsElapsed()/1000000.0<<" ms"<<Qt::endl;
    ModuleStore returned(temporary.filePath("returned"));
    check(returned.installPack(roundTrip) && returned.installed().size()==2 &&
          returned.readText(returned.installed().first())==QString::fromUtf8(data),
          "collection export reimports offline with exact text");
    check(!collections.exportCollection({collections.installed().last()},temporary.filePath("incomplete.tpack"),"Incomplete"),
          "export refuses selections missing dependencies");
    ModuleStore subset(temporary.filePath("subset"));
    check(subset.installPack(collectionPath,{"dependency"}) && subset.installed().size()==1,
          "only approved collection resources are installed");
    auto tampered=child;
    tampered["sha256"]=QString(64,'0');
    collection["resources"]=QJsonArray{makeItem(base),makeItem(tampered)};
    check(write(badPack,QJsonDocument(collection).toJson()) && !subset.installPack(badPack) &&
          subset.installed().size()==1,"invalid second resource does not mutate the registry");
    tampered=child;
    tampered["payload"]="../escape.txt";
    collection["resources"]=QJsonArray{makeItem(base),makeItem(tampered)};
    check(write(badPack,QJsonDocument(collection).toJson()) && !subset.installPack(badPack),
          "collection rejects path traversal");

    ModuleStore updates(temporary.filePath("updates"));
    auto versioned=base;
    versioned["id"]="revision";
    versioned["resourceVersion"]="1.2";
    collection["resources"]=QJsonArray{makeItem(versioned)};
    check(write(collectionPath,QJsonDocument(collection).toJson()) && updates.installPack(collectionPath),
          "seed durable versioned module");
    const auto originalVersion=updates.installed().value(0);
    auto interrupted=versioned;
    interrupted["resourceVersion"]="1.8";
    const auto abandoned=temporary.filePath("updates/.versions-revision/slot-interrupted");
    QDir().mkpath(abandoned);
    check(write(abandoned+"/manifest.json",QJsonDocument(interrupted).toJson()) &&
          write(abandoned+"/resource.txt",data) &&
          write(abandoned+".retain",QJsonDocument(QJsonObject{{"id","revision"},{"version","1.2"},
              {"sha256",originalVersion.digest}}).toJson()),"simulate interruption before publication");
    auto candidate=versioned;
    candidate["resourceVersion"]="2.1";
    candidate["license"]="Public domain";
    candidate["attribution"]="Revised fixture attribution";
    const QByteArray revised="Replacement edition.\n";
    candidate["sha256"]=QString::fromLatin1(QCryptographicHash::hash(revised,QCryptographicHash::Sha256).toHex());
    auto updateItem=[&](const QJsonObject &meta) {
        return QJsonObject{{"manifest",meta},{"size",double(revised.size())},{"data",QString::fromLatin1(revised.toBase64())}};
    };
    collection["resources"]=QJsonArray{updateItem(candidate)};
    check(write(collectionPath,QJsonDocument(collection).toJson()) &&
          updates.previewUpdate(collectionPath,"revision").contains("CC0 → Public domain"),
          "update preview shows changed license and stable identity");
    timer.restart();
    check(updates.updateFromPack(collectionPath,"revision") &&
          updates.installed().value(0).resourceVersion=="2.1" &&
          updates.readText(updates.installed().first())==QString::fromUtf8(revised) &&
          updates.retainedVersionsBytes()==data.size(),"atomic replacement retains the actual predecessor");
    out<<"MEASURE atomic text update "<<timer.nsecsElapsed()/1000000.0<<" ms"<<Qt::endl;
    candidate["resourceVersion"]="3.0";
    candidate["dependencies"]=QJsonArray{"missing"};
    collection["resources"]=QJsonArray{updateItem(candidate)};
    check(write(collectionPath,QJsonDocument(collection).toJson()) &&
          !updates.updateFromPack(collectionPath,"revision") && updates.installed().value(0).resourceVersion=="2.1",
          "failed replacement preserves installed version");
    timer.restart();
    check(updates.rollback("revision") && updates.installed().value(0).id=="revision" &&
          updates.installed().value(0).resourceVersion=="1.2" &&
          updates.readText(updates.installed().first())==QString::fromUtf8(data) &&
          !updates.rollback("revision"),"rollback ignores uncommitted staging and restores exact original text");
    out<<"MEASURE atomic text rollback "<<timer.nsecsElapsed()/1000000.0<<" ms"<<Qt::endl;

    const auto catalogRow=[](int index) {
        return QJsonObject{{"id",QString("sample-%1").arg(index)},{"title",QString("Resource %1").arg(index)},
            {"category","Historical resources"},{"version","1.0"},{"format","tpack"},{"license","CC0"},
            {"source","https://example.invalid/metadata"},{"download","https://example.invalid/resource.tpack"},
            {"sha256",QString(64,'c')},{"bytes",720}};
    };
    for (const int count:{100,1000,10000}) {
        QJsonArray rows;
        for (int i=0;i<count;++i) rows.append(catalogRow(i));
        const auto raw=QJsonDocument(QJsonObject{{"format","testament-catalog"},{"version",1},
            {"title","Synthetic resources"},{"resources",rows}}).toJson(QJsonDocument::Compact);
        QString error;
        timer.restart();
        const auto catalog=ResourceCatalog::parse(raw,error);
        const auto parseMs=timer.nsecsElapsed()/1000000.0;
        timer.restart();
        const auto result=catalog.search(QString("Resource %1").arg(count-1));
        const auto searchMs=timer.nsecsElapsed()/1000000.0;
        check(error.isEmpty() && catalog.resources.size()==count && result.size()==1 &&
              catalog.search({},count-1,100).size()==1,"catalog validation and bounded pagination");
        out<<"MEASURE catalog "<<count<<" entries, "<<raw.size()<<" bytes, parse "<<parseMs
           <<" ms, search "<<searchMs<<" ms"<<Qt::endl;
    }
    QString error;
    const auto fixture=[&](const QJsonArray &rows) {
        return QJsonDocument(QJsonObject{{"format","testament-catalog"},{"version",1},{"title","Catalog"},{"resources",rows}})
            .toJson(QJsonDocument::Compact);
    };
    auto unsecured=catalogRow(0);
    unsecured["download"]="http://example.invalid/resource.tpack";
    check(ResourceCatalog::parse(fixture({unsecured}),error).resources.isEmpty() && !error.isEmpty() &&
          ResourceCatalog::parse(fixture({catalogRow(0),catalogRow(0)}),error).resources.isEmpty(),
          "catalog refuses plaintext downloads and duplicate resource IDs");
    const auto cache=temporary.filePath("catalog-cache.json");
    ResourceCatalog savedCatalog;
    const auto validCatalog=fixture({catalogRow(0)});
    check(ResourceCatalog::replaceCache(cache,validCatalog,savedCatalog,error) &&
          !ResourceCatalog::replaceCache(cache,"invalid refresh",savedCatalog,error) &&
          savedCatalog.resources.size()==1 && ResourceCatalog::read(cache)==validCatalog,
          "failed catalog replacement preserves the current offline copy");
    check(ResourceCatalog::newer("2.1","2.0.8") && !ResourceCatalog::newer("2.0.0","2") &&
          !ResourceCatalog::newer("future-edition","1"),"update discovery compares only unambiguous numeric versions");
    return failures ? 1 : 0;
}
