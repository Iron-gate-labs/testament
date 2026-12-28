#include "modulestore.h"
#include "resourcecatalog.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QLockFile>
#include <QSet>
#include <QDate>
#include <QStorageInfo>
#include <QUuid>
#include <algorithm>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStringDecoder>
#include <QTemporaryDir>
#include <QUrl>

#if defined(Q_OS_LINUX)
#include <fcntl.h>
#include <linux/fs.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace {
bool exchangeDirectories(const QString &active,const QString &alternate) {
#if defined(Q_OS_LINUX) && defined(SYS_renameat2)
    const auto a=QFile::encodeName(active), b=QFile::encodeName(alternate);
    return ::syscall(SYS_renameat2,AT_FDCWD,a.constData(),AT_FDCWD,b.constData(),RENAME_EXCHANGE)==0;
#else
    Q_UNUSED(active);
    Q_UNUSED(alternate);
    return false;
#endif
}

QString version(const LocalModule &module) {
    return module.resourceVersion.isEmpty()?module.edition:module.resourceVersion;
}

QString replacementDetails(const LocalModule &current,const LocalModule &candidate) {
    return QString("%1\nInstalled: %2 (%3)\nCandidate: %4 (%5)\n"
                   "License: %6 → %7\nAttribution: %8 → %9\nDependencies: %10 → %11\n"
                   "Source: %12 → %13\nCandidate SHA-256: %14")
        .arg(current.name,version(current),current.edition,version(candidate),candidate.edition,current.license,
             candidate.license,current.attribution,candidate.attribution)
        .arg(current.dependencies.join(", "),candidate.dependencies.join(", "),current.source,candidate.source,candidate.digest);
}

constexpr qint64 maxManifestSize = 16 * 1024;
constexpr qint64 maxPayloadSize = 2 * 1024 * 1024;
constexpr qint64 maxPersonalPayloadSize = 16 * 1024 * 1024;

QByteArray readBounded(const QString &path, qint64 maximum) {
    const QFileInfo info(path);
    QFile file(path);
    if (!info.isFile() || info.isSymLink() || (info.permissions() &
        (QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther)) ||
        !file.open(QIODevice::ReadOnly) || file.size() > maximum) return {};
    return file.read(maximum + 1);
}

bool writeFile(const QString &path, const QByteArray &bytes) {
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}
struct Pack {
    QJsonObject manifest;
    QByteArray payload;
};

Pack readPack(const QString &path) {
    const auto json=readBounded(path,3*1024*1024);
    const auto pack=QJsonDocument::fromJson(json).object();
    if (pack.value("format")!="testament-text-pack" || pack.value("version").toDouble()!=1 ||
        pack.contains("dependencies")) return {};
    const auto metadata=pack.value("resource").toObject();
    const auto name=metadata.value("payload").toString();
    static const QRegularExpression leaf(R"(^[a-zA-Z0-9][a-zA-Z0-9_-]{0,63}\.txt$)");
    if (!leaf.match(name).hasMatch() || metadata.contains("dependencies") || metadata.value("type")!="utf8-text" ||
        metadata.value("version").toDouble()!=1) return {};
    auto decoded=QByteArray::fromBase64Encoding(pack.value("payload").toString().toLatin1(),
                                               QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded || decoded.decoded.isEmpty() || decoded.decoded.size()>maxPayloadSize ||
        pack.value("size").toDouble()!=decoded.decoded.size() ||
        QCryptographicHash::hash(decoded.decoded,QCryptographicHash::Sha256).toHex()!=metadata.value("sha256").toString().toLatin1())
        return {};
    return {metadata,std::move(decoded.decoded)};
}

constexpr qint64 collectionBytes=8*1024*1024;
constexpr qint64 collectionJsonBytes=12*1024*1024;
constexpr int collectionCount=32;

