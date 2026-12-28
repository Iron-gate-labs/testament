#pragma once

#include <QList>
#include <QString>

struct LocalDocument {
    QString title;
    QString format;
    QString text;
    QString error;
    bool ok() const { return error.isEmpty() && !text.trimmed().isEmpty(); }
};

struct FormattedChapter {
    QString title;
    QString html;
};

struct FormattedDocument {
    QString title;
    QString format;
    QString html;
    QList<FormattedChapter> chapters;
    QString sourcePath;
    QString error;
    bool ok() const { return error.isEmpty() && (!html.trimmed().isEmpty() || !chapters.isEmpty() || format == "PDF"); }
};

// Convert a user-selected local file into a UTF-8 reading copy.
// Scripts, remote resources and archive path traversal are rejected.
LocalDocument readLocalDocument(const QString &path);

// Build a formatted reading view. Remote resources and scripts stay excluded.
// PDF page rendering is handled by the Library viewer when Qt PDF widgets are present.
FormattedDocument readFormattedDocument(const QString &path);
