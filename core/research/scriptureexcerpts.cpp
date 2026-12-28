#include "scriptureexcerpts.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QRegularExpression>

namespace {
QStringList passageText(ScriptureEngine &engine, const QString &edition, const ScriptureReference &reference) {
    const ScriptureChapter chapter{reference.book, {}, {}, 0, reference.chapter};
    QStringList text;
    bool collect = false;
    for (const auto &verse : engine.readChapter(edition, chapter)) {
        if (verse.first == reference.firstVerse) collect = true;
        if (!collect) continue;
        text.append(verse.second);
        if (reference.lastVerse.isEmpty() || verse.first == reference.lastVerse) return text;
    }
    return {};
}
}

ScriptureExcerpts loadScriptureExcerpts(const QString &path, ScriptureEngine &engine) {
    ScriptureExcerpts result;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 65536) {
        result.error = "Scripture research excerpts unavailable.";
        return result;
    }
    const auto document = QJsonDocument::fromJson(file.read(65537)).object();
    result.edition = document.value("edition").toString();
    auto invalid = [] {
        return ScriptureExcerpts{{}, {}, {}, "Research excerpts failed source validation."};
    };
    if (document.value("version").toInt() != 1 || result.edition != "engwebp") return invalid();
    QSet<QString> ids;
    for (const auto &item : document.value("genealogies").toArray()) {
        const auto obj = item.toObject();
        LineageAccount account{obj.value("id").toString(), obj.value("title").toString(), {}};
        const auto book = obj.value("book").toString();
        const int chapter = obj.value("chapter").toInt();
        if (account.id.isEmpty() || ids.contains(account.id) || account.title.isEmpty()) return invalid();
        ids.insert(account.id);
        QSet<QString> hasParent;
        QHash<QString, QString> names;
        for (const auto &node : obj.value("edges").toArray()) {
            const auto row = node.toArray();
            if (row.size() != 5) return invalid();
            TextualLineage edge{row.at(0).toString(), row.at(1).toString(), row.at(2).toString(),
                                row.at(3).toString(), {book, chapter, row.at(4).toString(), {}}, {}};
            if (edge.parentId.isEmpty() || edge.childId.isEmpty() || edge.parentId == edge.childId ||
                hasParent.contains(edge.childId) || names.contains(edge.childId) || edge.parent.isEmpty() ||
                edge.child.isEmpty() || names.value(edge.parentId, edge.parent) != edge.parent) return invalid();
            const auto source = passageText(engine, result.edition, edge.reference).value(0);
            const auto parent=QRegularExpression::escape(edge.parent);
            const auto child=QRegularExpression::escape(edge.child);
            const auto prefix=QStringLiteral(R"((?<![\p{L}])%1(?: lived [\p{L} -]+ years,? (?:(?:and|then) )?| ))").arg(parent);
            const auto children=QStringLiteral(R"((?:[\p{L}]+(?:, (?:and )?| and )){0,2}%1(?:[ .,;]|$))").arg(child);
            const QRegularExpression attested(prefix+"became the father of "+children);
            const bool genesisFive=account.id=="genesis5" && book=="GEN" && chapter==5;
            const bool genesisEleven=account.id=="genesis11" && book=="GEN" && chapter==11;
            const bool contextualEvidence=
                (genesisFive && edge.parent=="Adam" && edge.child=="Seth" && source.startsWith("The days of Adam after he became the father of Seth ")) ||
                (genesisFive && edge.parent=="Lamech" && edge.child=="Noah" && source.startsWith("Lamech lived after he became the father of Noah ")) ||
                (genesisEleven && edge.parent=="Shem" && edge.child=="Arpachshad" &&
                 source.contains("Shem was one hundred years old when he became the father of Arpachshad "));
            if (!attested.match(source).hasMatch() && !contextualEvidence) return invalid();
            edge.evidence = source;
            hasParent.insert(edge.childId);
            names.insert(edge.parentId, edge.parent);
            names.insert(edge.childId, edge.child);
            account.edges.append(edge);
        }
        if (account.edges.isEmpty()) return invalid();
        result.lineages.append(account);
    }
    for (const auto &item : document.value("chronicles").toArray()) {
        const auto obj = item.toObject();
        NarrativeEvent event{obj.value("id").toString(), obj.value("era").toString(),
                             obj.value("title").toString(),
                             {obj.value("book").toString(), obj.value("chapter").toInt(),
                              obj.value("first").toString(), obj.value("last").toString()}, {}};
        const auto text = passageText(engine, result.edition, event.reference);
        if (event.id.isEmpty() || ids.contains(event.id) || event.title.isEmpty() || text.isEmpty()) return invalid();
        ids.insert(event.id);
        event.evidence = text.join("\n\n");
        result.events.append(event);
    }
    if (result.lineages.isEmpty() || result.events.isEmpty()) return invalid();
    return result;
}
