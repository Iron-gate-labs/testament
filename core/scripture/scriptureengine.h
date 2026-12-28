#pragma once
#include <QSqlDatabase>
#include <QString>
#include <QList>
#include <QPair>
#include "search.h"
struct TranslationInfo { QString id, name, edition, license, source; };
struct ScriptureChapter { QString book, name, testament; int order, chapter; };
struct OriginalWord { QString surface, partOfSpeech, morphology, lemma; };
struct WordOccurrence { QString book, verse, surface; int chapter, position; };
class ScriptureEngine {
    QSqlDatabase db;
    QString message;
    void close();
    qint64 verseOrder(const QString &translation, const QString &book, int chapter, const QString &verse,
                      bool end);
public:
    ScriptureEngine() = default;
    ScriptureEngine(const ScriptureEngine &) = delete;
    ScriptureEngine &operator=(const ScriptureEngine &) = delete;
    ~ScriptureEngine();
    bool open(const QString &path);
    QString error() const { return message; }
    QList<QPair<QString,QString>> translations();
    QList<TranslationInfo> translationInfo();
    QList<ScriptureChapter> books();
    QList<OriginalWord> originalWords(const QString &translation, const QString &book, int chapter,
                                      const QString &verse);
    QList<WordOccurrence> lemmaOccurrences(const QString &translation, const QString &lemma);
    static const QStringList &canonicalOsisBooks();
    ScriptureReference reference(const QString &input);
    // Resolves a single verse, verse range, chapter or cross-chapter range in one translation.
    PassageText passage(const QString &translation, const ScriptureReference &reference);
    // Orders two verses of one translation canonically; returns 0 when either is unavailable.
    int compareVerses(const QString &translation, const QString &book, int chapter, const QString &verse,
                      const QString &otherBook, int otherChapter, const QString &otherVerse);
    SearchPage search(const SearchRequest &request);
    QList<ScriptureChapter> chapters(const QString &translation);
    QList<QPair<QString,QString>> readChapter(const QString &translation, const ScriptureChapter &chapter);
};
