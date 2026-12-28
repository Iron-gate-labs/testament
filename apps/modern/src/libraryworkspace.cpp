#include "runtimepaths.h"
#ifdef TESTAMENT_SWORD
#include "swordworkspace.h"
#endif
#include <QCryptographicHash>
#include <QSignalBlocker>
#include <algorithm>
#include <QTabWidget>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUuid>
#include "communitydirectory.h"
#include "libraryworkspace.h"
#include "localdocument.h"
#include "cathedralskin.h"
#include <QPainter>
#include "catalogbrowser.h"
#include "reviewedresource.h"
#include "scriptureengine.h"
#include "datasetconnection.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <QFileDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QInputDialog>
#include <QVBoxLayout>
#include <QLabel>
#include <QComboBox>
#include <QSpinBox>
#include <QScrollBar>
#include <QSettings>
#include <QSet>
#include <QTemporaryDir>
#include <QSaveFile>
#include <QStorageInfo>
#include <QFileInfo>
#include <QGridLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTextBrowser>
#include <QHBoxLayout>
#include <QPointF>
#include <QDir>
#include <QUuid>
#ifdef TESTAMENT_PDF_WIDGETS
#include <QPdfDocument>
#include <QPdfView>
#include <QPdfPageNavigator>
#endif

LibraryWorkspace::LibraryWorkspace(const QString &scripturePath, const QString &modulePath, QWidget *parent)
    : QWidget(parent), store(modulePath) {
    setObjectName("libraryWorkspace");
    auto *outer=new QVBoxLayout(this);
    libraryLayout=outer;
    outer->setContentsMargins(0,0,0,0);
    flagshipTitle = new LibraryTitle;
    flagshipTitle->setFixedHeight(73);
    flagshipTitle->hide();
    outer->addWidget(flagshipTitle);
    auto *tabs=new LibraryTabs;
    tabs->setObjectName("libraryGraphicalTabs");
    outer->addWidget(tabs);
    auto *installedPage=new QWidget;
    tabs->addTab(installedPage,"Installed");
    auto *layout = new QGridLayout(installedPage);
    installedGrid = layout;
    layout->setContentsMargins(0, 0, 0, 0);
    categories = new QListWidget;
    modules = new QListWidget;
    details = new QPlainTextEdit;
    details->setReadOnly(true);
    details->setAccessibleName("Module information");
    categories->setAccessibleName("Resource categories");
    modules->setAccessibleName("Installed modules");
    categories->addItems(ModuleStore::categories());
    for (int i = 0; i < categories->count(); ++i) categories->item(i)->setToolTip(categories->item(i)->text());
    search=new QLineEdit;
    search->setObjectName("libraryInstalledSearch");
    search->setPlaceholderText("Search resources in this category");
    search->setMaxLength(160);
    layout->addWidget(search,3,0,1,3);
    archiveButton=new CathedralButton("Archive");
    layout->addWidget(archiveButton,3,3);
    connect(search,&QLineEdit::textChanged,this,[this] { rebuild(); });
    connect(archiveButton,&QPushButton::clicked,this,[this] {
        const auto row=modules->currentRow();
        if (row<0 || row>=listed.size() || listed.at(row).directory.isEmpty()) return;
        const auto module=listed.at(row);
        const bool retired=QFileInfo(module.directory).fileName()==".retired-"+module.id;
        if (!retired && QMessageBox::question(this,"Archive module",
                "Remove this module from active use? Its files and study references remain available for recovery.",
                QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes) return;
        if (!(retired ? store.restore(module) : store.archive(module)))
            QMessageBox::warning(this,"Module archive",store.error());
        refresh();
    });
    auto *install = new CathedralButton("Import local module");
    toggle = new CathedralButton("Disable");
    preview = new CathedralButton("Read text");
    const auto makePanel = [this](const QString &title, QWidget *content, bool paper) {
        auto *frame = new CathedralPanel(paper);
        auto *column = new QVBoxLayout(frame);
        column->setContentsMargins(0,0,0,0);
        auto *heading = new QLabel(title);
        heading->setObjectName(paper ? "libraryInkHeading" : "libraryLightHeading");
        heading->hide();
        column->addWidget(heading);
        column->addWidget(content, 1);
        panelTitles.append(heading);
        panelLayouts.append(column);
        return frame;
    };
    categories->setObjectName("libraryCategories");
    modules->setObjectName("libraryResources");
    details->setObjectName("libraryResourceDescription");
    categories->setItemDelegate(new LibraryRows(false, categories));
    modules->setItemDelegate(new LibraryRows(true, modules));
    auto *browsePanel = makePanel(tr("Categories"), categories, false);
    auto *resourcesPanel = makePanel(tr("Resources"), modules, true);
    resourcesHeading = resourcesPanel->findChild<QLabel *>();
    auto *descriptionPanel = makePanel(tr("Selected resource"), details, true);
    resourceName = new QLabel(descriptionPanel);
    resourceName->setObjectName("librarySelectedTitle");
    resourceName->setTextFormat(Qt::PlainText);
    resourceName->setWordWrap(true);
    resourceName->hide();
    static_cast<QVBoxLayout *>(descriptionPanel->layout())->insertWidget(1,resourceName);
    panelTitles.append(resourceName);
    browsePanel->setMinimumWidth(170);
    resourcesPanel->setMinimumWidth(190);
    descriptionPanel->setMinimumWidth(165);
    layout->addWidget(browsePanel, 0, 0);
    layout->addWidget(resourcesPanel, 0, 1);
    layout->addWidget(descriptionPanel, 0, 2, 1, 2);
    layout->setRowStretch(0, 1);
    flagshipFooter = new CathedralPanel;
    flagshipFooter->setProperty("cathedralFrameless",true);
    auto *footer = new QHBoxLayout(flagshipFooter);
    footer->setContentsMargins(12,6,12,6);
    localAvailability = new QLabel;
    localAvailability->setObjectName("libraryAvailability");
    footer->addWidget(localAvailability, 1);
    auto *downloads = new CathedralButton(tr("Open Downloads"));
    connect(downloads, &QPushButton::clicked, this, [this] { if (openResource) openResource("Downloads"); });
    footer->addWidget(downloads);
    outer->addWidget(flagshipFooter);
    flagshipFooter->hide();
    auto *installMenu=new QMenu(install);
    auto *localManifest=installMenu->addAction("Import local manifest…");
    installMenu->addAction("Import personal UTF-8 text…", this, [this] {
        const auto file = QFileDialog::getOpenFileName(this, "Select personal text", {}, "Text (*.txt)");
        if (file.isEmpty()) return;
        bool ok = false;
        const auto title = QInputDialog::getText(this, "Name personal text", "Library title",
            QLineEdit::Normal, QFileInfo(file).completeBaseName(), &ok).trimmed();
        if (!ok || title.isEmpty()) return;
        if (!store.importPersonalText(file, title)) {
            QMessageBox::warning(this, "Personal text import", store.error());
            return;
        }
        refresh();
    });
    installMenu->addAction("Import personal document…", this, [this, modulePath] {
        const auto file = QFileDialog::getOpenFileName(this, "Select personal document", {},
            "Documents (*.txt *.md *.markdown *.html *.htm *.xhtml *.epub *.pdf)");
        if (file.isEmpty()) return;
        const auto document = readLocalDocument(file);
        if (!document.ok()) {
            QMessageBox::warning(this, "Personal document import", document.error);
            return;
        }
        bool ok = false;
        const auto title = QInputDialog::getText(this, "Name personal document", "Library title",
            QLineEdit::Normal, document.title, &ok).trimmed();
        if (!ok || title.isEmpty()) return;
        QTemporaryDir temporary;
        const auto readingCopy = temporary.filePath("personal.txt");
        QFile output(readingCopy);
        const auto bytes = document.text.toUtf8();
        if (!temporary.isValid() || !output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size()) {
            QMessageBox::warning(this, "Personal document import", "Could not stage the reading copy.");
            return;
        }
        output.close();
        if (!store.importPersonalText(readingCopy, title)) {
            QMessageBox::warning(this, "Personal document import", store.error());
            return;
        }
        refresh();
        const auto originals = QDir(modulePath).filePath("personal-originals");
        QDir().mkpath(originals);
        const auto kept = QDir(originals).filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + "." + QFileInfo(file).suffix().toLower());
        if (QFile::copy(file, kept))
            QSettings().setValue("library/formatted/" + title, kept);
        QMessageBox::information(this, "Personal document import",
            document.format + " was converted to a local UTF-8 reading copy. Scripts and remote content were not kept. "
            "The original file was kept for formatted reading when the copy succeeded.");
    });
    installMenu->addAction("Read formatted document…", this, [this, modulePath] {
        const auto originals = QDir(modulePath).filePath("personal-originals");
        const auto files = QDir(originals).entryList({"*.txt","*.md","*.markdown","*.html","*.htm","*.xhtml","*.epub","*.pdf"}, QDir::Files);
        if (files.isEmpty()) {
            QMessageBox::information(this, "Formatted reading", "Import a personal document first. Text copies stay available in the Library.");
            return;
        }
        bool ok = false;
        const auto chosen = QInputDialog::getItem(this, "Formatted reading", "Original document", files, 0, false, &ok);
        if (!ok || chosen.isEmpty()) return;
        const auto path = QDir(originals).filePath(chosen);
        QDialog dialog(this);
        dialog.setWindowTitle("Formatted reading");
        dialog.resize(760, 560);
        auto *layout = new QVBoxLayout(&dialog);
        auto *mode = new QLabel;
        mode->setTextFormat(Qt::PlainText);
        layout->addWidget(mode);
        if (chosen.endsWith(".pdf", Qt::CaseInsensitive)) {
#ifdef TESTAMENT_PDF_WIDGETS
            auto *pdf = new QPdfDocument(&dialog);
            if (pdf->load(path) != QPdfDocument::Error::None) {
                QMessageBox::warning(this, "Formatted reading", "The PDF could not be opened for page rendering.");
                return;
            }
            auto *view = new QPdfView(&dialog);
            view->setDocument(pdf);
            view->setPageMode(QPdfView::PageMode::SinglePage);
            auto *nav = new QHBoxLayout;
            auto *previous = new QPushButton("Previous page");
            auto *next = new QPushButton("Next page");
            auto *page = new QLabel;
            page->setTextFormat(Qt::PlainText);
            nav->addWidget(previous);
            nav->addWidget(page, 1);
            nav->addWidget(next);
            layout->addLayout(nav);
            layout->addWidget(view, 1);
            const auto showPage = [=] {
                page->setText(QString("PDF page %1 of %2").arg(view->pageNavigator()->currentPage() + 1).arg(pdf->pageCount()));
            };
            connect(previous, &QPushButton::clicked, &dialog, [=] {
                view->pageNavigator()->jump(qMax(0, view->pageNavigator()->currentPage() - 1), QPointF());
                showPage();
            });
            connect(next, &QPushButton::clicked, &dialog, [=] {
                view->pageNavigator()->jump(qMin(pdf->pageCount() - 1, view->pageNavigator()->currentPage() + 1), QPointF());
                showPage();
            });
            mode->setText("Formatted PDF page view. The Library text copy remains a separate extracted reading copy.");
            showPage();
#else
            QMessageBox::information(this, "Formatted reading", "This build can show the extracted PDF text, not rendered pages.");
            return;
#endif
        } else {
            const auto formatted = readFormattedDocument(path);
            if (!formatted.ok()) {
                QMessageBox::warning(this, "Formatted reading", formatted.error);
                return;
            }
            auto *chapters = new QComboBox;
            auto *reader = new QTextBrowser;
            reader->setOpenExternalLinks(false);
            reader->setOpenLinks(false);
            if (formatted.chapters.isEmpty()) {
                chapters->hide();
                reader->setHtml(formatted.html);
            } else {
                for (const auto &chapter : formatted.chapters) chapters->addItem(chapter.title);
                reader->setHtml(formatted.chapters.first().html);
                connect(chapters, &QComboBox::currentIndexChanged, reader, [reader, formatted](int index) {
                    if (index >= 0 && index < formatted.chapters.size()) reader->setHtml(formatted.chapters.at(index).html);
                });
            }
            mode->setText(formatted.format + " formatted view. Scripts and remote resources are not loaded. The text reading copy stays separate.");
            layout->addWidget(chapters);
            layout->addWidget(reader, 1);
        }
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        layout->addWidget(buttons);
        dialog.exec();
    });
    auto *localPack=installMenu->addAction("Import local text pack or collection…");
    auto *directory=installMenu->addAction("Christian directory…");
    connect(directory,&QAction::triggered,this,[this]{showCommunityDirectory(this);});
    auto versions=[this] {
        QHash<QString,QString> result;
        for (const auto &item:store.installed()) result.insert(item.id,item.resourceVersion.isEmpty()?item.edition:item.resourceVersion);
        for (const auto &item:scripture)
            if (item.id=="spaRV1909") result.insert("sparv1909","20261030");
        return result;
    };
    auto queue=[this](const QUrl &url,const QString &digest,qint64 bytes) {
        if (queueCatalogResource) queueCatalogResource(url,digest,bytes);
    };
    const auto catalog=runtimeResourceRoot()+"/resources/catalog/discover/living.json";
    tabs->addTab(createResourceCatalog(tabs,catalog,versions,queue),"Discover");
    auto *collections=new QWidget;
    auto *collectionLayout=new QVBoxLayout(collections);
    tabs->addTab(collections,"Collections");
    tabs->addTab(createResourceCatalog(tabs,catalog,versions,queue,true),"Updates");
#ifdef TESTAMENT_SWORD
    tabs->addTab(createSwordWorkspace(tabs), "SWORD (experimental)");
#endif
    auto *recent = installMenu->addMenu(tr("Recently opened"));
    connect(recent, &QMenu::aboutToShow, this, [this, recent] {
        recent->clear();
        for (const auto &resource : recentResources()) {
            recent->addAction(resource.second, this, [this, key = resource.first] { openRecentResource(key); });
        }
        if (recent->isEmpty()) recent->addAction(tr("No recently opened resources"))->setEnabled(false);
    });
    auto *searchText=installMenu->addAction("Search installed text…");
    connect(searchText,&QAction::triggered,this,[this] { searchInstalledText(); });
    auto *manage=installMenu->addAction("Manage Reina Valera 1909…");
    connect(manage,&QAction::triggered,this,[this] { if (manageScripture) manageScripture(); });
    auto *download=installMenu->addAction("Queue a resource URL…");
    connect(download,&QAction::triggered,this,[this] { if (queueResource) queueResource(); });
    auto *exportCollection=installMenu->addAction("Export resource collection…");
    connect(exportCollection,&QAction::triggered,this,[this] {
        const auto candidates=store.installed();
        QDialog dialog(this);
        dialog.setWindowTitle("Export active text resources");
        auto *layout=new QVBoxLayout(&dialog);
        auto *items=new QListWidget;
        QList<LocalModule> eligible;
        for (const auto &module:candidates) {
            if (!module.enabled || (module.license.compare("Public domain",Qt::CaseInsensitive)!=0 &&
                module.license.compare("CC0",Qt::CaseInsensitive)!=0) ||
                (!module.redistribution.isEmpty() && module.redistribution!="allowed")) continue;
            auto *row=new QListWidgetItem(module.name+" • "+module.license,items);
            row->setCheckState(Qt::Unchecked);
            eligible.append(module);
        }
        if (eligible.isEmpty()) {
            QMessageBox::information(this,"Resource collection","No active local resources are eligible for export.");
            return;
        }
        auto *title=new QLineEdit;
        title->setPlaceholderText("Collection title");
        title->setMaxLength(160);
        layout->addWidget(title);
        auto *publisher=new QLineEdit;
        publisher->setPlaceholderText("Publisher (optional)");
        publisher->setMaxLength(160);
        layout->addWidget(publisher);
        auto *description=new QLineEdit;
        description->setPlaceholderText("Description (optional)");
        description->setMaxLength(500);
        layout->addWidget(description);
        layout->addWidget(items);
        auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
        layout->addWidget(buttons);
        connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        dialog.resize(545,390);
        if (dialog.exec()!=QDialog::Accepted) return;
        QList<LocalModule> selected;
        for (int i=0;i<items->count();++i) if (items->item(i)->checkState()==Qt::Checked) selected.append(eligible.at(i));
        if (selected.isEmpty() || title->text().trimmed().isEmpty()) return;
        if (QMessageBox::question(this,"Redistribution approval",
            "Confirm you have redistribution rights for every selected resource, including any territorial restrictions.",
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes) return;
        auto file=QFileDialog::getSaveFileName(this,"Export resource collection","collection.tpack","Testament packs (*.tpack)");
        if (file.isEmpty()) return;
        if (!file.endsWith(".tpack",Qt::CaseInsensitive)) file+=".tpack";
        if (!store.exportCollection(selected,file,title->text(),description->text(),publisher->text()))
            QMessageBox::warning(this,"Resource collection",store.error());
    });
    for (auto *action : {localPack,exportCollection}) {
        auto *button=new QPushButton(action->text());
        connect(button,&QPushButton::clicked,action,&QAction::trigger);
        collectionLayout->addWidget(button,0,Qt::AlignLeft);
    }
    collectionLayout->addStretch(1);
    installMenu->addAction("Reviewed collections…", this, [this] {
        if (manageReviewedCollections) manageReviewedCollections();
    });
    auto *views=installMenu->addMenu("Show resources");
    for (const auto &mode:QStringList{"All","Installed","Favorites","Archived"}) {
        auto *action=views->addAction(mode);
        connect(action,&QAction::triggered,this,[this,mode] { visibility=mode; rebuild(); });
    }
    auto *storage=installMenu->addAction("Library storage…");
    connect(storage,&QAction::triggered,this,[this,modulePath] {
        qint64 active=0, archived=0;
        for (const auto &module:store.installed()) active+=module.size;
        for (const auto &module:store.archived()) archived+=module.size;
        const auto config=QFileInfo(QSettings().fileName()).absolutePath();
        const auto bytes=QFileInfo(config+"/testament-catalog-cache.json").size();
        const auto free=QStorageInfo(QFileInfo(modulePath).absolutePath()).bytesAvailable();
        QMessageBox::information(this,"Library storage",
            QString("Validated installed text: %1 bytes\nArchived text: %2 bytes\n"
                    "User catalog cache: %3 bytes\nAvailable filesystem space: %4 MiB\nRetained previous text: %5 bytes\n"
                    "Built-in snapshots are shared. Downloads reports staging usage separately.")
                .arg(active).arg(archived).arg(bytes).arg(free/(1024*1024)).arg(store.retainedVersionsBytes()));
    });
    install->setMenu(installMenu);
    connect(localPack,&QAction::triggered,this,[this] {
        const auto file=QFileDialog::getOpenFileName(this,"Select text pack",{},"Testament text packs (*.tpack)");
        if (!file.isEmpty()) importPack(file);
    });
    modules->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(modules,&QListWidget::customContextMenuRequested,this,[this](const QPoint &point) {
        const int row=modules->currentRow();
        if (row<0 || row>=listed.size()) return;
        const auto module=listed.at(row);
        auto favorites=QSettings().value("library/favorites").toStringList();
        QMenu menu(this);
        const auto rollbackPreview=module.directory.isEmpty()?QString{}:store.previewRollback(module.id);
        auto *rollback=menu.addAction("Review rollback…");
        rollback->setEnabled(!rollbackPreview.isEmpty());
        auto *favorite=menu.addAction(favorites.contains(module.id)?"Remove favorite":"Favorite resource");
        auto *exportAction=menu.addAction("Export Testament text pack…");
        exportAction->setEnabled(!module.directory.isEmpty() && module.enabled &&
                                 QFileInfo(module.directory).fileName()!=".retired-"+module.id);
        const auto action=menu.exec(modules->viewport()->mapToGlobal(point));
        if (action==rollback) {
            QMessageBox confirm(QMessageBox::Question,"Restore previous resource version",
                rollbackPreview+"\n\nRestore the retained version?",QMessageBox::Yes|QMessageBox::No,this);
            confirm.setTextFormat(Qt::PlainText);
            confirm.setDefaultButton(QMessageBox::No);
            if (confirm.exec()==QMessageBox::Yes && !store.rollback(module.id))
                QMessageBox::warning(this,"Resource rollback",store.error());
            refresh();
            return;
        }
        if (action==favorite) {
            if (!favorites.removeAll(module.id)) favorites.prepend(module.id);
            QSettings().setValue("library/favorites",favorites.mid(0,2048));
            refresh();
            return;
        }
        if (action!=exportAction) return;
        if (QMessageBox::question(this,"Redistribution approval",
              "Confirm you have the right to redistribute this resource.",
              QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes) return;
        auto file=QFileDialog::getSaveFileName(this,"Export text pack",module.id+".tpack","Testament text packs (*.tpack)");
        if (file.isEmpty()) return;
        if (!file.endsWith(".tpack",Qt::CaseInsensitive)) file+=".tpack";
        if (!store.exportPack(module,file)) QMessageBox::warning(this,"Text pack export",store.error());
    });
    layout->addWidget(install, 1, 0, 1, 2);
    layout->addWidget(toggle, 1, 2);
    layout->addWidget(preview, 1, 3);
    auto *dictionary = new CathedralButton("Bible Dictionary");
    auto *commentary = new CathedralButton("Matthew Henry");
    layout->addWidget(dictionary, 2, 0, 1, 2);
    layout->addWidget(commentary, 2, 2, 1, 2);

    connect(dictionary, &QPushButton::clicked, this, [this] { if (openResource) openResource("Dictionary"); });
    connect(commentary, &QPushButton::clicked, this, [this] { if (openResource) openResource("Commentary"); });
    layout->setColumnStretch(2, 1);
    layout->setColumnStretch(3, 1);
    connect(categories, &QListWidget::currentRowChanged, this, [this] {
        if (const auto *item = categories->currentItem())
            QSettings().setValue("library/lastCategory", item->text());
        rebuild();
    });
    connect(modules, &QListWidget::currentRowChanged, this, [this] { select(); });
    connect(localManifest, &QAction::triggered, this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, "Import a local module", {}, "Module manifest (manifest.json)");
        if (path.isEmpty()) return;
        if (!store.install(path)) QMessageBox::warning(this, "Module import", store.error());
        else {
            refresh();
            if (installedModule) installedModule(path);
            QMessageBox::information(this, "Module import", "Module registered in the Library.");
        }
    });
    connect(toggle, &QPushButton::clicked, this, [this] {
        const int row = modules->currentRow();
        if (row < 0 || row >= listed.size()) return;
        const auto module = listed.at(row);
        if (!store.setEnabled(module, !module.enabled))
            QMessageBox::warning(this, "Module status", store.error());
        refresh();
    });
    connect(preview, &QPushButton::clicked, this, [this] {
        const int row = modules->currentRow();
        if (row < 0 || row >= listed.size()) return;
        const auto &module = listed.at(row);
        if (routes.contains(module.id) && module.directory.isEmpty()) {
            openRecentResource("native:" + module.id);
        } else openTextModule(module.id);
    });
    const auto savedCategory = QSettings().value("library/lastCategory").toString();
    const auto savedItem = categories->findItems(savedCategory, Qt::MatchExactly);
    categories->setCurrentRow(savedItem.isEmpty() ? 0 : categories->row(savedItem.first()));
    const auto savedSection = QSettings().value("library/lastTab").toString();
    for (int index = 0; index < tabs->count(); ++index)
        if (tabs->tabText(index) == savedSection) { tabs->setCurrentIndex(index); break; }
    connect(tabs, &QTabWidget::currentChanged, this, [tabs](int index) {
        if (index >= 0) QSettings().setValue("library/lastTab", tabs->tabText(index));
    });
    setScriptureEditions(scripturePath);
}

