#include "scriptureinstall.h"
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStringDecoder>
#include <QTemporaryDir>
#include <QUuid>
#include <QDir>
#include <QSet>
#include <archive.h>
#include <archive_entry.h>
#include <memory>

QString reviewedScriptureDigest()
{
    return "f0b20b2473b3ed30dcee584b2311b6a1db27b32e714f1a2b0e97d01ba179f284";
}

QString scriptureSnapshotName(const QString &baseline)
{
    QFile source(baseline);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!source.open(QIODevice::ReadOnly) || !hash.addData(&source))
        return {};
    return QStringLiteral("rv1909-%1.sqlite").arg(QString::fromLatin1(hash.result().toHex()));
}

static QByteArray verseFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() != 4403456)
        return {};
    const auto archiveBytes = file.read(4403457);
    if (QCryptographicHash::hash(archiveBytes, QCryptographicHash::Sha256).toHex()
        != reviewedScriptureDigest().toLatin1())
        return {};
    std::unique_ptr<archive, decltype(&archive_read_free)> reader(archive_read_new(), archive_read_free);
    archive_read_support_format_zip(reader.get());
    if (archive_read_open_memory(reader.get(), archiveBytes.constData(), archiveBytes.size()) != ARCHIVE_OK)
        return {};
    archive_entry *entry = nullptr;
    while (archive_read_next_header(reader.get(), &entry) == ARCHIVE_OK) {
        if (QByteArray(archive_entry_pathname(entry)) != "spaRV1909_vpl.txt")
            continue;
        if (archive_entry_filetype(entry) != AE_IFREG || archive_entry_size(entry) != 4236102)
            return {};
        QByteArray bytes;
        char buffer[65536];
        while (bytes.size() <= 4236102) {
            const auto count = archive_read_data(reader.get(), buffer, sizeof buffer);
            if (count == 0)
                return bytes.size() == 4236102 ? bytes : QByteArray{};
            if (count < 0)
                return {};
            bytes.append(buffer, count);
        }
    }
    return {};
}

static bool populate(QSqlDatabase &db, const ScriptureEditionManifest &manifest, const QString &verses)
{
    QSqlQuery query(db);
    if (!query.exec("PRAGMA foreign_keys=ON") || !db.transaction() ||
        !query.prepare("INSERT INTO translations VALUES(?,?,?,?,?,?)")) return false;
    for (const auto &value : {manifest.id,manifest.name,manifest.edition,manifest.license,
                               manifest.source,manifest.attribution})
        query.addBindValue(value.isNull() ? QStringLiteral("") : value);
    if (!query.exec() || !query.prepare(
        "INSERT INTO verses(translation_id,book_code,chapter,verse_label,source_order,text) VALUES(?,?,?,?,?,?)"))
        return false;
    const QRegularExpression pattern(R"(^([A-Z0-9]{3}) ([1-9][0-9]{0,2}):([0-9]{1,3}[a-z]?(?:-[0-9]{1,3}[a-z]?)?) (.*)$)");
    qint64 order = 0;
    QSet<QString> books, chapters;
    for (auto line : QStringView(verses).split(u'\n')) {
        if (line.isEmpty() && order == manifest.records) continue;
        if (order>=manifest.records || line.size()>65536) return false;
        if (line.endsWith(u'\r'))
            line.chop(1);
        const auto match = pattern.matchView(line);
        if (!match.hasMatch())
            return false;
        const auto originalBook = match.captured(1);
        const auto book = manifest.bookAliases.value(originalBook, originalBook);
        const auto chapter = match.captured(2);
        books.insert(book);
        chapters.insert(book + chapter);
        query.bindValue(0,manifest.id);
        query.bindValue(1, book);
        query.bindValue(2, chapter.toInt());
        query.bindValue(3, match.captured(3));
        query.bindValue(4, ++order);
        query.bindValue(5, match.capturedLength(4) ? match.captured(4) : QStringLiteral(""));
        if (!query.exec())
            return false;
    }
    if (order != manifest.records || books.size() != manifest.books || chapters.size() != manifest.chapters ||
        !query.prepare("INSERT INTO import_manifest VALUES(?,?,?)"))
        return false;
    query.addBindValue(manifest.id);
    query.addBindValue(manifest.sourceFile);
    query.addBindValue(manifest.sourceDigest);
    const bool valid = query.exec() &&
           query.exec("INSERT INTO verse_fts(verse_fts) VALUES('rebuild')") &&
           query.exec("INSERT INTO verse_fts(verse_fts,rank) VALUES('integrity-check',1)") &&
           query.exec("PRAGMA foreign_key_check") && !query.next() &&
           query.exec("PRAGMA quick_check") && query.next() && query.value(0).toString() == "ok";
    query.finish();
    return valid && db.commit();
}

