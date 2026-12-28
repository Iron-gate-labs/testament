#include <QComboBox>
#include <QCheckBox>
#include <QJsonObject>
#include "communitydirectory.h"
#include "newsworkspace.h"
#include "endpointdirectory.h"
#include "newscache.h"
#include "fellowshipworkspace.h"

#include <QCryptographicHash>
#include <QFileInfo>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QTreeWidgetItemIterator>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSettings>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <memory>

NewsWorkspace::NewsWorkspace(ScriptureEngine &engine,QWidget *parent) : QWidget(parent),client(this) {
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(2,2,2,2);
    auto *panels = new QSplitter;
    layout->addWidget(panels,1);
    auto *left = new QWidget;
    auto *sidebar = new QVBoxLayout(left);
    sidebar->setContentsMargins(2,2,2,2);
    sidebar->setSpacing(3);
    auto *directory = new EndpointDirectory("fellowship/usenet-directory",EndpointDirectory::Service::Usenet,left);
    sidebar->addWidget(directory);
    auto *connectButton = new QPushButton("Connect");
    auto *disconnectButton = new QPushButton("Disconnect");
    auto *loadGroups = new QPushButton("List newsgroups");
    loadGroups->setEnabled(false);
    for (auto *button : {connectButton,disconnectButton,loadGroups}) sidebar->addWidget(button);
    auto *groupName = new QLineEdit;
    groupName->setMaxLength(200);
    groupName->setPlaceholderText("Newsgroup name");
    groupName->setObjectName("usenetGroupName");
    auto *suggested=new QComboBox;
    suggested->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    suggested->setAccessibleName("Suggested Usenet groups");
    const auto refreshSuggestions=[=] {
        suggested->clear();
        for (const auto &value : communityEntries("Usenet")) {
            const auto row=value.toObject();
            const auto target=row.value("target").toString();
            if (NntpClient::validGroup(target))
                suggested->addItem(target,target);
        }
        suggested->setPlaceholderText("Suggested groups");
        suggested->setCurrentIndex(-1);
    };
    refreshSuggestions();
    sidebar->addWidget(suggested);
    connect(suggested,&QComboBox::activated,this,[=] {
        groupName->setText(suggested->currentData().toString());
    });
    sidebar->addWidget(groupName);
    auto *loadGroup = new QPushButton("Open group");
    loadGroup->setEnabled(false);
    sidebar->addWidget(loadGroup);
    auto *pageSize = new QSpinBox;
    pageSize->setRange(20, 500);
    pageSize->setValue(QSettings().value("fellowship/usenet-page-size", 200).toInt());
    pageSize->setPrefix("Page ");
    pageSize->setAccessibleName("Usenet overview page size");
    sidebar->addWidget(pageSize);
    auto *older = new QPushButton("Older articles");
    auto *newer = new QPushButton("Newer articles");
    older->setEnabled(false);
    newer->setEnabled(false);
    sidebar->addWidget(older);
    sidebar->addWidget(newer);
    client.setOverviewPageSize(pageSize->value());
    auto *subscription = new QPushButton(tr("Subscribe"));
    subscription->setObjectName("usenetSubscription");
    sidebar->addWidget(subscription);
    auto *subscribedOnly = new QCheckBox(tr("Show subscriptions only"));
    subscribedOnly->setChecked(QSettings().value("fellowship/usenet-subscribed-only", false).toBool());
    sidebar->addWidget(subscribedOnly);
    auto *groups = new QListWidget;
    groups->setAccessibleName("Usenet groups");
    sidebar->addWidget(groups,1);
    panels->addWidget(left);

    auto *right = new QWidget;
    auto *content = new QVBoxLayout(right);
    content->setContentsMargins(2,2,2,2);
    content->setSpacing(3);
    auto *status = new QLabel(tr("Open a cached group, or choose a server to connect."));
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    content->addWidget(status);
    auto *threads = new QTreeWidget;
    threads->setHeaderLabels({"Subject","Author","Date"});
    threads->setAccessibleName("Usenet article threads");
    auto *articleSearch=new QLineEdit;
    articleSearch->setPlaceholderText("Search group articles and cached text");
    articleSearch->setMaxLength(200);
    content->addWidget(articleSearch);
    auto *articlePanes=new QSplitter(Qt::Vertical);
    content->addWidget(articlePanes,1);
    articlePanes->addWidget(threads);
    threads->setMinimumHeight(42);
    articlePanes->setChildrenCollapsible(false);
    auto *reader=new QWidget;
    auto *reading=new QVBoxLayout(reader);
    reading->setContentsMargins(0,0,0,0);
    reading->setSpacing(3);
    articlePanes->addWidget(reader);
    auto *open = new QPushButton("Read article");
    open->setEnabled(false);
    auto *actions=new QHBoxLayout;
    actions->addWidget(open);
    auto *more=new QPushButton("News actions");
    auto *menu=new QMenu(more);
    auto *attachmentAction=menu->addAction("Review article attachment…");
    attachmentAction->setEnabled(false);
    more->setMenu(menu);
    actions->addWidget(more);
    reading->addLayout(actions);
    auto *body = new QPlainTextEdit;
    body->setReadOnly(true);
    body->setMinimumHeight(44);
    body->setAccessibleName("Usenet article text");
    reading->addWidget(body,1);
    auto *preview = new QLabel;
    preview->setTextFormat(Qt::PlainText);
    preview->setWordWrap(true);
    reading->addWidget(preview);
    auto *scripture = new QPushButton("Open Scripture");
    scripture->setEnabled(false);
    actions->addWidget(scripture);
    articlePanes->setStretchFactor(1,2);
    articlePanes->setSizes({75,130});
    panels->addWidget(right);
    panels->setStretchFactor(1,2);

    auto readIds=std::make_shared<QStringList>(QSettings().value("fellowship/usenet-read").toStringList().mid(0,1500));
    auto favorites=std::make_shared<QStringList>(QSettings().value("fellowship/usenet-favorites").toStringList().mid(0,1500));
    auto cache=std::make_shared<NewsCache>(QFileInfo(QSettings().fileName()).absolutePath()+"/usenet-cache.sqlite");
    auto server=std::make_shared<QString>();
    auto connectedEndpoint=std::make_shared<NetworkEntry>();
    auto activeGroup=std::make_shared<QString>();
    auto requestedGroup=std::make_shared<QString>();
    auto available=std::make_shared<QStringList>();
    auto reference=std::make_shared<ScriptureReference>();
    auto pending=std::make_shared<QString>();
    auto pendingSource=std::make_shared<QString>();
    auto rawArticle=std::make_shared<QByteArray>();
    const auto clearAttachment=[=] {
        rawArticle->clear();
        pendingSource->clear();
        attachmentAction->setEnabled(false);
    };
    connect(attachmentAction,&QAction::triggered,this,[=,this] {
        const auto source=*pendingSource;
        QStringList names;
        auto attachment=decodeNewsAttachment(*rawArticle,0,&names);
        if (names.size()>1) {
            QStringList choices;
            for (int i=0;i<names.size();++i) choices.append(QString("%1. %2").arg(i+1).arg(names.at(i)));
            bool accepted=false;
            const auto choice=QInputDialog::getItem(this,"Article attachments","Choose an attachment",choices,0,false,&accepted);
            if (!accepted || !choices.contains(choice)) return;
            const auto selected=choices.indexOf(choice);
            if (selected) attachment=decodeNewsAttachment(*rawArticle,selected);
        }
        if (!attachment.isValid()) {
            QMessageBox::information(this,"Usenet attachment","No supported, well-formed single-part attachment found.");
            return;
        }
        QMessageBox confirm(QMessageBox::Question,"Queue Usenet attachment",
            QString("%1\n%2 bytes • %3\n%4\n\nCopy to Downloads staging? Import is separate.")
                .arg(attachment.filename).arg(attachment.bytes.size()).arg(attachment.encoding,attachment.integrity),
            QMessageBox::Yes|QMessageBox::No,this);
        confirm.setTextFormat(Qt::PlainText);
        confirm.setDefaultButton(QMessageBox::No);
        if (confirm.exec()==QMessageBox::Yes && queueAttachment && !queueAttachment(source,attachment))
            QMessageBox::warning(this,"Usenet attachment","Could not queue the attachment.");
    });
    auto rows=std::make_shared<QList<NewsHeader>>();
    const auto hash=[](const QString &value) {
        return QString::fromLatin1(QCryptographicHash::hash(value.toUtf8(),QCryptographicHash::Sha256).toHex());
    };
    const auto endpoint=[directory] {
        const auto p=directory->selected();
        return usableEndpoint(p) ? p.host.toLower()+':'+QString::number(p.port) : QString{};
    };
    const auto groupKey=[=](const QString &name) { return hash(*server+'\n'+name); };
    const auto subscriptions=[=] { return "fellowship/usenet-groups/"+hash(*server); };
    const auto lastGroupKey = [=] { return "fellowship/usenet-last-group/" + hash(*server); };
    const auto restoreGroupField = [=] {
        const auto name = QSettings().value(lastGroupKey()).toString();
        groupName->setText(!server->isEmpty() && NntpClient::validGroup(name) ? name : QString{});
    };
    const auto key=[=](const QString &id) { return id.isEmpty() ? QString{} : hash(*server+'\n'+id); };
    const auto selectedItem=[threads] { return threads->currentItem(); };
    const auto savedGroups = [=] { return QSettings().value(subscriptions()).toStringList(); };
    const auto updateSubscription = [=] {
        const auto name = groupName->text().trimmed();
        const bool subscribed = savedGroups().contains(name);
        subscription->setText(subscribed ? tr("Unsubscribe") : tr("Subscribe"));
        subscription->setEnabled(!server->isEmpty() && NntpClient::validGroup(name));
    };
    const auto refreshGroups=[=] {
        auto names=savedGroups();
        if (!subscribedOnly->isChecked())
            for (const auto &name:*available) if (!names.contains(name)) names.append(name);
        const auto term=groupName->text().trimmed();
        groups->clear();
        for (const auto &name:names) if (term.isEmpty() || name.contains(term.endsWith('*') ? term.chopped(1) : term,Qt::CaseInsensitive))
            groups->addItem(name);
        updateSubscription();
    };
    connect(groupName,&QLineEdit::textEdited,this,refreshGroups);
    connect(groupName,&QLineEdit::textChanged,this,updateSubscription);
    connect(subscribedOnly, &QCheckBox::toggled, this, [=](bool checked) {
        QSettings().setValue("fellowship/usenet-subscribed-only", checked);
        refreshGroups();
    });
    const auto refreshRows=[=] {
        const auto *selected = threads->currentItem();
        const auto selectedKey = selected ? selected->data(0,Qt::UserRole+1).toString() : QString{};
        QTreeWidgetItem *restore = nullptr;
        threads->clear();
        const auto filter=articleSearch->text().trimmed();
        const auto ignored=QSettings().value("fellowship/usenet-hide").toString();
        QHash<QString,QTreeWidgetItem *> byId;
        auto ordered=*rows;
        std::sort(ordered.begin(),ordered.end(),[](const auto &a,const auto &b) { return a.number < b.number; });
        for (const auto &entry:ordered) {
            const auto id=key(entry.id);
            const auto text=entry.subject+' '+entry.author;
            if (!ignored.isEmpty() && text.contains(ignored,Qt::CaseInsensitive)) continue;
            if (!filter.isEmpty() && !text.contains(filter,Qt::CaseInsensitive) &&
                !cache->body(id).value_or(QString{}).contains(filter,Qt::CaseInsensitive)) continue;
            QTreeWidgetItem *under=nullptr;
            for (auto it=entry.references.crbegin();it!=entry.references.crend();++it) {
                under=byId.value(*it);
                if (under) break;
            }
            auto *row=new QTreeWidgetItem({(favorites->contains(id) ? "★ " : "")+entry.subject,entry.author,entry.date});
            row->setData(0,Qt::UserRole,QVariant::fromValue(entry.number));
            row->setData(0,Qt::UserRole+1,id);
            if (!selectedKey.isEmpty() && id == selectedKey) restore = row;
            row->setData(0,Qt::UserRole+2,entry.id);
            auto font=row->font(0);
            font.setBold(!readIds->contains(id));
            row->setFont(0,font);
            if (under) under->addChild(row);
            else threads->addTopLevelItem(row);
            if (!entry.id.isEmpty() && !byId.contains(entry.id)) byId.insert(entry.id,row);
        }
        threads->expandToDepth(1);
        if (restore) threads->setCurrentItem(restore);
    };
    auto *searchDelay=new QTimer(this);
    searchDelay->setInterval(180);
    searchDelay->setSingleShot(true);
    connect(articleSearch,&QLineEdit::textChanged,this,[searchDelay] { searchDelay->start(); });
    connect(searchDelay,&QTimer::timeout,this,refreshRows);

    const auto start=[=,this](QByteArray user,QByteArray password) {
        const auto p=directory->selected();
        if (!usableEndpoint(p) || !client.start(p.host,p.port,p.tls,std::move(user),std::move(password))) {
            status->setText("Select a TLS server and disconnect any previous session first.");
            return;
        }
        *connectedEndpoint=p;
        *server=endpoint();
        activeGroup->clear();
        available->clear();
        rows->clear();
        refreshGroups(); refreshRows();
        clearAttachment(); body->clear(); preview->clear(); scripture->setEnabled(false);
    };
    const auto savedServer = QSettings().value("fellowship/usenet-selected").toMap();
    directory->selectEndpoint(savedServer.value("host").toString(), savedServer.value("port").toInt(),
                              savedServer.value("tls").toBool());
    *server=endpoint();
    restoreGroupField();
    refreshGroups();
    const auto providerChanged=[=,this] {
        const auto p=directory->selected();
        connectButton->setEnabled(usableEndpoint(p));
        refreshSuggestions();
        if (!client.isOffline()) return;
        if (*server!=endpoint()) {
            *server=endpoint();
            restoreGroupField();
            activeGroup->clear();
            available->clear();
            rows->clear();
            refreshGroups();
            refreshRows();
            clearAttachment();
            body->clear();
        }
        if (usableEndpoint(p))
            QSettings().setValue("fellowship/usenet-selected", QVariantMap{{"host",p.host},{"port",p.port},{"tls",p.tls}});
        if (!p.notes.isEmpty()) status->setText(p.notes);
    };
    connect(directory->selector(),&QComboBox::currentIndexChanged,this,providerChanged);
    providerChanged();
    connect(connectButton,&QPushButton::clicked,this,[=] { start({},{}); });
    auto *auth=menu->addAction("Connect with TLS login…");
    connect(auth,&QAction::triggered,this,[=] {
        if (!directory->selected().tls) return;
        bool ok=false;
        const auto user=QInputDialog::getText(this,"Usenet login","Username",QLineEdit::Normal,{},&ok);
        if (!ok || user.isEmpty()) return;
        auto password=QInputDialog::getText(this,"Usenet login","Session password",QLineEdit::Password,{},&ok);
        if (ok && !password.isEmpty()) start(user.toUtf8(),password.toUtf8());
        password.fill(QChar(0));
    });
    connect(disconnectButton,&QPushButton::clicked,&client,&NntpClient::stop);
    connect(loadGroups, &QPushButton::clicked, this, [=, this] {
        const auto filter = groupName->text().trimmed();
        if (!client.listGroups(filter))
            status->setText("Enter an exact group or a prefix followed by *, for example christnet.*.");
    });
    const auto chooseGroup=[=,this] {
        const auto name=groupName->text().trimmed();
        if (!NntpClient::validGroup(name)) {
            status->setText(tr("Enter a valid newsgroup name or choose a group from the list."));
            return;
        }
        if (client.isOffline()) *server=endpoint();
        if (server->isEmpty() || (!client.isIdle() && !client.isOffline())) return;
        *activeGroup=name;
        *requestedGroup=name;
        QSettings().setValue(lastGroupKey(), name);
        *rows=cache->headers(groupKey(name));
        refreshRows();
        clearAttachment(); body->clear(); preview->clear(); scripture->setEnabled(false);
        if (client.isOffline()) {
            const auto stamp=cache->lastRefresh(groupKey(name));
            status->setText(stamp.isEmpty() ? "No saved overview for this group." : "Offline overview • "+stamp);
        } else client.selectGroup(name);
    };
    loadGroup->setEnabled(true);
    connect(pageSize, &QSpinBox::valueChanged, this, [this](int size) {
        client.setOverviewPageSize(size);
        QSettings().setValue("fellowship/usenet-page-size", size);
    });
    auto loadedLow = std::make_shared<quint64>(0);
    auto loadedHigh = std::make_shared<quint64>(0);
    connect(older, &QPushButton::clicked, this, [=, this] {
        if (!*loadedLow || *loadedLow <= client.groupLow()) return;
        const auto last = *loadedLow - 1;
        const auto first = last > quint64(client.overviewPageSize()) ? last - quint64(client.overviewPageSize()) + 1 : client.groupLow();
        if (!client.requestOverview(qMax(first, client.groupLow()), last))
            status->setText("Older articles could not be requested.");
    });
    connect(newer, &QPushButton::clicked, this, [=, this] {
        if (!*loadedHigh || *loadedHigh >= client.groupHigh()) return;
        const auto first = *loadedHigh + 1;
        if (!client.requestOverview(first, qMin(client.groupHigh(), first + quint64(client.overviewPageSize()) - 1)))
            status->setText("Newer articles could not be requested.");
    });
    connect(loadGroup,&QPushButton::clicked,this,chooseGroup);
    connect(groupName,&QLineEdit::returnPressed,this,chooseGroup);
    connect(groups, &QListWidget::itemClicked, this, [=](QListWidgetItem *item) {
        if (item) groupName->setText(item->text());
    });
    connect(groups,&QListWidget::itemActivated,this,[=](QListWidgetItem *item) {
        groupName->setText(item->text());
        chooseGroup();
    });
    auto setSubscribed=[=,this](bool subscribed) {
        if (client.isOffline() && *server!=endpoint()) {
            *server=endpoint();
            available->clear();
        }
        const auto name=groupName->text().trimmed();
        if (server->isEmpty() || !NntpClient::validGroup(name)) return;
        auto names=QSettings().value(subscriptions()).toStringList();
        names.removeAll(name);
        if (subscribed) names.prepend(name);
        QSettings().setValue(subscriptions(),names.mid(0,150));
        refreshGroups();
    };
    connect(subscription, &QPushButton::clicked, this, [=] {
        setSubscribed(!savedGroups().contains(groupName->text().trimmed()));
    });
    connect(menu->addAction("Subscribe to current group"),&QAction::triggered,this,[=] { setSubscribed(true); });
    connect(menu->addAction("Unsubscribe from current group"),&QAction::triggered,this,[=] { setSubscribed(false); });
    connect(menu->addAction("Edit local subject or author filter…"),&QAction::triggered,this,[=] {
        bool ok=false;
        const auto term=QInputDialog::getText(this,"Local hide filter","Hide subject or author containing this text. Blank disables the filter.",
            QLineEdit::Normal,QSettings().value("fellowship/usenet-hide").toString(),&ok);
        if (!ok) return;
        QSettings().setValue("fellowship/usenet-hide",term.trimmed().left(160));
        refreshRows();
    });
    connect(menu->addAction("Toggle article favorite"),&QAction::triggered,this,[=] {
        const auto *row=selectedItem();
        if (!row) return;
        const auto id=row->data(0,Qt::UserRole+1).toString();
        if (id.isEmpty()) return;
        if (!favorites->removeAll(id)) favorites->prepend(id);
        *favorites=favorites->mid(0,1500);
        QSettings().setValue("fellowship/usenet-favorites",*favorites);
        refreshRows();
    });
    const auto compose=[=,this](bool reply) {
        if (!client.isOffline() && !client.isIdle()) return;
        const auto *selected=selectedItem();
        const auto parentId=reply && selected ? selected->data(0,Qt::UserRole+2).toString() : QString{};
        if (reply && parentId.isEmpty()) return;
        const auto draftKey="fellowship/usenet-draft/"+hash(*server);
        const auto draft=QSettings().value(draftKey).toMap();
        QDialog dialog(this);
        dialog.setWindowTitle(reply ? "Reply to Usenet article" : "Compose Usenet article");
        auto *layout=new QFormLayout(&dialog);
        auto *destination=new QLabel(*server);
        destination->setTextFormat(Qt::PlainText);
        layout->addRow("Server",destination);
        auto *group=new QLineEdit(reply ? *activeGroup : draft.value("group",*activeGroup).toString());
        group->setMaxLength(200);
        layout->addRow("Newsgroup",group);
        auto *author=new QLineEdit(draft.value("author").toString());
        author->setMaxLength(350);
        layout->addRow("From email",author);
        auto *subject=new QLineEdit(reply ? "Re: "+selected->text(0).remove(QString("★ ")) : draft.value("subject").toString());
        subject->setMaxLength(350);
        layout->addRow("Subject",subject);
        auto *text=new QPlainTextEdit;
        const auto quote=reply ? cache->body(selected->data(0,Qt::UserRole+1).toString()).value_or(QString{}).left(8192) : QString{};
        const auto referenceId=reply ? parentId : draft.value("reference").toString();
        text->setPlainText(reply ? (quote.isEmpty() ? QString{} : "> "+QString(quote).replace("\n","\n> ")+"\n\n")
                                 : draft.value("body").toString());
        layout->addRow("Plain text",text);
        auto *buttons=new QDialogButtonBox(QDialogButtonBox::Close);
        auto *save=buttons->addButton("Save draft",QDialogButtonBox::ActionRole);
        auto *post=buttons->addButton("Review and post…",QDialogButtonBox::ActionRole);
        auto *insert=buttons->addButton("Insert Scripture preview",QDialogButtonBox::ActionRole);
        insert->setEnabled(reference->chapter>0 && !preview->text().isEmpty());
        layout->addRow(buttons);
        post->setEnabled(client.canPost());
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        connect(insert,&QPushButton::clicked,&dialog,[=] {
            const auto citation=QString("%1 %2:%3 (WEB)").arg(reference->book).arg(reference->chapter).arg(reference->firstVerse);
            text->insertPlainText(preview->text()+" — "+citation);
        });
        const auto saveDraft=[=] {
            if (text->toPlainText().toUtf8().size()>64*1024) return false;
            QSettings().setValue(draftKey,QVariantMap{{"group",group->text()},{"author",author->text()},
                {"subject",subject->text()},{"body",text->toPlainText()},{"reference",referenceId}});
            return true;
        };
        connect(save,&QPushButton::clicked,&dialog,[&] {
            if (saveDraft()) dialog.accept();
            else QMessageBox::warning(&dialog,"Usenet draft","Drafts are limited to 64 KiB.");
        });
        connect(post,&QPushButton::clicked,&dialog,[&,this] {
            if (!NntpClient::validPost(group->text(),author->text(),subject->text(),text->toPlainText(),referenceId)) {
                QMessageBox::warning(&dialog,"Usenet posting","Check the group, email, ASCII subject and plain-text line lengths.");
                return;
            }
            QMessageBox confirm(QMessageBox::Question,"Confirm Usenet post",
                QString("Server: %1\nNewsgroup: %2\nSubject: %3\n\nPost this article?").arg(*server,group->text(),subject->text()),
                QMessageBox::Yes|QMessageBox::No,&dialog);
            confirm.setTextFormat(Qt::PlainText);
            confirm.setDefaultButton(QMessageBox::No);
            if (confirm.exec()!=QMessageBox::Yes || !saveDraft()) return;
            if (client.post(group->text(),author->text(),subject->text(),text->toPlainText(),referenceId)) dialog.accept();
        });
        dialog.resize(560,390);
        dialog.exec();
    };
    connect(menu->addAction("Compose article…"),&QAction::triggered,this,[=] { compose(false); });
    connect(menu->addAction("Reply to selected article…"),&QAction::triggered,this,[=] { compose(true); });
    connect(&client,&NntpClient::postResult,this,[=](bool accepted) {
        if (accepted) QSettings().remove("fellowship/usenet-draft/"+hash(*server));
    });
    connect(&client,&NntpClient::status,this,[=,this](const QString &message,bool ready) {
        status->setText(message);
        loadGroups->setEnabled(ready);
        loadGroup->setEnabled(ready || client.isOffline());
        open->setEnabled((ready || client.isOffline()) && selectedItem());
    });
    connect(&client,&NntpClient::groups,this,[=](const QStringList &names) { *available=names; refreshGroups(); });
    connect(&client, &NntpClient::groupRange, this, [=](const QString &, quint64 low, quint64 high, quint64 count) {
        *loadedLow = 0;
        *loadedHigh = 0;
        if (count > quint64(client.overviewPageSize()))
            status->setText(QString("Group articles %1–%2. Showing the newest page of %3. Use Older articles for the rest.")
                                .arg(low).arg(high).arg(client.overviewPageSize()));
    });
    connect(&client,&NntpClient::headers,this,[=](const QList<NewsHeader> &entries) {
        auto merged = *rows;
        for (const auto &entry : entries) {
            bool found = false;
            for (auto &existing : merged) if (existing.number == entry.number) { existing = entry; found = true; break; }
            if (!found) merged.append(entry);
            if (!*loadedLow || entry.number < *loadedLow) *loadedLow = entry.number;
            if (entry.number > *loadedHigh) *loadedHigh = entry.number;
        }
        cache->setHeaders(groupKey(*requestedGroup), merged);
        *rows = merged;
        older->setEnabled(client.groupLow() && *loadedLow > client.groupLow());
        newer->setEnabled(client.groupHigh() && *loadedHigh < client.groupHigh());
        if (client.groupCount() > quint64(merged.size()))
            status->setText(QString("Loaded %1 of %2 article headers. Older or newer pages remain available.")
                                .arg(merged.size()).arg(client.groupCount()));
        refreshRows();
    });
    const auto showArticle=[=,&engine](quint64 number,const QString &text) {
        body->setPlainText(text);
        preview->setText(localScripturePreview(engine,text,*reference).left(600));
        scripture->setEnabled(reference->chapter>0);
        if (pending->isEmpty()) return;
        readIds->removeAll(*pending);
        readIds->prepend(*pending);
        *readIds=readIds->mid(0,1500);
        QSettings().setValue("fellowship/usenet-read",*readIds);
        auto *row=selectedItem();
        if (row && row->data(0,Qt::UserRole).toULongLong()==number) {
            auto font=row->font(0);
            font.setBold(false);
            row->setFont(0,font);
        }
    };
    const auto openArticle=[=,this] {
        auto *row=selectedItem();
        if (!row || (!client.isIdle() && !client.isOffline())) return;
        const auto number=row->data(0,Qt::UserRole).toULongLong();
        const auto id=row->data(0,Qt::UserRole+1).toString();
        clearAttachment();
        *pending=id;
        const auto messageId=row->data(0,Qt::UserRole+2).toString();
        *pendingSource=QString("%1 • %2 • %3 • %4")
            .arg(*server,*activeGroup,messageId,row->text(0).left(160));
        *rawArticle = cache->rawArticle(id);
        if (!rawArticle->isEmpty()) {
            attachmentAction->setEnabled(true);
            showArticle(number, "[Cached article with a possible attachment. Use News actions to review it.]");
            return;
        }
        if (const auto saved=cache->body(id)) {
            showArticle(number,*saved);
            return;
        }
        if (client.currentGroup()!=*activeGroup || !client.readArticle(number,row->data(0,Qt::UserRole+2).toString())) {
            status->setText("This article body is unavailable offline.");
            pendingSource->clear();
            body->clear(); preview->clear(); scripture->setEnabled(false);
            *reference={};
            return;
        }
        body->clear(); preview->clear(); scripture->setEnabled(false);
    };
    connect(menu->addAction("Mark selected article unread"), &QAction::triggered, this, [=] {
        auto *row = selectedItem();
        if (!row) return;
        const auto id = row->data(0, Qt::UserRole + 1).toString();
        if (id.isEmpty()) return;
        readIds->removeAll(id);
        QSettings().setValue("fellowship/usenet-read", *readIds);
        auto font = row->font(0);
        font.setBold(true);
        row->setFont(0, font);
    });
    connect(open,&QPushButton::clicked,this,openArticle);
    connect(threads,&QTreeWidget::currentItemChanged,this,[=,this] {
        open->setEnabled(selectedItem() && (client.isIdle() || client.isOffline()));
    });
    connect(threads,&QTreeWidget::itemActivated,this,openArticle);
    connect(&client,&NntpClient::rawArticle,this,[=](quint64,const QByteArray &raw) {
        const auto boundary=raw.indexOf("\n\n");
        if (boundary<0 || pendingSource->isEmpty()) return;
        const auto headers=raw.left(boundary).toLower();
        const bool candidate=headers.contains("content-disposition:") || headers.contains("multipart/") ||
            raw.mid(boundary+2,8)=="=ybegin ";
        if (candidate) {
            *rawArticle=raw;
            cache->setRawArticle(*pending, raw);
            attachmentAction->setEnabled(true);
        }
    });
    connect(&client,&NntpClient::article,this,[=](quint64 number,const QString &text) {
        if (rawArticle->isEmpty()) cache->setBody(*pending,text);
        showArticle(number,rawArticle->isEmpty() ? text : "[This article contains a possible attachment. Use News actions to review it.]");
    });
    connect(menu->addAction("Queue streamed attachment…"),&QAction::triggered,this,[=,this] {
        const auto *row=selectedItem();
        if (!row || !queueNewsArticle) return;
        const auto serverEntry=client.isOffline() ? directory->selected() : *connectedEndpoint;
        const auto scope=serverEntry.host.toLower()+':'+QString::number(serverEntry.port);
        const auto id=row->data(0,Qt::UserRole+2).toString();
        const auto subject=row->text(0);
        const auto group=*activeGroup;
        if (!serverEntry.tls || *server!=scope || !NntpClient::validMessageId(id) || group.isEmpty()) {
            QMessageBox::information(this,"Streamed Usenet attachment","Select an article from a configured TLS server first.");
            return;
        }
        bool accepted=false;
        const auto selection=QInputDialog::getInt(this,"Streamed attachment","Attachment number (1 for single-attachment articles)",
                                                   1,1,32,1,&accepted);
        if (!accepted) return;
        QMessageBox confirm(QMessageBox::Question,"Queue streamed Usenet acquisition",
            QString("Server: %1\nGroup: %2\nArticle: %3\n\nQueue this article for attachment retrieval? Use Start in Downloads to authorize the connection.")
                .arg(scope,group,id),QMessageBox::Yes|QMessageBox::No,this);
        confirm.setTextFormat(Qt::PlainText);
        confirm.setDefaultButton(QMessageBox::No);
        if (confirm.exec()==QMessageBox::Yes && !queueNewsArticle(serverEntry.host,serverEntry.port,group,id,subject,selection-1))
            QMessageBox::warning(this,"Usenet acquisition","Could not queue this article.");
    });
    connect(menu->addAction("Open related Connections"),&QAction::triggered,this,[=,this] {
        if (openConnections && scripture->isEnabled() && reference->chapter) openConnections(*reference);
    });
    connect(menu->addAction("Save article or selection with Scripture…"),&QAction::triggered,this,[=,this] {
        if (!saveQuotation || !scripture->isEnabled() || !reference->chapter ||
            pendingSource->isEmpty() || pending->isEmpty()) return;
        const auto quote=body->textCursor().hasSelection() ? body->textCursor().selectedText() : body->toPlainText();
        if (quote.isEmpty()) return;
        const auto excerpt=quote.left(32*1024);
        saveQuotation(*reference,"Usenet community commentary • "+*pendingSource+'\n'+excerpt,
                      "usenet:"+hash(*pending+'\n'+excerpt));
    });
    connect(scripture,&QPushButton::clicked,this,[=,this] {
        if (openPassage && reference->chapter) openPassage("engwebp",*reference);
    });
}