bool safeId(const QString &value) {
    static const QRegularExpression syntax(R"(^[a-z0-9][a-z0-9_-]{0,47}\z)");
    return syntax.match(value).hasMatch();
}
bool boundedText(const QString &text,int size) {
    static const QRegularExpression controls(R"([\p{Cc}\p{Cf}])");
    return text.size()<=size && !text.contains(controls);
}
bool parseDependencies(const QJsonValue &value,QStringList &result) {
    if (value.isUndefined()) return true;
    if (!value.isArray() || value.toArray().size()>32) return false;
    for (const auto &item:value.toArray()) {
        const auto id=item.toString();
        if (!safeId(id) || result.contains(id)) return false;
        result.append(id);
    }
    return true;
}
struct Collection {
    QString title;
    QList<Pack> entries;
};
Collection readCollection(const QString &path) {
    const auto bytes=readBounded(path,collectionJsonBytes);
    if (bytes.isEmpty() || bytes.size()>collectionJsonBytes) return {};
    const auto object=QJsonDocument::fromJson(bytes).object();
    Collection result;
    result.title=object.value("title").toString().trimmed();
    const auto entries=object.value("resources").toArray();
    if (object.value("format")!="testament-resource-pack" || object.value("version").toDouble()!=2 ||
        !safeId(object.value("id").toString()) || result.title.isEmpty() || !boundedText(result.title,160) ||
        !boundedText(object.value("description").toString(),2048) || !boundedText(object.value("publisher").toString(),512) ||
        !boundedText(object.value("packVersion").toString(),64) ||
        object.value("packVersion").toString().isEmpty() ||
        !QDate::fromString(object.value("created").toString(),Qt::ISODate).isValid() ||
        entries.isEmpty() || entries.size()>collectionCount) return {};
    QSet<QString> ids;
    qint64 total=0;
    static const QRegularExpression leaf(R"(^[A-Za-z0-9][A-Za-z0-9_-]{0,63}\.txt\z)");
    for (const auto &entry:entries) {
        const auto item=entry.toObject();
        const auto manifest=item.value("manifest").toObject();
        const auto id=manifest.value("id").toString();
        QStringList deps;
        if (!safeId(id) || ids.contains(id) || !leaf.match(manifest.value("payload").toString()).hasMatch() ||
            manifest.value("type")!="utf8-text" || manifest.value("version").toDouble()!=1 ||
            !parseDependencies(manifest.value("dependencies"),deps) || deps.contains(id) ||
            (manifest.contains("compatibility") && manifest.value("compatibility")!="testament-utf8-text-v1") ||
            QJsonDocument(manifest).toJson(QJsonDocument::Compact).size()>maxManifestSize) return {};
        const auto text=item.value("data").toString().toLatin1();
        auto payload=QByteArray::fromBase64Encoding(text,QByteArray::AbortOnBase64DecodingErrors);
        if (!payload || payload.decoded.isEmpty() || payload.decoded.size()>maxPayloadSize ||
            payload.decoded.toBase64()!=text || item.value("size").toDouble()!=payload.decoded.size() ||
            QCryptographicHash::hash(payload.decoded,QCryptographicHash::Sha256).toHex()!=manifest.value("sha256").toString().toLatin1()) return {};
        total+=payload.decoded.size();
        if (total>collectionBytes) return {};
        ids.insert(id);
        result.entries.append({manifest,std::move(payload.decoded)});
    }
    return result;
}

}

ModuleStore::ModuleStore(QString directory) : root(std::move(directory)) {}

QStringList ModuleStore::categories() {
    return {"Bible translations", "Commentaries", "Dictionaries", "Lexicons", "Cross-references",
            "Historical resources", "Maps", "Geographic datasets", "Genealogies", "Historical timelines",
            "Original-language texts", "Reading plans", "Artwork", "Audio resources", "Personal texts"};
}

bool ModuleStore::fail(const QString &reason) {
    message = reason;
    return false;
}