bool publishScriptureEdition(const ScriptureEditionManifest &manifest,const QByteArray &bytes,
                             const QString &baseline,const QString &destination,QString &error)
{
    const QRegularExpression id(R"(^[A-Za-z0-9][A-Za-z0-9_-]{0,63}\z)");
    const QRegularExpression digest(R"(^[a-f0-9]{64}\z)");
    const QRegularExpression unsafe(R"([/\\\x00-\x1f])");
    if (!id.match(manifest.id).hasMatch() || manifest.name.trimmed().isEmpty() || manifest.name.size()>200 ||
        manifest.license.trimmed().isEmpty() || manifest.source.trimmed().isEmpty() ||
        manifest.records<1 || manifest.records>250000 || manifest.books<1 || manifest.books>100 ||
        manifest.chapters<1 || manifest.chapters>3000 || manifest.sourceFile.isEmpty() ||
        manifest.sourceFile=="." || manifest.sourceFile==".." || manifest.sourceFile.contains(unsafe) ||
        !digest.match(manifest.sourceDigest).hasMatch() || bytes.isEmpty() || bytes.size()>16*1024*1024 ||
        QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex()!=manifest.verseDigest.toLatin1()) {
        error="The reviewed manifest or verse payload failed validation.";
        return false;
    }
    QStringDecoder decoder(QStringDecoder::Utf8);
    const QString verses=decoder(bytes);
    if (decoder.hasError() || verses.contains(QChar::Null)) {
        error="The verse payload must be valid UTF-8 text.";
        return false;
    }
    const auto parent = QFileInfo(destination).absolutePath();
    if (destination.isEmpty() || QFileInfo::exists(destination) || QFileInfo::exists(destination + ".archived") || !QDir().mkpath(parent)) {
        error = "The edition is already installed or the profile directory is unavailable.";
        return false;
    }
    QTemporaryDir temp(parent + "/scripture-XXXXXX");
    const auto staged = temp.filePath("scripture.sqlite");
    if (!temp.isValid() || !QFile::copy(baseline, staged) ||
        !QFile::setPermissions(staged, QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
        error = "Could not prepare a private copy of the Scripture snapshot.";
        return false;
    }
    const auto connection = QUuid::createUuid().toString();
    bool ready;
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(staged);
        ready = db.open() && populate(db, manifest, verses);
        if (!ready)
            db.rollback();
        db.close();
    }
    QSqlDatabase::removeDatabase(connection);
    if (!ready || !QFile::rename(staged, destination)) {
        error = "Scripture validation or publication failed. The baseline edition database is unchanged.";
        return false;
    }
    return true;
}


bool installReviewedScripture(const QString &archivePath,const QString &baseline,
                              const QString &destination,QString &error)
{
    const auto bytes=verseFile(archivePath);
    if (bytes.isEmpty()) {
        error="The file does not match the reviewed Reina Valera 1909 archive.";
        return false;
    }
    const ScriptureEditionManifest manifest{
        "spaRV1909","Reina Valera 1909","eBible.org 2026-10-30 VPL snapshot","Public domain",
        "https://ebible.org/details.php?id=spaRV1909",
        "Reina y Valera. Source files dated 2015-08-10. Publisher-declared public domain.",
        "spaRV1909_vpl.zip",reviewedScriptureDigest(),
        QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex()),
        {{"SOL","SNG"},{"EZE","EZK"},{"JOE","JOL"},{"NAH","NAM"},{"MAR","MRK"},{"JOH","JHN"},
         {"PHI","PHP"},{"JAM","JAS"},{"1JO","1JN"},{"2JO","2JN"},{"3JO","3JN"}},
        31102,66,1189
    };
    return publishScriptureEdition(manifest,bytes,baseline,destination,error);
}
