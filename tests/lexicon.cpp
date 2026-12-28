#include "lexicon.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QTextStream>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTextStream out(stdout);
    int failures = 0;
    auto check = [&](bool condition, const char *message) {
        out << (condition ? "PASS " : "FAIL ") << message << Qt::endl;
        failures += !condition;
    };
    const auto dataset = app.arguments().value(1);
    QElapsedTimer timing;
    timing.start();
    const auto hebrew = findLexicalEntries(dataset, "h07225", "Hebrew");
    out << "Strong’s H7225 lookup " << timing.nsecsElapsed() / 1000000.0 << " ms" << Qt::endl;
    check(hebrew.error.isEmpty() && hebrew.entries.size() == 1 && hebrew.entries.first().lemma == "רֵאשִׁית" &&
          hebrew.entries.first().attribution.contains("Open Scriptures"), "Hebrew lemma, diacritics and provenance");
    const auto greek = findLexicalEntries(dataset, "λόγος", "Greek");
    bool logos = false;
    for (const auto &entry : greek.entries)
        logos |= entry.id == "G3056" && entry.lemma == "λόγος" && entry.license == "CC0 1.0";
    check(logos, "accent-insensitive Greek lookup with unchanged display form");
    check(findLexicalEntries(dataset, "G3056", "Aramaic").entries.isEmpty(), "language filter");
    check(findLexicalEntries(dataset, "G3056").entries.value(0).derivation.contains("G3004"),
          "publisher lexical identifiers preserved");
    check(!findLexicalEntries(dataset, "something said", "Greek").entries.isEmpty(), "definition search");
    QTemporaryDir empty;
    check(!findLexicalEntries(empty.filePath("absent"), "H7225").error.isEmpty(), "missing optional lexicon");
    return failures ? 1 : 0;
}
