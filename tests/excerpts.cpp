#include "scriptureexcerpts.h"
#include <QCoreApplication>
#include <QFile>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QTextStream>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTextStream log(stdout);
    bool success = true;
    auto check = [&](bool condition, const char *name) {
        log << (condition ? "PASS " : "FAIL ") << name << Qt::endl;
        success &= condition;
    };
    ScriptureEngine engine;
    check(engine.open(app.arguments().value(1)), "open source edition");
    auto excerpts = loadScriptureExcerpts(app.arguments().value(2), engine);
    check(excerpts.error.isEmpty() && excerpts.lineages.size() == 2 &&
          excerpts.lineages.at(0).edges.size() == 9 && excerpts.lineages.at(1).edges.size() == 13,
          "two separate accounts and source-attested lineage graph");
    check(excerpts.events.size() == 8 && excerpts.events.value(3).evidence.contains("Pentecost"),
          "relative timeline verifies evidence without absolute dates");
    QTemporaryDir temporary;
    QFile source(app.arguments().value(2));
    if (!source.open(QIODevice::ReadOnly)) return 1;
    auto contents = source.readAll();
    QFile invalid(temporary.filePath("invalid.json"));
    if (!invalid.open(QIODevice::WriteOnly)) return 1;
    contents.replace("\"David\", \"22\"", "\"Abraham\", \"22\"");
    invalid.write(contents);
    invalid.close();
    check(!loadScriptureExcerpts(invalid.fileName(), engine).error.isEmpty(), "reject unsupported kinship");
    const auto expanded=loadScriptureExcerpts(app.arguments().value(3),engine);
    check(expanded.error.isEmpty() && expanded.lineages.size()==3 && expanded.lineages.last().edges.size()==7 &&
          expanded.events.size()==13,"added Genesis relationship evidence and relative events");
    QElapsedTimer timer;
    timer.start();
    const auto research=loadScriptureExcerpts(app.arguments().value(4),engine);
    log << "Expanded excerpts load " << timer.nsecsElapsed()/1000000.0 << " ms" << Qt::endl;
    check(research.error.isEmpty() && research.lineages.size()==5 && research.events.size()==20,
          "expanded accounts and relative chronology load with source evidence");
    if (research.lineages.size()==5) {
        const auto &genesis=research.lineages.last();
        QStringList nahors;
        for (const auto &edge : genesis.edges)
            if (edge.child=="Nahor") nahors.append(edge.childId);
        check(genesis.edges.size()==12 && nahors==QStringList{"nahor-elder","nahor-younger"},
              "Genesis 11 preserves two account-scoped Nahor identities");
    }
    return success ? 0 : 1;
}