void LibraryWorkspace::setGraphicalSkin(bool enabled) {
    if (property("cathedralGraphics").toBool() == enabled) return;
    setProperty("cathedralGraphics", enabled);
    flagshipTitle->setVisible(enabled);
    flagshipFooter->setVisible(enabled);
    libraryLayout->setContentsMargins(enabled ? 7 : 0, enabled ? 5 : 0, enabled ? 7 : 0, enabled ? 5 : 0);
    for (auto *title : panelTitles) title->setVisible(enabled);
    installedGrid->setColumnStretch(0, enabled ? 2 : 0);
    installedGrid->setColumnStretch(1, enabled ? 5 : 0);
    installedGrid->setColumnStretch(2, enabled ? 3 : 1);
    installedGrid->setColumnStretch(3, enabled ? 0 : 1);
    installedGrid->setHorizontalSpacing(enabled ? 7 : -1);

    for (auto *panel : panelLayouts) {
        const int margin = enabled ? 11 : 0;
        panel->setContentsMargins(margin,margin,margin,margin);
    }
    setStyleSheet(enabled ? QStringLiteral(R"(
        QTabWidget#libraryGraphicalTabs::pane { border: none; background: transparent; }
        QLabel#libraryInkHeading, QLabel#libraryLightHeading { font: bold 16px "DejaVu Serif"; padding: 2px 3px; }
        QLabel#libraryInkHeading { color: #522b1b; }
        QLabel#librarySelectedTitle { color: #522819; font: bold 19px "DejaVu Serif"; padding: 4px 3px; }
        QLabel#libraryLightHeading, QLabel#libraryAvailability { color: #ffe4b0; }
        QListWidget#libraryCategories, QListWidget#libraryResources, QPlainTextEdit#libraryResourceDescription {
            background: transparent; border: none; font: 14px "DejaVu Serif";
        }
        QPlainTextEdit#libraryResourceDescription { color: #342014; }
    )") : QString{});
    setAttribute(Qt::WA_StyledBackground, false);
    for (auto *list : {categories, modules}) {
        list->viewport()->setAutoFillBackground(!enabled);
        list->setUniformItemSizes(enabled);
        list->setHorizontalScrollBarPolicy(enabled ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);
        list->doItemsLayout();
    }
    details->viewport()->setAutoFillBackground(!enabled);
    if (!enabled) {
        libraryLayout->setSpacing(-1);
        installedGrid->setVerticalSpacing(-1);
    }
    updateDensity();
    update();
}

