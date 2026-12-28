#pragma once

#include "modulestore.h"
#include <QWidget>
#include <QUrl>
#include <QHash>
#include <functional>

class QListWidget;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QLabel;
class QGridLayout;

struct LibraryTextHit { QString id, title, category, publisher, edition, extract; };
struct LibraryTextResults {
    QList<LibraryTextHit> hits;
    QString message;
};

class LibraryWorkspace : public QWidget {
public:
    LibraryWorkspace(const QString &scripturePath, const QString &modulePath, QWidget *parent);
    void refresh();
    void setGraphicalSkin(bool enabled);
    void setScriptureEditions(const QString &path);
    LibraryTextResults findInstalledText(const QString &query) const;
    void searchInstalledText(const QString &query = {});
    bool importReviewedGlossary(const QString &path);
    bool openTextModule(const QString &id);
    QList<QPair<QString, QString>> recentResources() const;
    bool openRecentResource(const QString &key);
    std::function<void(const LocalModule &)> saveTextReference;
    std::function<void(const QString &)> openTextReference;
    bool importPack(const QString &path);
    void loadCatalog(const QString &catalog, const QHash<QString, QString> &paths);
    std::function<void()> queueResource;
    std::function<void()> manageScripture;
    std::function<void()> manageReviewedCollections;
    std::function<void(const QUrl &,const QString &,qint64)> queueCatalogResource;
    std::function<void(const QString &)> openResource;
    std::function<void(const QString &)> installedModule;
protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    QWidget *flagshipTitle = nullptr, *flagshipFooter = nullptr;
    QList<QWidget *> panelTitles;
    QList<QLayout *> panelLayouts;
    QLayout *libraryLayout = nullptr;
    QGridLayout *installedGrid = nullptr;
    QLabel *resourceName = nullptr;
    QLabel *resourcesHeading = nullptr;
    QLabel *localAvailability = nullptr;
    ModuleStore store;
    QList<LocalModule> scripture, research;
    QHash<QString, QString> routes;
    QList<LocalModule> listed, localInstalled, localArchived;
    void rebuild();
    void updateDensity();
    QListWidget *categories, *modules;
    QPlainTextEdit *details;
    QPushButton *toggle, *preview, *archiveButton;
    QLineEdit *search;
    QString visibility;
    void select();

};
