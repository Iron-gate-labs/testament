#include "researchnavigation.h"
#include "versification.h"
#include <QTextStream>
#include <QFile>

int main(int argc, char **argv) {
    QTextStream out(stdout);
    bool passed = true;
    auto check = [&](bool ok, const char *label) {
        out << (ok ? "PASS " : "FAIL ") << label << Qt::endl;
        passed &= ok;
    };
    ResearchNavigation navigation;
    const ResearchStop verse{{ResearchKind::Verse, "engwebp", {}, "JHN", "16", {}, 3}, "John 3:16"};
    const ResearchStop place{savedResearchTarget("Atlas", "sample"), "Fixture place"};
    check(!navigation.visit({}) && navigation.visit(verse) && navigation.visit(place), "validate typed targets");
    check(navigation.back() && navigation.back()->target == verse.target && !navigation.forward(), "back entry");
    navigation.move(-1);
    check(navigation.forward() && navigation.forward()->target == place.target, "forward entry");
    auto lexical = savedResearchTarget("Lexicon", "H7225");
    check(navigation.visit({lexical, "Lemma"}) && !navigation.forward() &&
          navigation.recent().size() == 3, "new branch drops forward but retains recent");
    check(navigation.visit({lexical, "Refreshed lemma"}) && navigation.recent().size() == 3 &&
          navigation.recent().first().label == "Refreshed lemma", "deduplicated recent entries");
    check(!savedResearchTarget("unqualified", "id").valid() && lexical.dataset == "strongs:xml",
          "legacy data routes through explicit namespaces");
    {
        ResearchTarget range{ResearchKind::Passage, "engwebp", {}, "JHN", {}, {}, 3};
        range.endChapter = 4;
        ResearchTarget sameStart{ResearchKind::Passage, "engwebp", {}, "JHN", {}, {}, 3};
        check(range.valid() && !sameStart.valid() && !(range == sameStart),
              "cross-chapter chapter ranges are distinct, valid passage targets");
    }
    for (int i = 0; i < 70; ++i)
        navigation.visit({savedResearchTarget("Atlas", QString::number(i)), "Fixture"});
    check(navigation.recent().size() == 48, "recent history bounded");
    VersificationMap map;
    check(map.load(R"({"version":1,"mappings":[
       {"from":"fixture-a","to":"fixture-b","status":"range","source":["a","b"],"target":["c"],
        "provenance":"Synthetic combined-label fixture"},
       {"from":"fixture-b","to":"fixture-a","status":"missing","source":["d"],"target":[],
        "provenance":"Synthetic missing-label fixture"}]})"), "load reviewed mapping schema");
    check(map.resolve("fixture-a","fixture-b","b").navigable() &&
          map.resolve("fixture-a","fixture-b","b").target == QStringList{"c"}, "many-to-one mapping");
    check(!map.resolve("fixture-a","fixture-b","c").navigable() &&
          map.resolve("fixture-b","fixture-a","d").status == MappingStatus::Missing &&
          map.resolve("engwebp","eng-asv","JHN.3.16").status == MappingStatus::Unresolved,
          "no same-number inference or navigation for missing targets");
    QFile review(argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString{});
    VersificationMap joel;
    check(review.open(QIODevice::ReadOnly) && joel.load(review.readAll()), "load reviewed Joel mapping");
    check(joel.resolve("oshb", "engwebp", "JOL.3.1").target == QStringList{"JOL.2.28"} &&
          joel.resolve("engwebp", "oshb", "JOL.2.32").target == QStringList{"JOL.3.5"},
          "qualified bidirectional Joel chapter shift");
    check(!joel.resolve("oshb", "engwebp", "JOL.3.6").navigable() &&
          !joel.resolve("oshb", "eng-asv", "JOL.3.1").navigable(),
          "out-of-scope references remain unresolved");
    return passed ? 0 : 1;
}
