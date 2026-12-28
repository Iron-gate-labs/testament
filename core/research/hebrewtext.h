#pragma once
#include <QList>
#include <QString>
#include <QStringList>

struct HebrewToken {
    QString text, id, lemma, morphology;
    bool word = false;
    QString strongs() const;
};

struct HebrewVerse {
    int chapter = 0;
    QString label;
    QList<HebrewToken> tokens;
};

struct HebrewBook {
    QString osis, title, sha256;
    int chapters, verses, words;
};
const QList<HebrewBook> &hebrewBooks();
QList<HebrewVerse> readHebrewBook(const QString &filename, const HebrewBook &book);
QList<HebrewVerse> readHebrewRuth(const QString &filename);