bool ModuleStore::inspect(const QString &path, LocalModule &module, QByteArray &bytes, QString &reason) {
    reason = "Select a regular manifest.json file. Archive containers are unsupported.";
    const QFileInfo manifest(path);
    if (manifest.fileName() != "manifest.json") return false;
    const auto json = readBounded(path, maxManifestSize);
    if (json.isEmpty() || json.size() > maxManifestSize) return false;
    reason = "Invalid module manifest or unsupported version.";
    QJsonParseError diagnostic;
    const auto object = QJsonDocument::fromJson(json, &diagnostic).object();
    if (diagnostic.error != QJsonParseError::NoError || object.value("version").toDouble() != 1) return false;
    auto field = [&](const char *key) { return object.value(key).toString().trimmed(); };
    module = {field("id"), field("category"), field("name"), field("edition"), field("language"),
              field("publisher"), field("source"), field("license"), field("payload"), field("sha256"),
              manifest.absolutePath()};
    const QRegularExpression identifier("^[a-z0-9][a-z0-9_-]{0,47}$");
    const QRegularExpression payload("^[a-zA-Z0-9][a-zA-Z0-9_-]{0,63}\\.txt$");
    const QRegularExpression digest("^[a-f0-9]{64}$");
    const QRegularExpression control("[\\x00-\\x1f\\x7f]");
    const QUrl source(module.source, QUrl::StrictMode);
    const bool privateText = module.category == "Personal texts" && module.id.startsWith("personal-") &&
        module.source == "urn:testament:personal" && module.license == "Private use" && field("redistribution") == "private";
    const bool publisherSource = source.isValid() && source.scheme() == "https" && !source.host().isEmpty() &&
        source.userInfo().isEmpty() && module.category != "Personal texts";
    if (!identifier.match(module.id).hasMatch() || module.id == "engwebp" ||
        !categories().contains(module.category) || module.category == "Bible translations" ||
        !payload.match(module.payload).hasMatch() || !digest.match(module.digest).hasMatch() ||
        (!privateText && !publisherSource) || field("type") != "utf8-text") return false;
    for (const auto &value : {module.name, module.edition, module.language, module.publisher, module.license})
        if (value.isEmpty() || value.size() > 512 || value.contains(control)) return false;
    const auto payloadLimit = privateText ? maxPersonalPayloadSize : maxPayloadSize;
    bytes = readBounded(manifest.dir().filePath(module.payload), payloadLimit);
    QStringDecoder decoder(QStringDecoder::Utf8);
    const QString decoded = decoder(bytes);
    const QRegularExpression binaryControls("[\\x00-\\x08\\x0b\\x0e-\\x1f\\x7f]");
    reason = "Payload must be nonempty bounded UTF-8 text with no executable content.";
    if (bytes.isEmpty() || bytes.size() > payloadLimit || decoder.hasError() ||
        decoded.contains(binaryControls) || decoded.startsWith("#!")) return false;
    reason = "Payload SHA-256 does not match.";
    if (QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() != module.digest.toLatin1())
        return false;
    module.description=field("description");
    module.attribution=field("attribution");
    module.resourceVersion=field("resourceVersion");
    module.redistribution=field("redistribution");
    if (!boundedText(module.description,2048) || !boundedText(module.attribution,1024) ||
        !boundedText(module.resourceVersion,64) || !boundedText(module.redistribution,256) ||
        !parseDependencies(object.value("dependencies"),module.dependencies) || module.dependencies.contains(module.id) ||
        (object.contains("compatibility") && object.value("compatibility")!="testament-utf8-text-v1")) {
        reason="Invalid module metadata or compatibility declaration.";
        return false;
    }
    module.size = bytes.size();
    module.enabled = !manifest.dir().exists(".disabled");
    return true;
}

bool ModuleStore::importPersonalText(const QString &file, const QString &title) {
    const auto bytes = readBounded(file, maxPersonalPayloadSize);
    if (bytes.isEmpty() || bytes.size() > maxPersonalPayloadSize) return fail("Choose a nonempty UTF-8 text file within the Library size limit.");
    const auto digest = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
    const QJsonObject metadata{{"version",1}, {"type","utf8-text"}, {"id","personal-" + QString::fromLatin1(digest.left(32))},
        {"category","Personal texts"}, {"name",title}, {"edition","Personal copy"}, {"language","Unspecified"},
        {"publisher","Personal import"}, {"source","urn:testament:personal"}, {"license","Private use"},
        {"payload","personal.txt"}, {"sha256",QString::fromLatin1(digest)}, {"redistribution","private"}};
    QTemporaryDir temporary;
    if (!temporary.isValid() ||
        !writeFile(temporary.filePath("personal.txt"),bytes) ||
        !writeFile(temporary.filePath("manifest.json"),QJsonDocument(metadata).toJson()))
        return fail("Could not stage the personal text.");
    return install(temporary.filePath("manifest.json"));
}

bool ModuleStore::install(const QString &manifest) {
    LocalModule module;
    QByteArray bytes;
    QString reason;
    if (!inspect(manifest, module, bytes, reason)) return fail(reason);
    if (QFileInfo(root).isSymLink() || !QDir().mkpath(root)) return fail("Cannot create module directory.");
    QLockFile lock(QDir(root).filePath(".library.lock"));
    if (!lock.tryLock(0)) return fail("Library is busy.");
    if (conflictingId(module.id)) return fail("Module ID is already installed or archived.");
    const auto available=installed();
    for (const auto &dependency:module.dependencies)
        if (std::none_of(available.begin(),available.end(),[&](const auto &item) { return item.id==dependency && item.enabled; }))
            return fail("An enabled dependency is missing.");
    const auto destination = QDir(root).filePath(module.id);
    const QFileInfo archived(QDir(root).filePath(".retired-"+module.id));
    if (QFileInfo::exists(destination) || QFileInfo(destination).isSymLink() || archived.exists() || archived.isSymLink())
        return fail("Module ID is already installed. The existing edition was preserved.");
    QTemporaryDir stage(QDir(root).filePath(".stage-XXXXXX"));
    if (!stage.isValid()) return fail("Cannot stage module.");
    // Serialize the validated fields so the original manifest need not be read twice.
    QJsonObject metadata{{"version", 1}, {"type", "utf8-text"}, {"id", module.id},
        {"category", module.category}, {"name", module.name}, {"edition", module.edition},
        {"language", module.language}, {"publisher", module.publisher}, {"source", module.source},
        {"license", module.license}, {"payload", module.payload}, {"sha256", module.digest}};
    if (!module.description.isEmpty()) metadata.insert("description",module.description);
    if (!module.attribution.isEmpty()) metadata.insert("attribution",module.attribution);
    if (!module.resourceVersion.isEmpty()) metadata.insert("resourceVersion",module.resourceVersion);
    if (!module.redistribution.isEmpty()) metadata.insert("redistribution",module.redistribution);
    if (!module.dependencies.isEmpty()) metadata.insert("dependencies",QJsonArray::fromStringList(module.dependencies));
    if (!writeFile(stage.filePath(module.payload), bytes) ||
        !writeFile(stage.filePath("manifest.json"), QJsonDocument(metadata).toJson()) ||
        !QDir().rename(stage.path(), destination)) return fail("Module registration failed.");
    message.clear();
    return true;
}

