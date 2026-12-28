#include "nzbimport.h"
#include "nntpclient.h"

#include <QMap>
#include <QSet>
#include <QXmlStreamReader>

QList<NzbFile> parseNzb(const QByteArray &xml,QString &error) {
    if (xml.isEmpty() || xml.size()>1024*1024) {
        error="NZB must be between 1 byte and 1 MiB.";
        return {};
    }
    QXmlStreamReader reader(xml);
    QList<NzbFile> files;
    QStringList path;
    NzbFile file;
    QMap<int,QString> ordered;
    QSet<QString> ids;
    qint64 declared=0;
    int segmentCount=0;
    error="Malformed or unsupported NZB.";
    while (!reader.atEnd()) {
        const auto token=reader.readNext();
        if (token==QXmlStreamReader::DTD || token==QXmlStreamReader::EntityReference) {
            error="NZB external entities and document type declarations are unsupported.";
            return {};
        }
        if (token==QXmlStreamReader::StartElement) {
            const auto name=reader.name().toString();
            const auto attrs=reader.attributes();
            const auto parent=path.isEmpty() ? QString{} : path.last();
            if (path.isEmpty()) {
                if (name!="nzb" || (!reader.namespaceUri().isEmpty() &&
                    reader.namespaceUri()!=QStringLiteral("http://www.newzbin.com/DTD/2003/nzb"))) return {};
            } else if (name=="file" && parent=="nzb") {
                if (files.size()>=64 || attrs.value("subject").size()>500) return {};
                file={attrs.value("subject").toString().simplified()};
                ordered.clear();
                ids.clear();
            } else if (name=="head" && parent=="nzb") {
            } else if (name=="meta" && parent=="head") {
                if (reader.readElementText().size()>500 || reader.hasError()) return {};
                continue;
            } else if ((name=="groups" || name=="segments") && parent=="file") {
            } else if (name=="group" && parent=="groups") {
                const auto group=reader.readElementText().trimmed();
                if (reader.hasError() || file.groups.size()>=32 || !NntpClient::validGroup(group) ||
                    file.groups.contains(group)) return {};
                file.groups.append(group);
                continue;
            } else if (name=="segment" && parent=="segments") {
                bool numberOk=false, sizeOk=false;
                const int number=attrs.value("number").toInt(&numberOk);
                const auto bytes=attrs.value("bytes").toLongLong(&sizeOk);
                auto id=reader.readElementText().trimmed();
                if (!id.startsWith('<')) id='<'+id+'>';
                if (reader.hasError() || !numberOk || !sizeOk || number<1 || number>256 ||
                    ordered.contains(number) || !NntpClient::validMessageId(id) || ids.contains(id) ||
                    ++segmentCount>4096 || bytes<1 || bytes>1024LL*1024*1024-declared) return {};
                declared+=bytes;
                file.advertised+=bytes;
                ordered.insert(number,id);
                ids.insert(id);
                continue;
            } else return {};
            path.append(name);
        } else if (token==QXmlStreamReader::EndElement) {
            if (path.isEmpty() || path.takeLast()!=reader.name()) return {};
            if (reader.name()==QStringLiteral("file")) {
                if (file.groups.isEmpty() || ordered.isEmpty() || ordered.lastKey()!=ordered.size()) return {};
                for (const auto &id:ordered) file.ids.append(id);
                files.append(file);
            }
        } else if (token==QXmlStreamReader::Characters && !reader.isWhitespace()) return {};
    }
    if (reader.hasError() || !path.isEmpty() || files.isEmpty()) return {};
    error.clear();
    return files;
}