void LibraryWorkspace::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    updateDensity();
}

void LibraryWorkspace::updateDensity() {
    if (!flagshipTitle || !installedGrid || !property("cathedralGraphics").toBool()) return;
    const bool compact = height() < 475 || window()->height() < 700;
    flagshipTitle->setFixedHeight(compact ? 51 : 73);
    // The selected resource name is also the first line of the details reader.
    resourceName->setVisible(!compact);
    libraryLayout->setSpacing(compact ? 3 : 6);
    installedGrid->setVerticalSpacing(compact ? 3 : 6);
    for (auto *panel : panelLayouts) {
        const int vertical = compact ? CathedralSkin::ornamentDepth + 1 : 11;
        panel->setContentsMargins(11,vertical,11,vertical);
    }
}

void LibraryWorkspace::paintEvent(QPaintEvent *event) {
    if (!CathedralSkin::active(this)) { QWidget::paintEvent(event); return; }
    QPainter painter(this);
    CathedralSkin::surface(painter,rect(),false);
}

void LibraryWorkspace::setScriptureEditions(const QString &scripturePath)
{
    scripture.clear();
    ScriptureEngine engine;
    if (engine.open(scripturePath)) {
        for (const auto &translation : engine.translationInfo()) {
            LocalModule item{translation.id, translation.id=="sblgnt" || translation.id=="oshb" ? "Original-language texts" : "Bible translations", translation.name, translation.edition,
                             translation.id == "sblgnt" ? "Greek" : translation.id == "oshb" ? "Hebrew and Aramaic" :
                             translation.id == "fraLSG" ? "French" : translation.id == "spaRV1909" ? "Spanish" : "English",
                             translation.id == "sblgnt" ? "Society of Biblical Literature and Logos Bible Software" : translation.id == "oshb" ? "Open Scriptures Hebrew Bible Project" : "eBible.org",
                             translation.source, translation.license};
            item.size = QFileInfo(scripturePath).size();
            scripture.append(item);
        }
    }
    refresh();
}