QStringList ModuleStore::directories() const {
    QStringList result;
    if (QFileInfo(root).isSymLink()) return result;
    const QDir directory(root);
    const auto flags=QDir::Dirs|QDir::NoDotAndDotDot|QDir::NoSymLinks;
    for (const auto &item:directory.entryInfoList(flags)) if (safeId(item.fileName())) result.append(item.absoluteFilePath());
    for (const auto &bundle:directory.entryInfoList({".collection-*"},flags|QDir::Hidden))
        for (const auto &item:QDir(bundle.absoluteFilePath()).entryInfoList(flags))
            if (safeId(item.fileName())) result.append(item.absoluteFilePath());
    return result;
}

bool ModuleStore::conflictingId(const QString &id) const {
    const auto installedPath=QDir(root).filePath(id);
    const auto retiredPath=QDir(root).filePath(".retired-"+id);
    for (const auto &path:{installedPath,retiredPath})
        if (QFileInfo::exists(path) || QFileInfo(path).isSymLink()) return true;
    for (const auto &path:directories())
        if (QFileInfo(path).fileName()==id) return true;
    return false;
}

QList<LocalModule> ModuleStore::installed() const {
    QList<LocalModule> result;
    for (const auto &path:directories()) {
        LocalModule module;
        QByteArray bytes;
        QString reason;
        if (inspect(QDir(path).filePath("manifest.json"),module,bytes,reason) && module.id==QFileInfo(path).fileName())
            result.append(module);
    }
    return result;
}

bool ModuleStore::requiredByActive(const QString &id) const {
    for (const auto &item:installed()) if (item.enabled && item.dependencies.contains(id)) return true;
    return false;
}

bool ModuleStore::setEnabled(const LocalModule &module, bool enabled) {
    QLockFile lock(QDir(root).filePath(".library.lock"));
    if (!lock.tryLock(0)) return fail("Library is busy.");
    const auto list = installed();
    for (const auto &installed : list) {
        if (installed.id != module.id) continue;
        if (installed.enabled == enabled) return true;
        if (!enabled && requiredByActive(module.id)) return fail("An enabled resource depends on this module.");
        if (enabled) for (const auto &dep:installed.dependencies)
            if (std::none_of(list.begin(),list.end(),[&](const auto &entry) { return entry.id==dep && entry.enabled; }))
                return fail(QString("Enable or install required resource %1 first.").arg(dep));
        const auto flag = QDir(installed.directory).filePath(".disabled");
        if (enabled ? QFile::remove(flag) : writeFile(flag, "disabled\n")) return true;
        return fail("Cannot update module status.");
    }
    return fail("No matching local module.");
}

QString ModuleStore::readText(const LocalModule &module) const {
    if (module.directory.isEmpty() || !directories().contains(module.directory) || QDir(module.directory).dirName()!=module.id ||
        QFileInfo(module.directory).isSymLink() || QFileInfo(root).isSymLink()) return {};
    LocalModule current;
    QByteArray bytes;
    QString reason;
    if (inspect(QDir(module.directory).filePath("manifest.json"), current, bytes, reason)
        && current.enabled && current.id == module.id && current.digest == module.digest)
        return QString::fromUtf8(bytes);
    return {};
}

QList<LocalModule> ModuleStore::archived() const {
    QList<LocalModule> result;
    if (QFileInfo(root).isSymLink()) return result;
    const QDir directory(root);
    for (const auto &info : directory.entryInfoList({".retired-*"},QDir::Dirs|QDir::Hidden|QDir::NoSymLinks)) {
        LocalModule module;
        QByteArray payload;
        QString reason;
        if (inspect(QDir(info.absoluteFilePath()).filePath("manifest.json"),module,payload,reason) &&
            info.fileName()==".retired-"+module.id) result.append(module);
    }
    return result;
}

