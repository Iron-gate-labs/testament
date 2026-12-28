#include "swordadapter.h"
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <swmgr.h>
#include <swmodule.h>
#include <versekey.h>

namespace {
QString utf8(const char *text) { return text ? QString::fromUtf8(text) : QString{}; }
bool moduleTreeSafe(const QString &path) {
    const QFileInfo root(path);
    if (!root.isDir() || root.canonicalFilePath() != QDir::cleanPath(root.absoluteFilePath())) return false;
    QDirIterator files(path, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    qsizetype count = 0;
    qint64 bytes = 0;
    while (files.hasNext()) {
        files.next();
        const auto entry = files.fileInfo();
        if (++count > 1500 || entry.isSymLink() || (!entry.isDir() && !entry.isFile())) return false;
        if (entry.isFile()) {
            bytes += entry.size();
            if (bytes > 64 * 1024 * 1024) return false;
        }
    }
    return true;
}
bool stageModules(const QString &root, const QDir &stage, const QString &indexModule = {}) {
    QDir source(root);
    const QFileInfo configFolder(source.filePath("mods.d"));
    if (!configFolder.isDir() || configFolder.isSymLink() || !stage.mkdir("mods.d")) return false;
    QDir conf(configFolder.absoluteFilePath());
    const auto files = conf.entryInfoList({"*.conf"}, QDir::Files | QDir::NoSymLinks);
    if (files.isEmpty() || files.size() > 100) return false;
    const QSet<QString> fields{"DataPath","ModDrv","Description","Encoding","Lang","Versification",
        "SourceType","BlockType","CompressType","Copyright","CopyrightHolder","TextSource","Abbreviation"};
    static const QRegularExpression header("^\\[([A-Za-z0-9_-]{1,64})\\]$");
    static const QRegularExpression relative("^(?:\\./)?modules/(?:[A-Za-z0-9_-]+/){0,8}[A-Za-z0-9_-]+/?$");
    QSet<QString> ids;
    for (const auto &item : files) {
        QFile file(item.absoluteFilePath());
        if (item.size() > 16384 || !file.open(QIODevice::ReadOnly)) return false;
        const auto lines = QString::fromUtf8(file.read(16385)).split('\n');
        QString module;
        QMap<QString, QString> values;
        for (const auto &raw : lines) {
            const auto line = raw.trimmed();
            if (line.startsWith('[')) {
                const auto match = header.match(line);
                if (!module.isEmpty() || !match.hasMatch()) return false;
                module = match.captured(1);
            } else if (line.contains('=')) {
                const auto key = line.section('=', 0, 0).trimmed();
                const auto value = line.section('=', 1).trimmed();
                if (!fields.contains(key)) continue;
                if (value.contains(QChar::Null) || (values.contains(key) && key == "DataPath")) return false;
                values.insert(key, value);
            }
        }
        if (module.isEmpty() || ids.contains(module.toCaseFolded())) return false;
        ids.insert(module.toCaseFolded());
        auto data = values.value("DataPath");
        if (!relative.match(data).hasMatch()) return false;
        const auto full = source.absoluteFilePath(QDir::cleanPath(data));
        const QFileInfo directory(full);
        if (!directory.isDir() || directory.isSymLink() || directory.canonicalFilePath() != full) return false;
        const auto driver = values.value("ModDrv");
        if (driver != "RawText" && driver != "RawText4" && driver != "zText" && driver != "RawCom" && driver != "zCom")
            continue;
        if (!indexModule.isEmpty() && indexModule != module) continue;
        const auto relativeData = "data/" + module;
        if (!QDir().mkpath(stage.filePath(relativeData))) return false;
        if (!indexModule.isEmpty()) {
            QDir original(full);
            qint64 copied = 0;
            for (const auto &segment : original.entryInfoList(QDir::Files | QDir::NoSymLinks)) {
                copied += segment.size();
                if (copied > 64 * 1024 * 1024 ||
                    !QFile::copy(segment.absoluteFilePath(), stage.filePath(relativeData + "/" + segment.fileName())))
                    return false;
            }
        }
        values["DataPath"] = "./" + relativeData + '/';
        QFile copy(stage.filePath("mods.d/" + module + ".conf"));
        if (!copy.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return false;
        QByteArray config = "[" + module.toUtf8() + "]\n";
        for (auto it = values.begin(); it != values.end(); ++it)
            config += it.key().toUtf8() + "=" + it.value().toUtf8() + "\n";
        if (copy.write(config) != config.size()) return false;
    }
    return true;
}
}
SwordResult inspectSword(const QString &root, const QString &id, const QString &reference) {
    QTemporaryDir stage;
    if (!stage.isValid() || !moduleTreeSafe(root) || !stageModules(root, QDir(stage.path()), id))
        return {{}, "Choose a bounded local SWORD root with safe module paths.", {}};
    sword::SWMgr manager(QFile::encodeName(stage.path()).constData(), true, nullptr, false, false);
    SwordResult result;
    for (const auto &entry : manager.getModules()) result.modules << utf8(entry.first.c_str());
    if (id.isEmpty()) return result;
    auto *module = manager.getModule(id.toUtf8().constData());
    if (!module) { result.error = "Module is unavailable or unsupported."; return result; }
    const auto encoding = utf8(module->getConfigEntry("Encoding"));
    result.text = QString("%1 (%2)\nLanguage: %3\nType: %4\nVersification: %5\nSource: %6\nCopyright: %7")
        .arg(utf8(module->getDescription()), id, utf8(module->getConfigEntry("Lang")), utf8(module->getType()),
             utf8(module->getConfigEntry("Versification")), utf8(module->getConfigEntry("TextSource")),
             utf8(module->getConfigEntry("Copyright")));
    if (reference.isEmpty()) return result;
    static const QRegularExpression syntax("^([1-4]?[A-Za-z]{2,16})\\.([1-9][0-9]{0,2})\\.([1-9][0-9]{0,2})$");
    const auto match = syntax.match(reference);
    auto *key = dynamic_cast<sword::VerseKey *>(module->getKey());
    if (!match.hasMatch() || !key || encoding.compare("UTF-8", Qt::CaseInsensitive) != 0) {
        result.error = "Enter a canonical OSIS book.chapter.verse for a UTF-8 verse module.";
        return result;
    }
    key->setAutoNormalize(false);
    const auto chapter = match.captured(2).toInt();
    const auto verse = match.captured(3).toInt();
    const auto book = match.captured(1);
    if (module->setKeyText(reference.toUtf8().constData()) != 0 || utf8(key->getOSISBookName()) != book ||
        chapter != key->getChapter() || verse != key->getVerse() || chapter > key->getChapterMax() ||
        verse > key->getVerseMax()) {
        result.error = "Reference is outside this module's versification.";
        return result;
    }
    const auto text = utf8(module->getRawEntry());
    if (text.isEmpty()) result.error = "No text is present at that reference.";
    else if (text.size() > 16000) result.error = "Module entry exceeds the display limit.";
    else result.text += "\n\n" + reference + "\n" + text;
    return result;
}

SwordResult searchSword(const QString &root, const QString &module, const QString &query,
                        const std::function<bool(int)> &progress) {
    static const QRegularExpression word(R"(^[\p{L}\p{N}]{2,48}$)");
    if (module.isEmpty() || !word.match(query).hasMatch()) return {{}, "Enter one word to search.", {}};
    if (progress && !progress(0)) return {{}, "Search cancelled.", {}};
    QTemporaryDir stage;
    if (!stage.isValid() || !moduleTreeSafe(root) || !stageModules(root, QDir(stage.path()), module))
        return {{}, "Could not create private index input.", {}};
    sword::SWMgr manager(QFile::encodeName(stage.path()).constData(), true, nullptr, false, false);
    auto *entry = manager.getModule(module.toUtf8().constData());
    struct IndexObserver {
        const std::function<bool(int)> &progress;
        bool cancelled = false;
    } observer{progress};
    if (progress && !progress(0)) return {{}, "Search cancelled.", {}};
    const auto report = [](char value, void *context) {
        auto &observer = *static_cast<IndexObserver *>(context);
        if (observer.progress && !observer.cancelled)
            observer.cancelled = !observer.progress(qBound(0, int(value), 100));
    };
    if (!entry || !dynamic_cast<sword::VerseKey *>(entry->getKey()) ||
        entry->createSearchFramework(report, &observer) != 0 || !entry->hasSearchFramework())
        return {{}, "The module could not create a disposable search index.", {}};
    if (observer.cancelled || (progress && !progress(100))) return {{}, "Search cancelled.", {}};
    const auto &matches = entry->search(query.toUtf8().constData(), -4);
    if (progress && !progress(100)) return {{}, "Search cancelled.", {}};
    QStringList lines;
    for (int i = 0; i < qMin(matches.getCount(), 100); ++i) {
        const auto *reference = matches.getElement(i);
        if (reference) lines << module + " · " + utf8(reference->getText());
    }
    return {lines.isEmpty() ? QString("No matching references.") : lines.join('\n'), {}, {}};
}