void LibraryWorkspace::refresh() {
    localInstalled=store.installed();
    localArchived=store.archived();
    const auto nativeAvailable = std::count_if(research.cbegin(),research.cend(),[](const LocalModule &resource) {
        return resource.enabled;
    });
    localAvailability->setText(tr("Native resources: %1 · Installed packs: %2 · Archived: %3")
                              .arg(scripture.size() + nativeAvailable).arg(localInstalled.size()).arg(localArchived.size()));
    rebuild();
}

void LibraryWorkspace::rebuild() {
    const auto *category = categories->currentItem();
    const QSignalBlocker rebuilding(modules);
    const int oldRow = modules->currentRow();
    const auto previous = oldRow >= 0 && oldRow < listed.size() ? listed.at(oldRow) : LocalModule{};
    modules->clear();
    listed.clear();
    if (category) {
        for (const auto &item : scripture)
            if (item.category == category->text()) listed.append(item);
        for (const auto &item : research)
            if (item.category == category->text()) listed.append(item);
        for (const auto &module : localInstalled)
            if (module.category == category->text()) listed.append(module);
        for (const auto &item : localArchived)
            if (item.category==category->text()) listed.append(item);
        const auto query=search->text().trimmed();
        const auto favorites=QSettings().value("library/favorites").toStringList();
        for (int i=listed.size();i-->0;) {
            const auto &item=listed.at(i);
            const bool archived=QFileInfo(item.directory).fileName()==".retired-"+item.id;
            if ((visibility=="Favorites" && !favorites.contains(item.id)) ||
                (visibility=="Archived" && !archived) || (visibility=="Installed" && archived) ||
                !(item.name+" "+item.publisher+" "+item.language+" "+item.license+" "+item.source)
                    .contains(query,Qt::CaseInsensitive)) listed.removeAt(i);
        }
        for (const auto &item : listed) {
            QString state;
            if (!item.directory.isEmpty()) {
                if (QFileInfo(item.directory).fileName()==".retired-"+item.id) state=" • Archived";
                else state=item.enabled ? " • Installed" : " • Installed, disabled";
            } else if (routes.contains(item.id) && !item.enabled) state=" • Unavailable locally";
            modules->addItem((favorites.contains(item.id) ? "★ " : "")+item.name+state);
            modules->item(modules->count()-1)->setToolTip(modules->item(modules->count()-1)->text());
        }
    }
    resourcesHeading->setText(tr("Resources (%1)").arg(listed.size()));
    const auto sameResource = std::find_if(listed.cbegin(),listed.cend(),[&](const LocalModule &module) {
        return module.id == previous.id && module.category == previous.category && module.directory == previous.directory;
    });
    if (!listed.isEmpty()) modules->setCurrentRow(sameResource == listed.cend() ? 0 : int(sameResource - listed.cbegin()));
    select();
}

