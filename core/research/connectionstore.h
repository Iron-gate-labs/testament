#pragma once

#include "personalstore.h"

struct PassageConnection {
    StudyPassage source, target;
    QString category, attribution, evidence, editorialNotes;
    QString verification, datasetVersion, license;
};

class ConnectionStore {
public:
    ConnectionStore() = default;
    ~ConnectionStore();
    ConnectionStore(const ConnectionStore &) = delete;
    ConnectionStore &operator=(const ConnectionStore &) = delete;
    static QStringList categories();
    bool open(const QString &path);
    bool ready() const { return db.isOpen(); }
    QString error() const { return message; }
    bool addPersonal(const StudyPassage &source, const StudyPassage &target, const QString &notes);
    // Modules supply validated records with explicit provenance. No external dataset is bundled.
    bool addSourced(const QList<PassageConnection> &entries);
    QList<PassageConnection> related(const StudyPassage &source);
private:
    QSqlDatabase db;
    QString message;
    void close();
    bool executeBatch(const QList<PassageConnection> &entries);
};
