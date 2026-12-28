#include <QMenu>
#include <QFileDialog>
#include <QSaveFile>
#include <QToolButton>
#include "communitydirectory.h"
#include <QJsonObject>
#include "feedworkspace.h"
#include "fellowshipworkspace.h"

#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTextDocumentFragment>
#include <QUuid>
#include <QVBoxLayout>

namespace {
QString cacheKey(const QString &id) { return "fellowship/feed-cache/" + id; }
QString directoryKey(bool podcasts) { return podcasts ? "media/podcast-directory" : "fellowship/feed-directory"; }
QString plain(const QString &text) {
    // Parse into a detached fragment and extract text only. No HTML reaches a visible widget.
    auto plainText = QTextDocumentFragment::fromHtml(text).toPlainText();
    return plainText.remove(QChar::ObjectReplacementCharacter).trimmed();
}
}

FeedWorkspace::FeedWorkspace(ScriptureEngine &scripture, QWidget *parent,bool podcastsOnly)
    : QWidget(parent), engine(scripture), reader(this), podcasts(podcastsOnly) {
    auto *layout = new QVBoxLayout(this);
    auto *bar = new QHBoxLayout;
    feeds = new QComboBox;
    feeds->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    feeds->setAccessibleName(podcasts ? "Podcast directory" : "Feed directory");
    bar->addWidget(feeds, 1);
    auto *refresh = new QPushButton("Refresh");
    auto *manage = new QToolButton;
    manage->setText("Manage");
    manage->setPopupMode(QToolButton::InstantPopup);
    auto *menu = new QMenu(manage);
    manage->setMenu(menu);
    auto *add = menu->addAction("Add feed…");
    auto *edit = menu->addAction("Edit local feed…");
    auto *remove = menu->addAction("Remove local feed…");
    auto *directory = menu->addAction("Shared directory…");
    bar->addWidget(refresh);
    bar->addWidget(manage);
    layout->addLayout(bar);

    status = new QLabel("Add a feed and choose Refresh. Cached articles are available offline.");
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    layout->addWidget(status);
    search = new QLineEdit;
    search->setPlaceholderText("Search cached articles");
    search->setMaxLength(200);
    layout->addWidget(search);
    auto *panels = new QSplitter;
    list = new QListWidget;
    list->setAccessibleName("Feed articles");
    panels->addWidget(list);
    auto *detail = new QWidget;
    auto *detailLayout = new QVBoxLayout(detail);
    metadata = new QLabel;
    metadata->setTextFormat(Qt::PlainText);
    metadata->setWordWrap(true);
    detailLayout->addWidget(metadata);
    summary = new QPlainTextEdit;
    summary->setReadOnly(true);
    detailLayout->addWidget(summary, 1);
    preview = new QPlainTextEdit;
    preview->setMaximumHeight(110);
    preview->setReadOnly(true);
    preview->setPlaceholderText("Local Scripture preview");
    detailLayout->addWidget(preview);
    auto *articleActions = new QHBoxLayout;
    mark = new QPushButton("Mark read");
    favorite = new QPushButton("Favorite");
    browser = new QPushButton("Open article in browser");
    for (auto *button : {mark,favorite,browser}) articleActions->addWidget(button);
    detailLayout->addLayout(articleActions);
    enclosure=new QPushButton("Open episode enclosure…");
    enclosure->setEnabled(false);
    detailLayout->addWidget(enclosure);
    auto *download=new QPushButton("Queue podcast download");
    detailLayout->addWidget(download);
    connect(download,&QPushButton::clicked,this,[this] {
        const auto index=selectedIndex();
        if (index>=0 && queueEnclosure && !articles.at(index).enclosure.isEmpty())
            queueEnclosure(articles.at(index).enclosure);
    });
    connect(enclosure,&QPushButton::clicked,this,[this] {
        const auto index=selectedIndex();
        if (index<0) return;
        const auto url=articles.at(index).enclosure;
        if (!url.isEmpty() && QMessageBox::question(this,"Open podcast enclosure",
             "Open this media address in your browser?\n"+url.toDisplayString(),
             QMessageBox::Yes|QMessageBox::No,QMessageBox::No)==QMessageBox::Yes)
            QDesktopServices::openUrl(url);
    });
    auto *research = new QHBoxLayout;
    open = new QPushButton("Open Scripture");
    save = new QPushButton("Save reference to Study");
    research->addWidget(open);
    research->addWidget(save);
    detailLayout->addLayout(research);
    panels->addWidget(detail);
    panels->setStretchFactor(1, 2);
    layout->addWidget(panels, 1);

    const auto populateFeeds=[this] {
        const auto previous=feedId();
        feeds->clear();
        for (const auto &value : QSettings().value(directoryKey(podcasts)).toList()) {
            const auto row=value.toMap();
            feeds->addItem(row.value("name").toString(),row);
        }
        const int localCount=feeds->count();
        for (const auto &protocol : podcasts ? QStringList{"Podcast"} : QStringList{"Atom","RSS","Podcast"}) {
            for (const auto &value : communityEntries(protocol)) {
                const auto entry=value.toObject();
                const auto host=entry.value("host").toString();
                const auto path=entry.value("target").toString();
                const auto port=entry.value("port").toInt();
                const auto url=QUrl("https://"+host+(port==443 ? QString{} : ":"+QString::number(port))+path,
                                    QUrl::StrictMode);
                if (port!=443 || host.isEmpty() || !path.startsWith('/') || !feedUrlAllowed(url)) continue;
                bool duplicate=false;
                for (int i=0;i<feeds->count();++i)
                    if (QUrl(feeds->itemData(i).toMap().value("url").toString())==url) duplicate=true;
                if (duplicate) continue;
                const auto name=entry.value("name").toString();
                const auto id="directory-"+entry.value("id").toString();
                feeds->addItem(name+" · suggested",QVariantMap{{"id",id},{"name",name},
                    {"url",url.toString()},{"shared",true}});
                feeds->setItemData(feeds->count()-1,entry.value("status").toString()+" • "+
                    entry.value("notes").toString(),Qt::ToolTipRole);
            }
        }
        int index=localCount ? 0 : -1;
        for (int i=0;i<feeds->count();++i)
            if (feeds->itemData(i).toMap().value("id")==previous) index=i;
        feeds->setPlaceholderText("Select a feed");
        feeds->setCurrentIndex(index);
    };
    if (podcasts) {
        auto *import=menu->addAction("Import OPML subscriptions…");
        auto *exportList=menu->addAction("Export OPML subscriptions…");
        connect(import,&QAction::triggered,this,[this,populateFeeds] {
            QFile file(QFileDialog::getOpenFileName(this,"Import podcast subscriptions",{},"OPML (*.opml *.xml)"));
            if (file.fileName().isEmpty()) return;
            QList<QPair<QString,QUrl>> incoming;
            if (!file.open(QIODevice::ReadOnly) || !parsePodcastOpml(file.read(256*1024+1),incoming)) {
                QMessageBox::warning(this,"Podcasts","The OPML file contains invalid subscriptions or exceeds the supported limits.");
                return;
            }
            QSettings settings;
            auto saved=settings.value(directoryKey(true)).toList();
            for (const auto &[name,url] : incoming) {
                if (saved.size()>=24) break;
                bool exists=false;
                for (const auto &item : saved)
                    if (QUrl(item.toMap().value("url").toString())==url) exists=true;
                if (!exists) saved.append(QVariantMap{{"id",QUuid::createUuid().toString(QUuid::WithoutBraces)},
                                                       {"name",name},{"url",url.toString()}});
            }
            settings.setValue(directoryKey(true),saved);
            populateFeeds();
        });
        connect(exportList,&QAction::triggered,this,[this] {
            const auto path=QFileDialog::getSaveFileName(this,"Export podcast subscriptions","podcasts.opml","OPML (*.opml)");
            if (path.isEmpty()) return;
            QList<QPair<QString,QUrl>> saved;
            for (const auto &value : QSettings().value(directoryKey(true)).toList()) {
                const auto row=value.toMap();
                saved.append({row.value("name").toString(),QUrl(row.value("url").toString())});
            }
            QSaveFile file(path);
            const auto data=encodePodcastOpml(saved);
            if (!file.open(QIODevice::WriteOnly) || file.write(data)!=data.size() || !file.commit())
                QMessageBox::warning(this,"Podcasts","The subscriptions could not be exported.");
        });
    }
    populateFeeds();
    connect(directory,&QAction::triggered,this,[this,populateFeeds] {
        showCommunityDirectory(this);
        populateFeeds();
    });
    connect(menu,&QMenu::aboutToShow,this,[=] {
        const auto row=feeds->currentData().toMap();
        const bool local=!row.isEmpty() && !row.value("shared").toBool();
        edit->setEnabled(local);
        remove->setEnabled(local);
    });
    const auto reload = [this] {
        articles = decodeFeedCache(QSettings().value(cacheKey(feedId())).toByteArray());
        populate();
    };
    connect(feeds,&QComboBox::currentIndexChanged,this,reload);
    reload();
    connect(add,&QAction::triggered,this,[this] { editFeed(true); });
    connect(edit,&QAction::triggered,this,[this] { editFeed(false); });
    connect(remove,&QAction::triggered,this,[this] {
        if (feedId().isEmpty() || QMessageBox::question(this,"Remove feed","Remove this feed and its cached articles?",
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        QSettings().remove(cacheKey(feedId()));
        feeds->removeItem(feeds->currentIndex());
        persist();
    });
    connect(refresh,&QPushButton::clicked,this,[this,refresh] {
        const auto row = feeds->currentData().toMap();
        if (!reader.refresh(QUrl(row.value("url").toString()))) {
            status->setText("Choose a valid HTTPS feed first.");
            return;
        }
        refreshingId = feedId();
        refreshingUrl = row.value("url").toString();
        refresh->setEnabled(false);
        status->setText("Refreshing feed…");
    });
    connect(&reader,&FeedReader::finished,this,[this,refresh](const QList<FeedArticle> &fresh,const QString &error) {
        refresh->setEnabled(true);
        if (!error.isEmpty()) {
            status->setText("Refresh failed. Cached articles remain available. " + error);
            return;
        }
        bool exists = false;
        for (int i=0; i<feeds->count(); ++i) {
            const auto row = feeds->itemData(i).toMap();
            exists |= row.value("id").toString() == refreshingId && row.value("url").toString() == refreshingUrl;
        }
        if (!exists) { status->setText("Feed changed during refresh."); return; }
        QList<FeedArticle> sanitized = fresh;
        for (auto &article : sanitized) {
            if (article.titleHtml) article.title = plain(article.title);
            if (article.summaryHtml) article.summary = plain(article.summary);
            article.titleHtml = article.summaryHtml = false;
        }
        QSettings settings;
        const auto key = cacheKey(refreshingId);
        const auto cached = decodeFeedCache(settings.value(key).toByteArray());
        const auto merged = mergeFeedArticles(sanitized,cached);
        settings.setValue(key,encodeFeedCache(merged));
        settings.sync();
        status->setText(settings.status()==QSettings::NoError
            ? QString("%1 items received. %2 cached.").arg(fresh.size()).arg(merged.size())
            : QString("Unable to persist the article cache."));
        if (refreshingId == feedId()) {
            const auto idx = selectedIndex();
            const auto selected = idx >= 0 ? articles.at(idx).id : QString{};
            articles = merged;
            populate(selected);
        }
    });
    connect(search,&QLineEdit::textChanged,this,[this] { populate(); });
    connect(list,&QListWidget::currentItemChanged,this,[this] { displayArticle(); });
    const auto toggle = [this](bool FeedArticle::*flag) {
        const int idx = selectedIndex();
        if (idx < 0) return;
        auto &a = articles[idx];
        a.*flag = !(a.*flag);
        QSettings().setValue(cacheKey(feedId()),encodeFeedCache(articles));
        populate(a.id);
    };
    connect(mark,&QPushButton::clicked,this,[toggle] { toggle(&FeedArticle::read); });
    connect(favorite,&QPushButton::clicked,this,[toggle] { toggle(&FeedArticle::favorite); });
    connect(browser,&QPushButton::clicked,this,[this] {
        const int i = selectedIndex();
        if (i < 0) return;
        const auto url = articles.at(i).link;
        if (!url.isEmpty() && QMessageBox::question(this,"Open external article",
            "Open this address in your browser?\n" + url.toDisplayString()) == QMessageBox::Yes)
            QDesktopServices::openUrl(url);
    });
    connect(save,&QPushButton::clicked,this,[this] { if (reference.chapter && savePassage) savePassage(previewEdition,reference); });
    connect(open,&QPushButton::clicked,this,[this] { if (reference.chapter && openPassage) openPassage(previewEdition,reference); });
    reload();
}

QString FeedWorkspace::feedId() const { return feeds->currentData().toMap().value("id").toString(); }

int FeedWorkspace::selectedIndex() const {
    return list->currentItem() ? list->currentItem()->data(Qt::UserRole).toInt() : -1;
}

void FeedWorkspace::editFeed(bool adding) {
    const auto old = adding ? QVariantMap{} : feeds->currentData().toMap();
    if ((!adding && old.isEmpty()) || (adding && feeds->count() >= 24)) return;
    QDialog dialog(this);
    dialog.setWindowTitle(adding ? "Add RSS or Atom feed" : "Edit feed");
    auto *form = new QFormLayout(&dialog);
    auto *name = new QLineEdit(old.value("name").toString());
    name->setMaxLength(120);
    auto *address = new QLineEdit(old.value("url").toString());
    address->setMaxLength(2048);
    address->setPlaceholderText("https://");
    form->addRow("Name",name);
    form->addRow("Feed URL",address);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,[&] {
        if (!name->text().trimmed().isEmpty() && feedUrlAllowed(QUrl(address->text().trimmed(),QUrl::StrictMode)))
            dialog.accept();
        else QMessageBox::warning(&dialog,"Invalid feed","Enter a name and an HTTPS feed URL without credentials.");
    });
    if (dialog.exec() != QDialog::Accepted) return;
    const QVariantMap row{{"id",adding ? QUuid::createUuid().toString(QUuid::WithoutBraces) : feedId()},
                          {"name",name->text().trimmed()},{"url",address->text().trimmed()}};
    if (adding) {
        feeds->addItem(row.value("name").toString(),row);
        feeds->setCurrentIndex(feeds->count()-1);
    } else {
        feeds->setItemText(feeds->currentIndex(),row.value("name").toString());
        feeds->setItemData(feeds->currentIndex(),row);
    }
    persist();
}

void FeedWorkspace::persist() {
    QVariantList rows;
    for (int i=0; i<feeds->count(); ++i)
        if (!feeds->itemData(i).toMap().value("shared").toBool()) rows.append(feeds->itemData(i));
    QSettings().setValue(directoryKey(podcasts),rows);
}

void FeedWorkspace::populate(const QString &selected) {
    {
        const QSignalBlocker block(list);
        list->clear();
        const auto query = search->text().trimmed();
        for (int i=0; i<articles.size(); ++i) {
            const auto &a = articles.at(i);
            if (podcasts && a.enclosure.isEmpty()) continue;
            if (!query.isEmpty() && !a.title.contains(query,Qt::CaseInsensitive) &&
                !a.author.contains(query,Qt::CaseInsensitive) && !a.summary.contains(query,Qt::CaseInsensitive)) continue;
            auto *item = new QListWidgetItem((a.favorite ? QString("★ ") : QString{}) +
                (a.read ? QString{} : QString("● ")) + a.title,list);
            item->setData(Qt::UserRole,i);
            if (a.id == selected) list->setCurrentItem(item);
        }
        if (!list->currentItem() && list->count()) list->setCurrentRow(0);
    }
    displayArticle();
}

void FeedWorkspace::displayArticle() {
    const int index = selectedIndex();
    const bool selected = index >= 0;
    const auto a = selected ? articles.at(index) : FeedArticle{};
    mark->setEnabled(selected);
    mark->setText(a.read ? "Mark unread" : "Mark read");
    favorite->setEnabled(selected);
    favorite->setText(a.favorite ? "Remove favorite" : "Favorite");
    browser->setEnabled(!a.link.isEmpty());
    enclosure->setEnabled(!a.enclosure.isEmpty());
    QString meta = a.author;
    if (a.date.isValid()) meta += "  " + a.date.toLocalTime().toString(Qt::ISODate);
    if (!a.enclosure.isEmpty()) {
        meta += "\nEnclosure: " + a.enclosureType + " " + a.enclosure.toDisplayString();
        if (a.enclosureLength >= 0) meta += QString(" (%1 bytes)").arg(a.enclosureLength);
    }
    metadata->setText(meta.trimmed());
    summary->setPlainText(a.summary);
    previewEdition = "engwebp";
    auto text = localScripturePreview(engine,a.summary,reference);
    if (text.isEmpty()) text = localScripturePreview(engine,a.title,reference);
    preview->setPlainText(text);
    open->setEnabled(reference.chapter > 0);
    save->setEnabled(reference.chapter > 0);
}