void LibraryWorkspace::select() {
    const int row = modules->currentRow();
    const bool hasModule = row >= 0 && row < listed.size();
    const bool local = hasModule && !listed.at(row).directory.isEmpty();
    const bool retired=local && QFileInfo(listed.at(row).directory).fileName()==".retired-"+listed.at(row).id;
    archiveButton->setEnabled(local);
    archiveButton->setText(retired ? "Restore" : "Archive");
    toggle->setEnabled(local && !retired);
    const bool dataset = hasModule && !local && routes.contains(listed.at(row).id);
    preview->setText(dataset ? "Open workspace" : "Read text");
    preview->setEnabled((local || dataset) && !retired && listed.at(row).enabled);
    if (!hasModule) {
        resourceName->clear();
        details->setPlainText("No installed modules in this category.");
        return;
    }
    const auto &module = listed.at(row);
    resourceName->setText(module.name);
    toggle->setText(module.enabled ? "Disable" : "Enable");
    QStringList fields{module.name};
    if (!module.edition.isEmpty()) fields << module.edition;
    if (!module.description.isEmpty()) fields << module.description;
    fields << QString{};
    const auto add = [&fields](const QString &label,const QString &value) {
        if (!value.isEmpty()) fields << label + QStringLiteral(" • ") + value;
    };
    add(tr("Language"),module.language);
    add(tr("Publisher"),module.publisher);
    add(tr("Attribution"),module.attribution);
    add(tr("Version"),module.resourceVersion);
    add(tr("Source"),module.source);
    add(tr("License"),module.license);
    add(tr("Dependencies"),module.dependencies.join(", "));
    if (module.size > 0)
        add(tr("Installed size"),QString::number(module.size) + (local || dataset ? tr(" bytes") : tr(" bytes (shared Scripture snapshot)")));
    add(tr("Status"),retired ? tr("Archived locally") : dataset && !module.enabled ? tr("Local snapshot unavailable") :
                    module.enabled ? tr("Installed and enabled") : tr("Installed and disabled"));
    add(tr("Verification"),local ? tr("Payload SHA-256 matches manifest. Publisher identity unverified.")
        : dataset ? (module.enabled ? tr("Local dataset schema identified. See source register for qualification.")
                                    : tr("Catalog provenance recorded."))
                  : tr("Qualified local import. Publisher signature unverified."));
    details->setPlainText(fields.join('\n'));
}

