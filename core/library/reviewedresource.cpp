#include "reviewedresource.h"
#include "modulestore.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QXmlStreamReader>

namespace {
constexpr qint64 originalSize=24538;
const QString resourceId="engwebp-glossary-20261124";
const QString publisherUrl="https://ebible.org/engwebp/GLO01.htm";
const QString digest="272850d0c3367b52e7ee29f9327c422cf3eb96238577d3c05c523915acff6b34";

bool write(const QString &path,const QByteArray &bytes) {
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes)==bytes.size() && file.commit();
}
}

QString reviewedGlossaryDigest() { return digest; }
bool isReviewedGlossaryDigest(const QString &value) { return digest==value; }
bool isReviewedGlossary(const CatalogResource &resource) {
    return resource.id==resourceId && resource.format=="reviewed-web-glossary" && resource.bytes==originalSize &&
        isReviewedGlossaryDigest(resource.sha256) && resource.download==QUrl(publisherUrl);
}

QByteArray convertReviewedGlossary(const QByteArray &source,QString &error) {
    error="Publisher page differs from the reviewed edition or could not be read.";
    if (source.size()!=originalSize || QCryptographicHash::hash(source,QCryptographicHash::Sha256).toHex()!=digest.toLatin1())
        return {};
    static const QByteArray marker="<div class=\"main\">";
    const auto begin=source.indexOf(marker)+marker.size();
    const auto end=source.indexOf("<ul class='tnav'>",begin);
    if (begin<marker.size() || end<begin) return {};
    QXmlStreamReader xml("<root>"+source.mid(begin,end-begin)+"</root>");
    QStringList blocks;
    QString block;
    QString category;
    int depth=0, terms=0;
    error="Reviewed glossary structure did not match.";
    while (!xml.atEnd()) {
        const auto token=xml.readNext();
        if (token==QXmlStreamReader::DTD || token==QXmlStreamReader::EntityReference) return {};
        if (token==QXmlStreamReader::StartElement) {
            ++depth;
            const auto name=xml.name();
            if (depth==1 && name==QStringLiteral("root")) continue;
            if (depth==2 && name==QStringLiteral("div")) {
                category=xml.attributes().value("class").toString();
                if (category!="mt" && category!="ip" && category!="ili") return {};
                block.clear();
            } else if (depth==3 && (name==QStringLiteral("a") || name==QStringLiteral("span"))) {
                if (name==QStringLiteral("span") && xml.attributes().value("class")!=QStringLiteral("k")) return {};
            } else return {};
        } else if (token==QXmlStreamReader::Characters && depth>=2) {
            block+=xml.text();
        } else if (token==QXmlStreamReader::EndElement) {
            if (depth==3 && xml.name()==QStringLiteral("span")) block+='\n';
            if (depth==2) {
                const auto lines=block.split('\n');
                QStringList clean;
                for (const auto &line:lines) if (!line.trimmed().isEmpty()) clean.append(line.simplified());
                if (clean.isEmpty()) return {};
                if (category=="ili") {
                    if (clean.size()!=2) return {};
                    ++terms;
                }
                blocks.append(clean.join('\n'));
            }
            --depth;
        }
    }
    if (xml.hasError() || depth || terms!=94 || blocks.size()!=96 || blocks.first()!="World English Bible Glossary")
        return {};
    error.clear();
    return (blocks.join("\n\n")+'\n').toUtf8();
}

bool installReviewedGlossary(ModuleStore &store,const QString &path,QString &error) {
    QFile file(path);
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink() || !file.open(QIODevice::ReadOnly) || file.size()!=originalSize) {
        error="Could not open the exact reviewed glossary source.";
        return false;
    }
    const auto bytes=convertReviewedGlossary(file.read(originalSize+1),error);
    if (bytes.isEmpty()) return false;
    QTemporaryDir draft;
    if (!draft.isValid()) { error="Could not create a glossary staging folder."; return false; }
    const QJsonObject manifest{{"version",1},{"type","utf8-text"},{"id",resourceId},{"category","Dictionaries"},
        {"name","World English Bible Glossary"},{"edition","Protestant Edition, publisher snapshot 2026-11-24"},
        {"resourceVersion","1"},{"publisher","eBible.org"},{"language","English"},{"source",publisherUrl},
        {"license","Public domain"},{"redistribution","allowed"},{"attribution","World English Bible Glossary, eBible.org"},
        {"description","Publisher reference text rendered as plain UTF-8. Original page SHA-256 "+digest},
        {"payload","glossary.txt"},{"sha256",QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex())}};
    const auto manifestPath=draft.filePath("manifest.json");
    if (!write(manifestPath,QJsonDocument(manifest).toJson()) || !write(draft.filePath("glossary.txt"),bytes)) {
        error="Could not write glossary staging files.";
        return false;
    }
    if (!store.install(manifestPath)) { error=store.error(); return false; }
    error.clear();
    return true;
}