bool ModuleStore::archive(const LocalModule &module) {
    QLockFile lock(QDir(root).filePath(".library.lock"));
    if (!lock.tryLock(0)) return fail("Library is busy.");
    if (requiredByActive(module.id)) return fail("An enabled resource depends on this module.");
    for (const auto &current : installed()) {
        if (current.id!=module.id || current.directory!=module.directory) continue;
        const auto target=QDir(root).filePath(".retired-"+current.id);
        if (QFileInfo::exists(target) || QFileInfo(target).isSymLink() || !QDir().rename(current.directory,target))
            return fail("Module archive failed. The installed copy was preserved.");
        message.clear();
        return true;
    }
    return fail("Only a validated locally installed text module can be archived.");
}

bool ModuleStore::restore(const LocalModule &module) {
    QLockFile lock(QDir(root).filePath(".library.lock"));
    if (!lock.tryLock(0)) return fail("Library is busy.");
    const auto enabled=installed();
    for (const auto &current : archived()) {
        if (current.id!=module.id || current.directory!=module.directory) continue;
        for (const auto &entry:enabled) if (entry.id==current.id) return fail("Module ID already installed.");
        if (current.enabled) for (const auto &dependency:current.dependencies)
            if (std::none_of(enabled.begin(),enabled.end(),[&](const auto &entry) { return entry.id==dependency && entry.enabled; }))
                return fail(QString("Restore or enable required resource %1 first.").arg(dependency));
        const auto target=QDir(root).filePath(current.id);
        if (QFileInfo::exists(target) || QFileInfo(target).isSymLink() || !QDir().rename(current.directory,target))
            return fail("Module restore failed. The archived copy was preserved.");
        message.clear();
        return true;
    }
    return fail("No validated archived module matches this request.");
}

QString ModuleStore::previewPack(const QString &path) const {
    QString title;
    const auto items=packResources(path,&title);
    if (!items.isEmpty()) {
        QStringList lines{title};
        for (const auto &item:items)
            lines.append(QString("%1 • %2 • %3 bytes • %4").arg(item.name,item.license).arg(item.size).arg(item.attribution));
        return lines.join('\n');
    }
    const auto pack=readPack(path);
    if (pack.manifest.isEmpty()) return {};
    const auto field=[&](const char *key) { return pack.manifest.value(key).toString().left(512); };
    return QString("%1\nPublisher: %2\nEdition: %3\nLanguage: %4\nLicense claim: %5\nSource: %6\n%7 bytes")
        .arg(field("name"),field("publisher"),field("edition"),field("language"),field("license"),field("source"))
        .arg(pack.payload.size());
}

bool ModuleStore::installPack(const QString &path,const QStringList &selected) {
    const auto collection=readCollection(path);
    if (!collection.entries.isEmpty()) {
        if (QFileInfo(root).isSymLink() || !QDir().mkpath(root)) return fail("Module directory unavailable.");
        QLockFile lock(QDir(root).filePath(".library.lock"));
        if (!lock.tryLock(0)) return fail("Library is busy.");
        QTemporaryDir stage(QDir(root).filePath(".pack-XXXXXX"));
        if (!stage.isValid()) return fail("Could not create an isolated staging folder.");
        QSet<QString> available;
        for (const auto &module:installed()) if (module.enabled) available.insert(module.id);
        QList<LocalModule> chosen;
        for (const auto &entry:collection.entries) {
            const auto id=entry.manifest.value("id").toString();
            if (!selected.isEmpty() && !selected.contains(id)) continue;
            if (conflictingId(id)) return fail("Resource ID already installed or archived: "+id);
            if (!QDir(stage.path()).mkdir(id)) return fail("Could not stage the resource.");
            const QDir location(stage.filePath(id));
            const auto manifest=location.filePath("manifest.json");
            if (!writeFile(manifest,QJsonDocument(entry.manifest).toJson(QJsonDocument::Compact)) ||
                !writeFile(location.filePath(entry.manifest.value("payload").toString()),entry.payload))
                return fail("Could not write the staged resource.");
            LocalModule checked;
            QByteArray verified;
            QString reason;
            if (!inspect(manifest,checked,verified,reason)) return fail(reason);
            chosen.append(checked);
        }
        if (chosen.isEmpty() || (!selected.isEmpty() && chosen.size()!=selected.size())) return fail("Invalid resource selection.");
        auto unresolved=chosen;
        while (!unresolved.isEmpty()) {
            const auto count=unresolved.size();
            for (int i=unresolved.size();i-->0;) {
                const auto &item=unresolved.at(i);
                if (std::all_of(item.dependencies.begin(),item.dependencies.end(),[&](const auto &dep) { return available.contains(dep); })) {
                    available.insert(item.id);
                    unresolved.removeAt(i);
                }
            }
            if (unresolved.size()==count) return fail("A required resource is missing or dependencies form a cycle.");
        }
        const auto destination=QDir(root).filePath(".collection-"+QUuid::createUuid().toString(QUuid::WithoutBraces));
        if (!QDir().rename(stage.path(),destination)) return fail("Could not publish the selected resources.");
        message.clear();
        return true;
    }
    const auto pack=readPack(path);
    if (pack.manifest.isEmpty()) return fail("Invalid or unsupported Testament text pack.");
    if (QFileInfo(root).isSymLink() || !QDir().mkpath(root)) return fail("Module directory unavailable.");
    QTemporaryDir draft(QDir(root).filePath(".pack-XXXXXX"));
    if (!draft.isValid() || !writeFile(draft.filePath(pack.manifest.value("payload").toString()),pack.payload) ||
        !writeFile(draft.filePath("manifest.json"),QJsonDocument(pack.manifest).toJson()))
        return fail("Could not stage the text pack.");
    return install(draft.filePath("manifest.json"));
}

