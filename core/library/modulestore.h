#pragma once

#include <QList>
#include <QString>
#include <QStringList>

struct LocalModule {
    QString id, category, name, edition, language, publisher, source, license;
    QString payload, digest, directory;
    qint64 size = 0;
    bool enabled = true;
    QString description, attribution, resourceVersion, redistribution;
    QStringList dependencies;
};

class ModuleStore {
public:
    explicit ModuleStore(QString directory);
    static QStringList categories();
    QString error() const { return message; }
    bool install(const QString &manifest);
    bool importPersonalText(const QString &file, const QString &title);
    QString previewPack(const QString &path) const;
    bool installPack(const QString &path,const QStringList &selected={});
    QList<LocalModule> packResources(const QString &path,QString *title=nullptr) const;
    bool exportCollection(const QList<LocalModule> &modules,const QString &path,const QString &title,
                          const QString &description={},const QString &publisher={});
    bool exportPack(const LocalModule &module,const QString &path);
    QList<LocalModule> installed() const;
    QList<LocalModule> archived() const;
    bool archive(const LocalModule &module);
    bool restore(const LocalModule &module);
    QString previewUpdate(const QString &path,const QString &id) const;
    bool updateFromPack(const QString &path,const QString &id);
    QString previewRollback(const QString &id) const;
    bool rollback(const QString &id);
    qint64 retainedVersionsBytes() const;
    bool setEnabled(const LocalModule &module, bool enabled);
    QString readText(const LocalModule &module) const;

private:
    QString root, message;
    QStringList directories() const;
    QList<LocalModule> versions(const QString &id) const;
    LocalModule previous(const LocalModule &current) const;
    bool replacementDependencies(const LocalModule &replacement) const;
    bool requiredByActive(const QString &id) const;
    bool conflictingId(const QString &id) const;
    bool fail(const QString &reason);
    static bool inspect(const QString &manifest, LocalModule &module, QByteArray &bytes, QString &reason);
};
