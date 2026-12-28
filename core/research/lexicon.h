#pragma once

#include <QList>
#include <QString>

struct LexicalEntry {
    QString id, language, lemma, transliteration, morphology;
    QString definition, derivation, gloss, attribution, version, license, url;
};

struct LexiconResults {
    QList<LexicalEntry> entries;
    QString error;
};

LexiconResults findLexicalEntries(const QString &database, const QString &text, const QString &language = {});