bool ModuleStore::exportPack(const LocalModule &module,const QString &path) {
    if (!QDir::isAbsolutePath(path) || QFileInfo::exists(path) || QFileInfo(path).isSymLink())
        return fail("Choose a new absolute export path.");
    for (const auto &available:installed()) {
        if (available.directory!=module.directory || available.id!=module.id || !available.enabled) continue;
        if ((available.license.compare("Public domain",Qt::CaseInsensitive)!=0 &&
             available.license.compare("CC0",Qt::CaseInsensitive)!=0) ||
            (!available.redistribution.isEmpty() && available.redistribution!="allowed") || !available.dependencies.isEmpty())
            return fail("Export requires a public-domain or CC0 declaration and operator confirmation.");
        const auto folder=QDir(available.directory);
        LocalModule checked;
        QByteArray payload;
        QString reason;
        const auto manifest=folder.filePath("manifest.json");
        if (!inspect(manifest,checked,payload,reason)) return fail(reason);
        const auto metadata=QJsonDocument::fromJson(readBounded(manifest,maxManifestSize)).object();
        const QJsonObject pack{{"format","testament-text-pack"},{"version",1},{"resource",metadata},
            {"payload",QString::fromLatin1(payload.toBase64())},{"size",double(payload.size())}};
        if (!writeFile(path,QJsonDocument(pack).toJson(QJsonDocument::Compact))) return fail("Pack export failed.");
        message.clear();
        return true;
    }
    return fail("Only a validated active local text module can be exported.");
}

QList<LocalModule> ModuleStore::packResources(const QString &path,QString *title) const {
    const auto collection=readCollection(path);
    if (title) *title=collection.title;
    QList<LocalModule> result;
    for (const auto &entry:collection.entries) {
        const auto &m=entry.manifest;
        const auto field=[&](const char *key) { return m.value(key).toString().left(1024); };
        LocalModule item{field("id"),field("category"),field("name"),field("edition"),field("language"),field("publisher"),
            field("source"),field("license"),field("payload"),field("sha256")};
        item.size=entry.payload.size();
        item.enabled=!conflictingId(item.id);
        item.attribution=field("attribution");
        item.resourceVersion=field("resourceVersion");
        parseDependencies(m.value("dependencies"),item.dependencies);
        result.append(item);
    }
    return result;
}