void LibraryWorkspace::loadCatalog(const QString &catalog, const QHash<QString, QString> &paths) {
    QFile file(catalog);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 32768) return;
    const auto document = QJsonDocument::fromJson(file.read(32769)).object();
    if (document.value("version").toInt() != 1) return;
    const auto resources = document.value("resources").toArray();
    for (const auto &value : resources) {
        const auto item = value.toObject();
        auto text = [&](const char *field) { return item.value(field).toString(); };
        LocalModule module{text("id"), text("category"), text("name"), text("edition"), text("language"),
                           text("publisher"), text("source"), text("license")};
        if (!paths.contains(module.id) || !ModuleStore::categories().contains(module.category) ||
            module.name.isEmpty() || module.license.isEmpty()) continue;
        const auto path = paths.value(module.id);
        const auto digest=text("sha256");
        if (!digest.isEmpty()) {
            QFile source(path);
            module.enabled=source.open(QIODevice::ReadOnly) && source.size()<=65536 &&
                QCryptographicHash::hash(source.read(65537),QCryptographicHash::Sha256).toHex()==digest.toLatin1();
            module.digest=digest;
            module.description=text("description");
        } else {
            DatasetConnection dataset(path,item.value("applicationId").toInt());
            module.enabled=dataset.valid;
        }
        module.size = module.enabled ? QFileInfo(path).size() : 0;
        research.append(module);
        routes.insert(module.id, text("workspace"));
    }
}

bool LibraryWorkspace::importPack(const QString &original) {
    // Pin the exact reviewed bytes across the modal selection and confirmation.
    QTemporaryDir temporary;
    QFile input(original);
    constexpr qint64 limit=12*1024*1024;
    const QFileInfo info(original);
    if (!temporary.isValid() || !info.isFile() || info.isSymLink() ||
        (info.permissions()&(QFileDevice::ExeOwner|QFileDevice::ExeGroup|QFileDevice::ExeOther)) ||
        !input.open(QIODevice::ReadOnly) || input.size()>limit) {
        QMessageBox::warning(this,"Resource pack","Select a regular pack of at most 12 MiB.");
        return false;
    }
    const auto path=temporary.filePath("reviewed.tpack");
    QSaveFile pinned(path);
    const auto bytes=input.read(limit+1);
    if (bytes.isEmpty() || bytes.size()>limit || !pinned.open(QIODevice::WriteOnly) ||
        pinned.write(bytes)!=bytes.size() || !pinned.commit()) return false;
    QString title;
    const auto resources=store.packResources(path,&title);
    if (!resources.isEmpty()) {
        QDialog dialog(this);
        dialog.setWindowTitle("Inspect Testament resource collection");
        auto *layout=new QVBoxLayout(&dialog);
        auto *label=new QLabel(title+"\nPack-supplied licensing claims. Select resources to install.");
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        layout->addWidget(label);
        auto *budget=new QLabel;
        budget->setObjectName("collectionSizeSummary");
        budget->setTextFormat(Qt::PlainText);
        budget->setWordWrap(true);
        layout->addWidget(budget);
        auto *rows=new QListWidget;
        auto *metadata=new QPlainTextEdit;
        metadata->setReadOnly(true);
        for (const auto &module:resources) {
            auto *row=new QListWidgetItem(module.name+" • "+module.edition,rows);
            row->setCheckState(Qt::Unchecked);
            if (!module.enabled) row->setFlags(row->flags() & ~Qt::ItemIsUserCheckable);
        }
        layout->addWidget(rows);
        layout->addWidget(metadata);
        connect(rows,&QListWidget::currentRowChanged,&dialog,[&](int row) {
            if (row<0) return;
            const auto &item=resources.at(row);
            metadata->setPlainText(QString("%1\n%2 bytes • %3\nPublisher: %4\nLicense: %5\nAttribution: %6\n"
                "Source: %7\nDependencies: %8\n%9\nPayload SHA-256: %10")
                .arg(item.category).arg(item.size)
                .arg(item.resourceVersion,item.publisher,item.license,item.attribution,item.source,item.dependencies.join(", "),
                     item.enabled?"ID available":"Conflicts with an installed or archived resource")
                .arg(item.digest));
        });
        rows->setCurrentRow(0);
        auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
        auto *replacement=buttons->addButton("Review replacement…",QDialogButtonBox::ActionRole);
        const auto canReplace=[&] {
            const int row=rows->currentRow();
            replacement->setEnabled(row>=0 && !store.previewUpdate(path,resources.at(row).id).isEmpty());
        };
        connect(rows,&QListWidget::currentRowChanged,&dialog,canReplace);
        canReplace();
        bool replaced=false;
        connect(replacement,&QPushButton::clicked,&dialog,[&] {
            const int row=rows->currentRow();
            if (row<0) return;
            const auto id=resources.at(row).id;
            const auto details=store.previewUpdate(path,id);
            if (details.isEmpty()) return;
            QMessageBox confirm(QMessageBox::Question,"Approve resource replacement",
                details+"\n\nReplace the installed resource and retain its previous version?",
                QMessageBox::Yes|QMessageBox::No,&dialog);
            confirm.setTextFormat(Qt::PlainText);
            confirm.setDefaultButton(QMessageBox::No);
            if (confirm.exec()!=QMessageBox::Yes) return;
            if (!store.updateFromPack(path,id)) { QMessageBox::warning(&dialog,"Replacement",store.error()); return; }
            replaced=true;
            dialog.accept();
        });
        auto *install=buttons->button(QDialogButtonBox::Ok);
        install->setText("Install selected");
        const auto formatSize=[&dialog](qint64 size) {return dialog.locale().formattedDataSize(size);};
        const auto updateSelection=[&]{
            int count=0;
            qint64 payloadBytes=0;
            for (int index=0;index<rows->count();++index) {
                if (rows->item(index)->checkState()!=Qt::Checked) continue;
                ++count;
                payloadBytes+=resources.at(index).size;
            }
            budget->setText(QString("Pack file: %1  •  Selected resources: %2\nSelected payload: %3 (plus metadata)")
                            .arg(formatSize(bytes.size())).arg(count).arg(formatSize(payloadBytes)));
            install->setEnabled(count>0);
        };
        auto *includeDependencies=buttons->addButton(tr("Select required modules"),QDialogButtonBox::ActionRole);
        connect(includeDependencies,&QPushButton::clicked,&dialog,[&] {
            QSet<QString> active, selected;
            QStringList pending, unavailable;
            QHash<QString,int> byId;
            for (const auto &module : store.installed()) if (module.enabled) active.insert(module.id);
            for (int index=0; index<resources.size(); ++index) {
                const auto &module=resources.at(index);
                if (module.enabled) byId.insert(module.id,index);
                if (rows->item(index)->checkState() != Qt::Checked) continue;
                selected.insert(module.id);
                pending.append(module.dependencies);
            }
            for (qsizetype i=0; i<pending.size(); ++i) {
                const auto id=pending.at(i);
                if (active.contains(id) || selected.contains(id) || unavailable.contains(id)) continue;
                const int index=byId.value(id,-1);
                if (index < 0) { unavailable.append(id); continue; }
                selected.insert(id);
                rows->item(index)->setCheckState(Qt::Checked);
                pending.append(resources.at(index).dependencies);
            }
            if (!unavailable.isEmpty()) QMessageBox::information(&dialog,tr("Required modules"),
                tr("Enable or install these dependencies before continuing: %1").arg(unavailable.join(", ")));
        });
        connect(rows,&QListWidget::itemChanged,&dialog,updateSelection);
        updateSelection();
        layout->addWidget(buttons);
        connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        dialog.resize(570,430);
        if (dialog.exec()!=QDialog::Accepted) return false;
        if (replaced) {
            refresh();
            if (installedModule) installedModule(original);
            return true;
        }
        QStringList selected;
        for (int i=0;i<rows->count();++i) if (rows->item(i)->checkState()==Qt::Checked) selected.append(resources.at(i).id);
        if (selected.isEmpty()) return false;
        if (!store.installPack(path,selected)) { QMessageBox::warning(this,"Resource collection",store.error()); return false; }
        refresh();
        if (installedModule) installedModule(original);
        return true;
    }
    const auto preview=store.previewPack(path);
    if (preview.isEmpty()) {
        QMessageBox::warning(this,"Text pack","Unrecognized or invalid Testament text pack.");
        return false;
    }
    QMessageBox approval(QMessageBox::Question,"Install staged text pack",
                         preview+"\n\nMetadata is supplied by the pack. Install this text module?",
                         QMessageBox::Yes|QMessageBox::No,this);
    approval.setTextFormat(Qt::PlainText);
    approval.setDefaultButton(QMessageBox::No);
    if (approval.exec()!=QMessageBox::Yes) return false;
    if (!store.installPack(path)) {
        QMessageBox::warning(this,"Text pack",store.error());
        return false;
    }
    refresh();
    if (installedModule) installedModule(original);
    return true;
}

