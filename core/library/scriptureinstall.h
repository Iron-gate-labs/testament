#pragma once
#include <QByteArray>
#include <QHash>
#include <QString>

QString reviewedScriptureDigest();
QString scriptureSnapshotName(const QString &baseline);
bool installReviewedScripture(const QString &archivePath, const QString &baseline,
                              const QString &destination, QString &error);


struct ScriptureEditionManifest {
    QString id, name, edition, license, source, attribution;
    QString sourceFile, sourceDigest, verseDigest;
    QHash<QString,QString> bookAliases;
    int records=0, books=0, chapters=0;
};

bool publishScriptureEdition(const ScriptureEditionManifest &manifest, const QByteArray &verseFile,
                             const QString &baseline, const QString &destination, QString &error);