bool ModuleStore::exportCollection(const QList<LocalModule> &modules,const QString &path,const QString &title,
                                   const QString &description,const QString &publisher) {
    if (modules.isEmpty() || modules.size()>collectionCount || title.trimmed().isEmpty() ||
        !boundedText(title,160) || !boundedText(description,2048) || !boundedText(publisher,512) ||
        !QDir::isAbsolutePath(path) || QFileInfo::exists(path) || QFileInfo(path).isSymLink())
        return fail("Invalid collection or destination.");
    const auto current=installed();
    QSet<QString> ids, needed;
    QJsonArray resources;
    qint64 total=0;
    for (const auto &item:modules) {
        const auto match=std::find_if(current.begin(),current.end(),[&](const auto &part) { return part.id==item.id && part.directory==item.directory; });
        if (match==current.end() || !match->enabled || ids.contains(item.id) ||
            (match->license.compare("Public domain",Qt::CaseInsensitive)!=0 && match->license.compare("CC0",Qt::CaseInsensitive)!=0) ||
            (!match->redistribution.isEmpty() && match->redistribution!="allowed"))
            return fail("Every exported resource must be enabled and eligible for redistribution.");
        const auto manifest=QDir(match->directory).filePath("manifest.json");
        LocalModule checked;
        QByteArray bytes;
        QString error;
        if (!inspect(manifest,checked,bytes,error)) return fail(error);
        if (!checked.enabled || checked.id!=item.id ||
            (checked.license.compare("Public domain",Qt::CaseInsensitive)!=0 && checked.license.compare("CC0",Qt::CaseInsensitive)!=0) ||
            (!checked.redistribution.isEmpty() && checked.redistribution!="allowed"))
            return fail("Resource redistribution declaration changed.");
        for (const auto &dep:checked.dependencies) needed.insert(dep);
        QJsonObject metadata{{"version",1},{"type","utf8-text"},{"id",checked.id},{"category",checked.category},
            {"name",checked.name},{"edition",checked.edition},{"language",checked.language},{"publisher",checked.publisher},
            {"source",checked.source},{"license",checked.license},{"payload",checked.payload},{"sha256",checked.digest},
            {"description",checked.description},{"attribution",checked.attribution},{"resourceVersion",checked.resourceVersion},
            {"redistribution",checked.redistribution},{"dependencies",QJsonArray::fromStringList(checked.dependencies)}};
        total+=bytes.size();
        if (total>collectionBytes) return fail("Collection exceeds the 8 MiB payload limit.");
        resources.append(QJsonObject{{"manifest",metadata},
            {"size",double(bytes.size())},{"data",QString::fromLatin1(bytes.toBase64())}});
        ids.insert(item.id);
    }
    for (const auto &dep:needed) if (!ids.contains(dep))
        return fail("Select every required resource before export.");
    const QJsonObject object{{"format","testament-resource-pack"},{"version",2},
        {"id","pack-"+QUuid::createUuid().toString(QUuid::WithoutBraces)},{"title",title.trimmed()},
        {"description",description},{"publisher",publisher},{"packVersion","1"},{"created",QDate::currentDate().toString(Qt::ISODate)},
        {"resources",resources}};
    QTemporaryDir out(QFileInfo(path).absolutePath()+"/.pack-export-XXXXXX");
    if (!out.isValid() || !writeFile(out.filePath("collection.tpack"),QJsonDocument(object).toJson(QJsonDocument::Compact)) ||
        readCollection(out.filePath("collection.tpack")).entries.size()!=resources.size() ||
        !QFile::rename(out.filePath("collection.tpack"),path)) return fail("Collection export or validation failed.");
    message.clear();
    return true;
}

bool ModuleStore::replacementDependencies(const LocalModule &replacement) const {
    // Check the entire dependency graph so a replacement cannot introduce a cycle.
    QHash<QString,LocalModule> active;
    for (const auto &entry:installed()) if (entry.enabled && entry.id!=replacement.id) active.insert(entry.id,entry);
    if (replacement.enabled) active.insert(replacement.id,replacement);
    for (auto it=active.cbegin();it!=active.cend();++it)
        for (const auto &dep:it->dependencies) if (!active.contains(dep)) return false;
    if (!replacement.enabled) return true;
    QSet<QString> resolved;
    while (resolved.size()<active.size()) {
        const int before=resolved.size();
        for (auto it=active.cbegin();it!=active.cend();++it) {
            if (!resolved.contains(it.key()) &&
                std::all_of(it->dependencies.begin(),it->dependencies.end(),[&](const auto &dep) { return resolved.contains(dep); }))
                resolved.insert(it.key());
        }
        if (resolved.size()==before) return false;
    }
    return true;
}

QList<LocalModule> ModuleStore::versions(const QString &id) const {
    QList<LocalModule> result;
    if (!safeId(id) || QFileInfo(root).isSymLink()) return result;
    const auto path=QDir(root).filePath(".versions-"+id);
    if (QFileInfo(path).isSymLink()) return result;
    const auto entries=QDir(path).entryInfoList({"slot-*"},QDir::Dirs|QDir::NoDotAndDotDot|QDir::NoSymLinks);
    for (const auto &entry:entries) {
        LocalModule module;
        QByteArray bytes;
        QString reason;
        const auto recorded=QJsonDocument::fromJson(readBounded(entry.absoluteFilePath()+".retain",1024)).object();
        if (inspect(QDir(entry.absoluteFilePath()).filePath("manifest.json"),module,bytes,reason) && module.id==id &&
            recorded.value("id")==module.id && recorded.value("version")==version(module) && recorded.value("sha256")==module.digest)
            result.append(module);
    }
    return result;
}