bool LibraryWorkspace::importReviewedGlossary(const QString &path) {
    QMessageBox box(QMessageBox::Question,"Install reviewed glossary",
        "World English Bible Glossary\nProtestant Edition • eBible.org • 2026-11-24 snapshot\n"
        "Public domain. Source wording is preserved in a plain-text reading copy. Publisher HTML is not rendered.\n\n"
        "Install this reference in Library?",QMessageBox::Yes|QMessageBox::No,this);
    box.setTextFormat(Qt::PlainText);
    box.setDefaultButton(QMessageBox::No);
    if (box.exec()!=QMessageBox::Yes) return false;
    QString error;
    if (!installReviewedGlossary(store,path,error)) {
        QMessageBox::warning(this,"Reviewed glossary",error);
        return false;
    }
    refresh();
    if (installedModule) installedModule("World English Bible Glossary");
    return true;
}

LibraryTextResults LibraryWorkspace::findInstalledText(const QString &text) const
{
    auto term=text.trimmed();
    if (term.isEmpty() || term.size()>160) return {{}, "Enter a Library query of up to 160 characters."};
    term.replace(u'"',QStringLiteral("\"\""));
    QList<LibraryTextHit> hits;
    QTemporaryDir scratch;
    const auto connection = QUuid::createUuid().toString();
    bool available = false;
    bool limited = false;
    if (scratch.isValid()) {
        auto db = QSqlDatabase::addDatabase("QSQLITE",connection);
        db.setDatabaseName(scratch.filePath("text-search.sqlite"));
        if (db.open()) {
            QSqlQuery query(db);
            available = query.exec("CREATE VIRTUAL TABLE content USING fts5(id UNINDEXED,title UNINDEXED,category UNINDEXED,publisher UNINDEXED,edition UNINDEXED,body)");
            if (available && db.transaction() &&
                query.prepare("INSERT INTO content VALUES(?,?,?,?,?,?)")) {
                qint64 remaining = 16*1024*1024;
                for (const auto &item : store.installed()) {
                    if (!item.enabled) continue;
                    if (item.size > remaining) {
                        limited = true;
                        continue;
                    }
                    auto body = store.readText(item);
                    if (body.isEmpty()) continue;
                    remaining -= item.size;
                    query.bindValue(0,item.id);
                    query.bindValue(1,item.name);
                    query.bindValue(2,item.category);
                    query.bindValue(3,item.publisher);
                    query.bindValue(4,item.edition);
                    query.bindValue(5,body);
                    if (!query.exec()) {
                        available = false;
                        break;
                    }
                }
                query.finish();
                available = available && db.commit() && query.prepare(
                    "SELECT id,title,category,publisher,edition,snippet(content,5,'','',' … ',22) "
                    "FROM content WHERE content MATCH ? ORDER BY rank LIMIT 100");
                if (available) {
                    query.addBindValue(QStringLiteral("\"%1\"").arg(term));
                    available = query.exec();
                    while (available && query.next())
                        hits.append({query.value(0).toString(),query.value(1).toString(),query.value(2).toString(),
                                     query.value(3).toString(),query.value(4).toString(),query.value(5).toString()});
                }
            } else {
                available=false;
            }
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(connection);
    if (!available) return {{}, "Could not build the local search index."};
    return {hits, limited ? "Search used up to 16 MiB of installed text." :
        hits.isEmpty() ? QString("No matching installed Library text.") : QString("%1 Library results").arg(hits.size())};
}

void LibraryWorkspace::searchInstalledText(const QString &query)
{
    bool ok = true;
    auto term = query.trimmed();
    if (term.isEmpty())
        term = QInputDialog::getText(this,"Search installed text","Enter a word or phrase",QLineEdit::Normal,{},&ok).trimmed();
    if (!ok || term.isEmpty() || term.size()>160)
        return;
    const auto result=findInstalledText(term);
    const auto &hits=result.hits;
    if (hits.isEmpty()) {
        QMessageBox::information(this,"Search installed text",result.message);
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle("Installed text results");
    dialog.resize(680,420);
    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(result.message));
    auto *rows = new QListWidget;
    rows->setWordWrap(true);
    for (const auto &hit : hits)
        rows->addItem(QString("%1 · %2 · %3 · %4\n%5").arg(hit.title,hit.category,hit.publisher,hit.edition,hit.extract));
    layout->addWidget(rows);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto *read = buttons->addButton("Read selected resource",QDialogButtonBox::ActionRole);
    layout->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    connect(read,&QPushButton::clicked,&dialog,[&]{
        if (rows->currentRow()>=0) dialog.accept();
    });
    connect(rows,&QListWidget::itemDoubleClicked,&dialog,&QDialog::accept);
    rows->setCurrentRow(0);
    if (dialog.exec()==QDialog::Accepted)
        openTextModule(hits.at(rows->currentRow()).id);
}

namespace {
void rememberLibraryResource(const QString &key) {
    QSettings settings;
    auto recent = settings.value("library/recentResources").toStringList();
    recent.removeAll(key);
    recent.prepend(key);
    settings.setValue("library/recentResources", recent.mid(0, 12));
}
}

QList<QPair<QString, QString>> LibraryWorkspace::recentResources() const {
    QList<QPair<QString, QString>> result;
    for (const auto &key : QSettings().value("library/recentResources").toStringList()) {
        const auto &source = key.startsWith("native:") ? research : localInstalled;
        const auto id = key.section(':', 1);
        for (const auto &item : source) {
            if (item.id != id || !item.enabled) continue;
            result.append({key, item.name});
            break;
        }
        if (result.size() == 6) break;
    }
    return result;
}

bool LibraryWorkspace::openRecentResource(const QString &key) {
    if (key.startsWith("text:")) return openTextModule(key.mid(5));
    if (!key.startsWith("native:") || !openResource) return false;
    const auto id = key.mid(7);
    for (const auto &item : research) {
        if (item.id != id || !item.enabled || !routes.contains(id)) continue;
        rememberLibraryResource(key);
        openResource(routes.value(id));
        return true;
    }
    return false;
}

bool LibraryWorkspace::openTextModule(const QString &id) {
    LocalModule selected;
    for (const auto &item:store.installed()) if (item.id==id && item.enabled) { selected=item; break; }
    if (selected.id.isEmpty()) return false;
    const auto content=store.readText(selected);
    if (content.isEmpty()) return false;
    rememberLibraryResource("text:" + selected.id);
    QDialog dialog(this);
    dialog.setWindowTitle(selected.name);
    dialog.resize(690,460);
    auto *layout=new QVBoxLayout(&dialog);
    auto *source=new QLabel(selected.edition+" • "+selected.publisher+" • "+selected.license+"\n"+selected.source);
    source->setWordWrap(true);
    source->setTextFormat(Qt::PlainText);
    source->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(source);
    auto *tools=new QHBoxLayout;
    auto *search=new QLineEdit;
    search->setPlaceholderText("Find literal text in this resource");
    search->setMaxLength(160);
    search->setAccessibleName("Library reader search");
    auto *find=new QPushButton("Find next");
    auto *fontSize=new QSpinBox;
    fontSize->setRange(9,28);
    fontSize->setAccessibleName("Library reading font size");
    fontSize->setValue(QSettings().value("library/readerFont",13).toInt());
    tools->addWidget(search,1);
    tools->addWidget(find);
    tools->addWidget(fontSize);
    layout->addLayout(tools);
    auto *text=new QPlainTextEdit;
    text->setAccessibleName("Library resource text");
    text->setPlainText(content);
    text->setReadOnly(true);
    auto setFontSize=[text](int size) {
        auto font=text->font();
        font.setPointSize(size);
        text->setFont(font);
        QSettings().setValue("library/readerFont",size);
    };
    setFontSize(fontSize->value());
    connect(fontSize,&QSpinBox::valueChanged,&dialog,setFontSize);
    if (id=="engwebp-glossary-20261124") {
        auto *entries=new QComboBox;
        entries->setAccessibleName("Glossary headwords");
        entries->addItem("Choose a headword");
        qsizetype offset=0;
        for (const auto &block:content.split("\n\n")) {
            const auto heading=block.section('\n',0,0);
            if (block.contains('\n') && !heading.isEmpty()) entries->addItem(heading,int(offset));
            offset+=block.size()+2;
        }
        layout->addWidget(entries);
        connect(entries,&QComboBox::activated,&dialog,[entries,text](int index) {
            if (!index) return;
            auto cursor=text->textCursor();
            cursor.setPosition(entries->itemData(index).toInt());
            text->setTextCursor(cursor);
            text->centerCursor();
        });
    }
    layout->addWidget(text,1);
    auto *status=new QLabel;
    status->setTextFormat(Qt::PlainText);
    layout->addWidget(status);
    const auto locate=[=] {
        const auto term=search->text().trimmed();
        if (term.isEmpty()) return;
        if (text->find(term)) { status->clear(); return; }
        auto cursor=text->textCursor();
        cursor.movePosition(QTextCursor::Start);
        text->setTextCursor(cursor);
        status->setText(text->find(term) ? "Search wrapped to the beginning" : "No matching text");
    };
    connect(find,&QPushButton::clicked,&dialog,locate);
    connect(search,&QLineEdit::returnPressed,&dialog,locate);
    const auto positionKey="library/readerPosition/"+id+"/"+selected.digest;
    auto cursor=text->textCursor();
    cursor.setPosition(qBound(0,QSettings().value(positionKey,0).toInt(),int(content.size())));
    text->setTextCursor(cursor);
    text->centerCursor();
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Close);
    if (saveTextReference) {
        auto *save=buttons->addButton("Save to Study",QDialogButtonBox::ActionRole);
        connect(save,&QPushButton::clicked,&dialog,[this,selected] { saveTextReference(selected); });
    }
    if (openTextReference) {
        auto *scripture=buttons->addButton("Open selected reference",QDialogButtonBox::ActionRole);
        connect(scripture,&QPushButton::clicked,&dialog,[this,text] {
            if (text->textCursor().hasSelection()) openTextReference(text->textCursor().selectedText());
        });
    }
    layout->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    dialog.exec();
    QSettings().setValue(positionKey,text->textCursor().position());
    return true;
}
