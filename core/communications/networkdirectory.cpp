#include "networkdirectory.h"
#include "ircclient.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

bool usableEndpoint(const NetworkEntry &p) {
    return !p.name.trimmed().isEmpty() && p.name.size() <= 100 && networkHostValid(p.host)
           && p.port > 0 && p.port <= 65535;
}

QList<QPair<QString,int>> parseAlternateEndpoints(const QStringList &values, int defaultPort) {
    static const QRegularExpression form(R"(^\s*(?:\[([0-9A-Fa-f:.]+)\]|([^\s:\[\]]+))(?::(\d{1,5}))?\s*$)");
    QList<QPair<QString,int>> result;
    for (const auto &value : values) {
        const auto match = form.match(value);
        if (!match.hasMatch()) continue;
        const auto host = match.captured(1).isEmpty() ? match.captured(2) : match.captured(1);
        const int port = match.captured(3).isEmpty() ? defaultPort : match.captured(3).toInt();
        if (!networkHostValid(host) || port < 1 || port > 65535 || result.contains({host, port})) continue;
        result.append({host, port});
        if (result.size() == 7) break;
    }
    return result;
}

namespace {
QStringList strings(const QJsonValue &value, int limit, int length) {
    QStringList result;
    for (const auto &item : value.toArray())
        if (item.isString() && !item.toString().isEmpty() && item.toString().size() <= length && result.size() < limit)
            result.append(item.toString());
    return result;
}
}

QList<NetworkEntry> readNetworkDirectory(const QByteArray &data) {
    if (data.size()>128*1024) return {};
    const auto root=QJsonDocument::fromJson(data).object();
    if (root.value("version").toInt()!=1) return {};
    QList<NetworkEntry> result;
    for (const auto &value:root.value("entries").toArray()) {
        const auto item=value.toObject();
        NetworkEntry row{item.value("name").toString(),item.value("host").toString(),
                         item.value("nick").toString(),item.value("user").toString(),
                         item.value("real").toString(),item.value("notes").toString(),
                         item.value("port").toInt(),item.value("tls").toBool(true),
                         strings(item.value("alternates"), 7, 260), strings(item.value("altnicks"), 4, 30)};
        if (usableEndpoint(row)) result.append(row);
        if (result.size()==64) break;
    }
    return result;
}

QByteArray writeNetworkDirectory(const QList<NetworkEntry> &entries) {
    QJsonArray output;
    for (const auto &row:entries) {
        if (!usableEndpoint(row)) continue;
        QJsonObject item{{"name",row.name},{"host",row.host},{"port",row.port},{"tls",row.tls},
            {"nick",row.nickname.left(100)},{"user",row.username.left(100)},
            {"real",row.realName.left(150)},{"notes",row.notes.left(500)}};
        if (!row.alternates.isEmpty()) item.insert("alternates", QJsonArray::fromStringList(row.alternates.mid(0, 7)));
        if (!row.alternateNicknames.isEmpty())
            item.insert("altnicks", QJsonArray::fromStringList(row.alternateNicknames.mid(0, 4)));
        output.append(item);
        if (output.size()==64) break;
    }
    return QJsonDocument(QJsonObject{{"version",1},{"entries",output}}).toJson(QJsonDocument::Compact);
}
