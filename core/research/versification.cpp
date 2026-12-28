#include "versification.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

bool VersificationMap::load(const QByteArray &document) {
    if (document.size() > 2 * 1024 * 1024) return false;
    QJsonParseError error;
    const auto root = QJsonDocument::fromJson(document, &error).object();
    if (error.error != QJsonParseError::NoError || root.value("version").toInt() != 1 ||
        !root.value("mappings").isArray()) return false;

    decltype(mappings) staged;
    const QHash<QString, MappingStatus> statuses{{"exact", MappingStatus::Exact}, {"range", MappingStatus::Range},
        {"missing", MappingStatus::Missing}, {"ambiguous", MappingStatus::Ambiguous},
        {"rejected", MappingStatus::Rejected}};
    auto references = [](const QJsonValue &value, QStringList &list) {
        if (!value.isArray() || value.toArray().size() > 500) return false;
        QSet<QString> seen;
        for (const auto &item : value.toArray()) {
            const auto label = item.toString();
            if (label.trimmed().isEmpty() || label.size() > 200 || seen.contains(label)) return false;
            seen.insert(label);
            list.append(label);
        }
        return true;
    };
    for (const auto &row : root.value("mappings").toArray()) {
        const auto entry = row.toObject();
        const auto from = entry.value("from").toString();
        const auto to = entry.value("to").toString();
        const auto status = entry.value("status").toString();
        VerseMapping mapping;
        mapping.provenance = entry.value("provenance").toString();
        if (from.trimmed().isEmpty() || to.trimmed().isEmpty() || from == to ||
            !statuses.contains(status) || mapping.provenance.trimmed().isEmpty() ||
            !references(entry.value("source"), mapping.source) || mapping.source.isEmpty() ||
            !references(entry.value("target"), mapping.target)) return false;
        mapping.status = statuses.value(status);
        if (mapping.status == MappingStatus::Exact && (mapping.source.size() != 1 || mapping.target.size() != 1))
            return false;
        if (mapping.status == MappingStatus::Range && mapping.target.isEmpty()) return false;
        if (mapping.status == MappingStatus::Missing && !mapping.target.isEmpty()) return false;
        for (const auto &label : mapping.source) {
            auto &index = staged[from][to];
            if (index.contains(label)) return false;
            index.insert(label, mapping);
        }
    }
    mappings.swap(staged);
    return true;
}

VerseMapping VersificationMap::resolve(const QString &from, const QString &to, const QString &label) const {
    const auto source = mappings.constFind(from);
    if (source == mappings.cend()) return {};
    const auto target = source->constFind(to);
    return target == source->cend() ? VerseMapping{} : target->value(label);
}
