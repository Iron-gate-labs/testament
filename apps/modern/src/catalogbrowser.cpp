#include "communitydirectory.h"
#include <memory>
#include <QJsonObject>
#include <QMenu>
#include <QToolButton>
#include "scriptureinstall.h"
#include "catalogbrowser.h"
#include "reviewedresource.h"

#include <QComboBox>
#include <QCheckBox>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QShowEvent>
#include <QSplitter>
#include <QVBoxLayout>

namespace {
class CatalogPage : public QWidget {
public:
    using QWidget::QWidget;
    std::function<void()> shown;
protected:
    void showEvent(QShowEvent *event) override
    {
        QWidget::showEvent(event);
        if (shown) shown();
    }
};
}

QWidget *createResourceCatalog(QWidget *parent,const QString &reviewedPath,
    const std::function<QHash<QString,QString>()> &installed,
    const std::function<void(const QUrl &,const QString &,qint64)> &queue,
    bool updatesOnly,const std::function<void()> &closeView)
{
    auto *view=new CatalogPage(parent);
    auto *layout=new QVBoxLayout(view);
    auto *toolbar=new QHBoxLayout;
    auto *sources=new QComboBox;
    sources->addItems({"Reviewed publisher references","User catalog (unverified)"});
    sources->setAccessibleName("Library catalogs");
    for (const auto &value : communityEntries("Catalog")) {
        const auto entry=value.toObject();
        sources->addItem(entry.value("name").toString()+" · reference",entry.toVariantMap());
    }
    auto *manage=new QToolButton;
    manage->setText("Catalog actions");
    manage->setPopupMode(QToolButton::InstantPopup);
    auto *menu=new QMenu(manage);
    manage->setMenu(menu);
    auto *import=menu->addAction("Load catalog…");
    auto *remote=menu->addAction("Queue HTTPS catalog…");
    toolbar->addWidget(manage);
    toolbar->insertWidget(0,sources,1);
    layout->addLayout(toolbar);
    auto *search=new QLineEdit;
    search->setPlaceholderText("Search title, category, author, publisher, language or license");
    search->setMaxLength(160);
    layout->addWidget(search);
    auto *updates=new QCheckBox("Show newer versions for installed IDs");
    updates->setChecked(updatesOnly);
    updates->hide();
    auto *sourceStatus=new QLabel;
    sourceStatus->setTextFormat(Qt::PlainText);
    layout->addWidget(sourceStatus);
    auto *panes=new QSplitter;
    auto *rows=new QListWidget;
    rows->setAccessibleName("Discovered resources");
    auto *details=new QPlainTextEdit;
    details->setReadOnly(true);
    panes->addWidget(rows);
    panes->addWidget(details);
    panes->setStretchFactor(1,2);
    layout->addWidget(panes,1);
    auto *actions=new QHBoxLayout;
    auto *back=new QPushButton("Previous");
    auto *more=new QPushButton("Next");
    auto *download=new QPushButton("Queue resource");
    auto *close=new QPushButton("Close");
    for (auto *button:{back,more,download,close}) actions->addWidget(button);
    close->setVisible(bool(closeView));
    layout->addLayout(actions);
    const auto cachePath=QDir(QFileInfo(QSettings().fileName()).absolutePath()).filePath("testament-catalog-cache.json");
    struct CatalogState {
        ResourceCatalog reviewed,user,empty;
        QHash<QString,QString> versions;
        int offset=0;
        QList<int> page;
    };
    auto state=std::make_shared<CatalogState>();
    QString error;
    state->reviewed=ResourceCatalog::parse(ResourceCatalog::read(reviewedPath),error);
    state->user=ResourceCatalog::parse(ResourceCatalog::read(cachePath),error);
    auto current=[=]() -> const ResourceCatalog & {
        return sources->currentIndex()==0 ? state->reviewed : sources->currentIndex()==1 ? state->user : state->empty;
    };
    auto updated=[=](const CatalogResource &row) { return ResourceCatalog::newer(row.version,state->versions.value(row.id)); };
    const auto selected=[=]() -> const CatalogResource * {
        const auto row=rows->currentRow();
        return row>=0 && row<state->page.size() ? &current().resources.at(state->page.at(row)) : nullptr;
    };
    const auto importable=[=](const CatalogResource &row) {
        return row.compatible() || (sources->currentIndex()==0 && (isReviewedGlossary(row) || (row.id=="sparv1909" && row.sha256==reviewedScriptureDigest())));
    };
    const auto show=[=] {
        const auto *row=selected();
        download->setEnabled(row && queue && importable(*row) && !row->download.isEmpty() && (!state->versions.contains(row->id) || updated(*row)));
        if (!row) {
            const auto source=sources->currentData().toMap();
            details->setPlainText(source.isEmpty() ? "No catalog entries match." :
                source.value("status").toString()+"\n"+source.value("notes").toString()+"\n"+
                source.value("source").toString());
            return;
        }
        details->setPlainText(QString("%1\n%2\n\n%3\n\nAuthor: %4\nPublisher: %5\nLanguage: %6\n"
                                      "License claim: %7\nAttribution: %8\nRedistribution: %9\nSource: %10\n"
                                      "Format: %11\nBytes: %12\nAdvertised SHA-256: %13\n\n%14")
            .arg(row->title,row->version,row->description,row->author,row->publisher,row->language,
                 row->license,row->attribution,row->redistribution)
            .arg(row->source,row->format,QString::number(row->bytes),row->sha256,
                 importable(*row) ? "Native Library text. Installation requires separate approval." :
                                     "Metadata only in this Library."));
        if (updated(*row)) details->appendPlainText(
            "\nNewer catalog version candidate. Installed version: "+state->versions.value(row->id)+
            "\nCompare source and license. A supported version-2 text pack can be reviewed before replacement.");

    };
    const auto refresh=[=] {
        state->versions=installed();
        rows->clear();
        const auto stamp=QFileInfo(cachePath).lastModified();
        sourceStatus->setText(sources->currentIndex()>1 ? "Repository reference" : sources->currentIndex()==0 ? "Local reviewed metadata • no network request" :
            stamp.isValid() ? "Unverified offline catalog • saved "+stamp.toString(Qt::ISODate) : "No saved user catalog");
        const auto term=search->text().trimmed();
        if (!updates->isChecked()) {
            state->page=current().search(term,state->offset);
            more->setEnabled(!current().search(term,state->offset+100,1).isEmpty());
        } else {
            QList<int> matching;
            for (int i=0;i<current().resources.size();++i) {
                const auto &entry=current().resources.at(i);
                if (updated(entry) && (entry.title+' '+entry.publisher+' '+entry.license).contains(term,Qt::CaseInsensitive))
                    matching.append(i);
            }
            state->page=matching.mid(state->offset,100);
            more->setEnabled(matching.size()>state->offset+100);
        }
        for (const auto item:state->page) rows->addItem(current().resources.at(item).title);
        back->setEnabled(state->offset>0);
        if (!state->page.isEmpty()) rows->setCurrentRow(0);
        show();
    };
    QObject::connect(rows,&QListWidget::currentRowChanged,view,show);
    QObject::connect(updates,&QCheckBox::toggled,view,[=] { state->offset=0; refresh(); });
    QObject::connect(search,&QLineEdit::textChanged,view,[=] { state->offset=0; refresh(); });
    QObject::connect(sources,&QComboBox::currentIndexChanged,view,[=] { state->offset=0; refresh(); });
    QObject::connect(back,&QPushButton::clicked,view,[=] { state->offset-=100; refresh(); });
    QObject::connect(more,&QPushButton::clicked,view,[=] { state->offset+=100; refresh(); });
    QObject::connect(close,&QPushButton::clicked,view,[=] { if (closeView) closeView(); });
    QObject::connect(import,&QAction::triggered,view,[=] {
        const auto path=QFileDialog::getOpenFileName(view,"Open local or staged catalog",{},"Catalog JSON (*.json)");
        if (path.isEmpty()) return;
        const auto bytes=ResourceCatalog::read(path);
        QString failure;
        if (!ResourceCatalog::replaceCache(cachePath,bytes,state->user,failure)) {
            QMessageBox::warning(view,"Catalog",failure);
            return;
        }
        sources->setItemText(1,state->user.title+" (unverified)");
        sources->setCurrentIndex(1);
        state->offset=0;
        refresh();
    });
    QObject::connect(remote,&QAction::triggered,view,[=] {
        if (!queue) return;
        bool ok=false;
        const auto input=QInputDialog::getText(view,"Queue reviewed catalog source",
            "Reviewed public HTTPS URL. Load its staged JSON manually after download.",QLineEdit::Normal,{},&ok);
        QUrl url(input.trimmed(),QUrl::StrictMode);
        if (!ok || !url.isValid() || url.scheme()!="https" || url.host().isEmpty() ||
            !url.userInfo().isEmpty() || url.hasFragment() || url.hasQuery() || url.toEncoded().size()>2048) return;
        if (closeView) closeView();
        queue(url,{},-1);
    });
    QObject::connect(download,&QPushButton::clicked,view,[=] {
        const auto *row=selected();
        if (!row || !queue || !importable(*row) || row->download.isEmpty()) return;
        const auto url=row->download;
        const auto hash=row->sha256;
        const auto bytes=row->bytes;
        QMessageBox confirm(QMessageBox::Question,"Queue resource",
            QString("%1\n%2\nLicense claim: %3\n\nQueue this source for manual Start?")
                .arg(row->title,row->source,row->license),QMessageBox::Yes|QMessageBox::No,view);
        confirm.setTextFormat(Qt::PlainText);
        confirm.setDefaultButton(QMessageBox::No);
        if (confirm.exec()!=QMessageBox::Yes) return;
        if (closeView) closeView();
        queue(url,hash,bytes);
    });
    view->shown=[=] {
        QString ignored;
        state->user=ResourceCatalog::parse(ResourceCatalog::read(cachePath),ignored);
        sources->setItemText(1,state->user.title.isEmpty() ? QString("User catalog (unverified)") :
                                              state->user.title+" (unverified)");
        refresh();
    };
    refresh();
    return view;
}

void showResourceCatalogs(QWidget *parent,const QString &reviewedPath,const QHash<QString,QString> &installed,
    const std::function<void(const QUrl &,const QString &,qint64)> &queue)
{
    QDialog dialog(parent);
    dialog.setWindowTitle("Discover resources");
    dialog.resize(690,440);
    auto *layout=new QVBoxLayout(&dialog);
    layout->addWidget(createResourceCatalog(&dialog,reviewedPath,[installed] { return installed; },queue,false,
                                            [&dialog] { dialog.accept(); }));
    dialog.exec();
}