LocalModule ModuleStore::previous(const LocalModule &current) const {
    LocalModule result;
    for (const auto &candidate:versions(current.id))
        if (ResourceCatalog::newer(version(current),version(candidate)) &&
            (result.id.isEmpty() || ResourceCatalog::newer(version(candidate),version(result))))
            result=candidate;
    return result;
}

qint64 ModuleStore::retainedVersionsBytes() const {
    qint64 bytes=0;
    if (QFileInfo(root).isSymLink()) return bytes;
    for (const auto &folder:QDir(root).entryInfoList({".versions-*"},QDir::Dirs|QDir::Hidden|QDir::NoSymLinks))
        for (const auto &item:versions(folder.fileName().mid(10))) bytes+=item.size;
    return bytes;
}

QString ModuleStore::previewUpdate(const QString &path,const QString &id) const {
    for (const auto &current:installed()) {
        if (current.id!=id) continue;
        for (const auto &candidate:packResources(path))
            if (candidate.id==id && candidate.category==current.category &&
                ResourceCatalog::newer(version(candidate),version(current))) return replacementDetails(current,candidate);
    }
    return {};
}

bool ModuleStore::updateFromPack(const QString &path,const QString &id) {
    const auto bundle=readCollection(path);
    if (!safeId(id) || bundle.entries.isEmpty() || QFileInfo(root).isSymLink())
        return fail("Select a valid version-2 text pack.");
    QLockFile lock(QDir(root).filePath(".library.lock"));
    if (!lock.tryLock(0)) return fail("Library is busy.");
    LocalModule current;
    for (const auto &item:installed()) if (item.id==id) { current=item; break; }
    if (current.id.isEmpty()) return fail("No matching installed text resource.");
    for (const auto &item:bundle.entries) {
        if (item.manifest.value("id").toString()!=id) continue;
        const auto retained=QDir(root).filePath(".versions-"+id);
        if (QFileInfo(retained).isSymLink() || !QDir().mkpath(retained)) return fail("Version storage is unavailable.");
        QTemporaryDir stage(QDir(retained).filePath("slot-XXXXXX"));
        if (!stage.isValid()) return fail("Replacement staging is unavailable.");
        const auto manifest=stage.filePath("manifest.json");
        if (!writeFile(manifest,QJsonDocument(item.manifest).toJson(QJsonDocument::Compact)) ||
            !writeFile(stage.filePath(item.manifest.value("payload").toString()),item.payload) ||
            (!current.enabled && !writeFile(stage.filePath(".disabled"),"disabled\n")))
            return fail("Could not stage the replacement.");
        LocalModule checked;
        QByteArray bytes;
        QString reason;
        if (!inspect(manifest,checked,bytes,reason)) return fail(reason);
        if (checked.category!=current.category || !ResourceCatalog::newer(version(checked),version(current)))
            return fail("Replacement must be a newer numeric version in the same category.");
        if (!replacementDependencies(checked)) return fail("Replacement has missing or cyclic active dependencies.");
        const auto marker=stage.path()+".retain";
        const QJsonObject record{{"id",current.id},{"version",version(current)},{"sha256",current.digest}};
        if (!writeFile(marker,QJsonDocument(record).toJson(QJsonDocument::Compact)))
            return fail("Could not record the predecessor.");
        if (!exchangeDirectories(current.directory,stage.path())) {
            QFile::remove(marker);
            return fail("Atomic directory exchange is unavailable. Installed resource was preserved.");
        }
        stage.setAutoRemove(false);
        message.clear();
        return true;
    }
    return fail("Selected resource is absent from the pack.");
}

QString ModuleStore::previewRollback(const QString &id) const {
    for (const auto &current:installed()) if (current.id==id) {
        const auto older=previous(current);
        if (!older.id.isEmpty()) return replacementDetails(current,older);
    }
    return {};
}

bool ModuleStore::rollback(const QString &id) {
    if (!safeId(id) || QFileInfo(root).isSymLink()) return fail("Library unavailable.");
    QLockFile lock(QDir(root).filePath(".library.lock"));
    if (!lock.tryLock(0)) return fail("Library is busy.");
    for (const auto &current:installed()) if (current.id==id) {
        const auto older=previous(current);
        if (older.id.isEmpty()) return fail("No validated earlier version is retained.");
        if (!replacementDependencies(older)) return fail("Earlier version has missing or cyclic active dependencies.");
        if (!exchangeDirectories(current.directory,older.directory)) return fail("Atomic rollback is unavailable.");
        message.clear();
        return true;
    }
    return fail("Resource is unavailable.");
}
