#ifdef TESTAMENT_XMPP
#include "xmppworkspace.h"
#include <memory>
#endif
#include <QJsonObject>
#include "communitydirectory.h"
#include "fellowshipworkspace.h"
#include "xdccdirectory.h"
#include "endpointdirectory.h"
#include "feedworkspace.h"
#include "newsworkspace.h"
#include "nntpclient.h"
#ifdef TESTAMENT_XMPP
#include "xmppsession.h"
#endif
#include <QTabWidget>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QCryptographicHash>
#include <QSettings>
#include <QUuid>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QTimer>
#include <QGridLayout>
#include <QInputDialog>
#include <QMenu>
#include <QToolButton>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSplitter>

QString detectScriptureReference(ScriptureEngine &engine,const QString &message) {
    static const QRegularExpression syntax(
        R"((?:^|[^\p{L}\d])((?:[1-3]\s*)?[\p{L}]+\.?\s*(?:[\p{L}]+\.?\s*){0,3}\s+[1-9]\d{0,2}(?::\d{1,3}[a-z]?(?:\s*[–-]\s*\d{1,3}[a-z]?)?)?))");
    auto matches=syntax.globalMatch(message.left(1024));
    while (matches.hasNext()) {
        auto candidate=matches.next().captured(1);
        while (!candidate.isEmpty()) {
            if (engine.reference(candidate).chapter) return candidate;
            const int space=candidate.indexOf(' ');
            if (space<0) break;
            candidate=candidate.mid(space+1).trimmed();
        }
    }
    return {};
}

QString localScripturePreview(ScriptureEngine &engine, const QString &text, ScriptureReference &reference) {
    reference = engine.reference(detectScriptureReference(engine,text));
    if (reference.chapter) {
        const auto chapter = engine.readChapter("engwebp",{reference.book,{}, {},0,reference.chapter});
        for (const auto &verse : chapter)
            if (reference.firstVerse.isEmpty() || verse.first == reference.firstVerse)
                return verse.second;
    }
    reference = {};
    return {};
}

namespace {
IrcConnectOptions ircOptions(const NetworkEntry &p) {
    IrcConnectOptions options;
    options.host = p.host; options.port = p.port; options.tls = p.tls;
    options.nickname = p.nickname; options.username = p.username; options.realName = p.realName;
    options.alternateNicknames = p.alternateNicknames;
    options.alternateServers = parseAlternateEndpoints(p.alternates, p.port);
    return options;
}
}

FellowshipWorkspace::FellowshipWorkspace(ScriptureEngine &database,QWidget *parent)
    : FellowshipWorkspace(database, parent, true, "primary") {}

FellowshipWorkspace::FellowshipWorkspace(ScriptureEngine &database, QWidget *parent, bool primary, const QString &sessionId)
    : QWidget(parent),engine(database),client(this),sessionKey("irc/sessions/" + sessionId) {
    const auto savedIgnores = QSettings().value("irc/ignored").toStringList();
    for (const auto &nick : savedIgnores.mid(0, 500))
        if (!nick.isEmpty()) ignored.insert(nick);
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0,0,0,0);
    auto *irc = new QWidget;
    if (!primary) outer->addWidget(irc);
    if (primary) {
        auto *tabs = new QTabWidget;
        connectionStatus = new QLabel;
        connectionStatus->setTextFormat(Qt::PlainText);
        connectionStatus->setWordWrap(true);
        outer->addWidget(connectionStatus);
        outer->addWidget(tabs, 1);
        summaryTimer = new QTimer(this);
        summaryTimer->setInterval(3000);
        connect(summaryTimer, &QTimer::timeout, this, &FellowshipWorkspace::updateConnectionStatus);
        auto *sessions = new QTabWidget;
        sessions->setAccessibleName("IRC connections");
        sessions->setDocumentMode(true);
        sessions->setTabsClosable(true);
        sessions->addTab(irc, "Connection 1");
        tabs->addTab(sessions, "IRC");
        auto *add = new QToolButton(sessions);
        add->setText("+");
        add->setAccessibleName("New IRC connection");
        sessions->setCornerWidget(add);
        const auto addSession = [this, sessions, add](const QString &id) {
            auto *session = new FellowshipWorkspace(engine, sessions, false, id);
            session->setProperty("ircSessionId", id);
            session->acceptTransfer = [this](const DccOffer &offer) {
                return acceptTransfer && acceptTransfer(offer);
            };
            session->trackXdcc = [this](const QString &bot, const QString &network, int pack, const QString &name) {
                if (trackXdcc) trackXdcc(bot, network, pack, name);
            };
            session->noteXdccQueue = [this](const QString &bot, const QString &network, const QString &notice) {
                if (noteXdccQueue) noteXdccQueue(bot, network, notice);
            };
            session->openPassage = [this](const QString &edition, const ScriptureReference &ref) {
                if (openPassage) openPassage(edition, ref);
            };
            session->savePassage = [this](const QString &edition, const ScriptureReference &ref) {
                if (savePassage) savePassage(edition, ref);
            };
            session->openConnections = [this](const QString &edition, const ScriptureReference &ref) {
                if (openConnections) openConnections(edition, ref);
            };
            const int index = sessions->addTab(session, "Connection");
            sessions->setCurrentIndex(index);
            add->setEnabled(sessions->count() < 8);
            connect(&session->client, &IrcClient::status, session, [sessions, session](const QString &, bool online) {
                const int tab = sessions->indexOf(session);
                if (tab >= 0) sessions->setTabText(tab, online ? "IRC • Connected" : "IRC • Offline");
            });
        };
        const auto saveSessions = [sessions] {
            QStringList ids;
            for (int index = 1; index < sessions->count(); ++index)
                ids.append(sessions->widget(index)->property("ircSessionId").toString());
            QSettings().setValue("irc/sessionTabs", ids);
        };
        QSet<QString> restored;
        for (const auto &id : QSettings().value("irc/sessionTabs").toStringList().mid(0, 7)) {
            if (!QUuid(id).isNull() && !restored.contains(id)) {
                restored.insert(id);
                addSession(id);
            }
        }
        sessions->setCurrentIndex(0);
        connect(add, &QToolButton::clicked, this, [addSession, saveSessions] {
            addSession(QUuid::createUuid().toString(QUuid::WithoutBraces));
            saveSessions();
        });
        connect(sessions, &QTabWidget::currentChanged, this, [sessions](int index) {
            if (auto *pane = sessions->widget(index))
                if (auto *directory = pane->findChild<QWidget *>("ircEndpointDirectory"))
                    static_cast<EndpointDirectory *>(directory)->reloadLocalEntries();
        });
        connect(sessions, &QTabWidget::tabCloseRequested, this, [sessions, add, saveSessions](int index) {
            if (index <= 0) return;
            auto *session = sessions->widget(index);
            sessions->removeTab(index);
            QSettings().remove("irc/sessions/" + session->property("ircSessionId").toString());
            saveSessions();
            session->deleteLater();
            add->setEnabled(true);
        });
        auto *feeds = new FeedWorkspace(engine,tabs);
    
        feeds->queueEnclosure=[this](const QUrl &url) { if (queueEnclosure) queueEnclosure(url); };
        feeds->openPassage = [this](const QString &id,const ScriptureReference &ref) {
            if (openPassage) openPassage(id,ref);
        };
        feeds->savePassage = [this](const QString &id,const ScriptureReference &ref) {
            if (savePassage) savePassage(id,ref);
        };
        auto *news = new NewsWorkspace(engine,tabs);
        tabs->addTab(news,"Usenet");
        tabs->addTab(feeds,"RSS and Atom");
#ifdef TESTAMENT_XMPP
        const int xmppIndex = tabs->count();
        tabs->setProperty("xmppTabIndex", xmppIndex);
        tabs->addTab(createXmppWorkspace(tabs, [tabs, xmppIndex] {
            if (tabs->currentIndex() == xmppIndex && tabs->isVisible()) return;
            const int unread = qMin(tabs->property("unreadXmpp").toInt() + 1, 999);
            tabs->setProperty("unreadXmpp", unread);
            tabs->setTabText(xmppIndex, QString("XMPP (%1)").arg(unread));
        }, [this](const QString &name,const QByteArray &bytes) {
            return queueXmppAttachment && queueXmppAttachment(name,bytes);
        }), "XMPP");
        connect(tabs, &QTabWidget::currentChanged, this, [tabs, xmppIndex](int selected) {
            if (selected != xmppIndex) return;
            tabs->setProperty("unreadXmpp", 0);
            tabs->setTabText(xmppIndex, "XMPP");
        });
#else
        auto *xmpp=new QLabel("XMPP is unavailable. QXmpp or libstrophe development support is required.");
        xmpp->setWordWrap(true);
        xmpp->setAlignment(Qt::AlignCenter);
        tabs->addTab(xmpp,"XMPP");
#endif
        news->openPassage = feeds->openPassage;
        news->openConnections=[this](const ScriptureReference &ref) {
            if (openConnections) openConnections("engwebp",ref);
        };
        news->saveQuotation=[this](const ScriptureReference &ref,const QString &text,const QString &key) {
            if (saveNewsQuotation) saveNewsQuotation(ref,text,key);
        };
        news->queueNewsArticle=[this](const QString &host,int port,const QString &group,const QString &id,const QString &subject,int selection) {
            return queueNewsArticle && queueNewsArticle(host,port,group,id,subject,selection);
        };
        news->queueAttachment=[this](const QString &source,const NewsAttachment &attachment) {
            return queueNewsAttachment && queueNewsAttachment(source,attachment);
        };
    }
    auto *layout=new QVBoxLayout(irc);
    layout->setContentsMargins(0,0,0,0);
    status=new QLabel("Offline • choose an IRC network to connect");
    status->setWordWrap(true);status->setTextFormat(Qt::PlainText);
    auto *bar=new QHBoxLayout;
    bar->addWidget(status,1);
    auto *exchange=new QToolButton;
    exchange->setText("Exchange");
    auto *menu=new QMenu(exchange);
    exchange->setMenu(menu);
    exchange->setPopupMode(QToolButton::InstantPopup);
    bar->addWidget(exchange);
    layout->addLayout(bar);
    auto *review=menu->addAction("Review DCC offer…");
    review->setEnabled(false);
    auto *offer=new QObject(this);
    connect(&client,&IrcClient::dccOffer,this,[=](const QString &sender,const QString &text) {
        const auto parsed=parseDccSend(text);
        if (!allowedDccEndpoint(parsed.address) || sender.isEmpty()) return;
        offer->setProperty("sender",sender.left(100));
        offer->setProperty("body",text);
        review->setEnabled(true);
        exchange->setText("DCC offer");
    });
    connect(&client,&IrcClient::status,this,[=](const QString &,bool online) {
        if (online) return;
        offer->setProperty("body",QVariant{});
        review->setEnabled(false);
        exchange->setText("Exchange");
    });
    connect(review,&QAction::triggered,this,[=] {
        auto entry=parseDccSend(offer->property("body").toString());
        entry.sender=offer->property("sender").toString();
        entry.network=offer->property("network").toString();
        if (!allowedDccEndpoint(entry.address) || !client.ready()) return;
        const auto description=QString("Sender: %1\nIRC connection: %2\nFile: %3\nSize: %4 bytes\nEndpoint: %5:%6\n\n"
                                      "DCC is unencrypted. Destination: private Downloads staging.")
            .arg(entry.sender,entry.network,entry.name)
            .arg(entry.size).arg(entry.address.toString()).arg(entry.port);
        QMessageBox box(QMessageBox::Question,"Accept DCC file?",description,QMessageBox::Yes|QMessageBox::No,this);
        box.setTextFormat(Qt::PlainText);
        box.setDefaultButton(QMessageBox::No);
        const auto accepted=box.exec()==QMessageBox::Yes;
        if (accepted && client.ready() && acceptTransfer) acceptTransfer(entry);
        offer->setProperty("body",QVariant{});
        review->setEnabled(false);
        exchange->setText("Exchange");
    });
    auto *bots=menu->addAction("Edit XDCC resource bots…");
    connect(bots,&QAction::triggered,this,[this,offer] {
        const auto network=offer->property("network").toString();
        if (network.isEmpty()) QMessageBox::information(this,"XDCC directory","Select and connect to an IRC network first.");
        else editXdccBots(this,network);
    });
    connect(&client,&IrcClient::privateNotice,this,[this,offer](const QString &bot,const QString &notice) {
        if (noteXdccQueue) noteXdccQueue(bot,offer->property("network").toString(),notice);
    });
    for (const auto &operation : QStringList{"LIST","SEND","CANCEL","PACK LIST"}) {
        auto *action=menu->addAction(operation=="PACK LIST" ? "Import and search pack list…" : "XDCC "+operation+"…");
        connect(action,&QAction::triggered,this,[this,operation,offer] {
            const bool imported=operation=="PACK LIST";
            if (!imported && !client.ready()) return;
            XdccPack pack;
            if (imported) {
                pack=chooseXdccPack(this);
                if (!pack.number || !client.ready()) return;
            }
            const auto network=offer->property("network").toString();
            const auto bot=chooseXdccBot(this,network);
            if (bot.isEmpty()) return;
            const auto command=imported ? QString("SEND") : operation;
            if (command=="SEND" && !imported) {
                bool ok=false;
                pack.number=QInputDialog::getInt(this,"XDCC","Pack number",1,1,999999,1,&ok);
                if (!ok) return;
                pack.filename=QInputDialog::getText(this,"Track XDCC request",
                    "Expected filename (optional; exact match required to associate an offer)",QLineEdit::Normal,{},&ok).left(100);
                if (!ok) return;
            }
            const auto text="XDCC "+command+(pack.number ? " #"+QString::number(pack.number) : QString{});
            if (QMessageBox::question(this,"Send XDCC command",QString("Send %1 to %2?").arg(text,bot),
                    QMessageBox::Yes|QMessageBox::No,QMessageBox::No)==QMessageBox::Yes &&
                network==offer->property("network").toString() && client.submit({},"/msg "+bot+" "+text) &&
                trackXdcc && command!="LIST")
                trackXdcc(bot,network,command=="CANCEL" ? -1 : pack.number,pack.filename);
        });
    }
    auto *panels=new QSplitter;
    layout->addWidget(panels,1);
    auto *left=new QWidget;auto *leftArea=new QVBoxLayout(left);leftArea->setContentsMargins(0,0,0,0);
    auto *directory=new EndpointDirectory("fellowship/directory",true,left);
    directory->setObjectName("ircEndpointDirectory");
    auto *connection=new QHBoxLayout;
    auto *nickname=new QLineEdit;
    nickname->setPlaceholderText("Nickname");
    nickname->setAccessibleName("IRC nickname");
    nickname->setMaxLength(100);
    auto *start=new QPushButton("Connect");
    auto *stop=new QPushButton("Disconnect");
    auto *options=new QToolButton;
    options->setText("Options");
    options->setPopupMode(QToolButton::InstantPopup);
    auto *connectionMenu=new QMenu(options);
    options->setMenu(connectionMenu);
    auto *authenticate=connectionMenu->addAction("Connect with account or password…");
    auto *connectionLog=connectionMenu->addAction("Connection log…");
    connect(connectionLog,&QAction::triggered,this,&FellowshipWorkspace::showConnectionLog);
    auto *copyLog=connectionMenu->addAction("Copy connection log");
    connect(copyLog,&QAction::triggered,this,[this] {
        QApplication::clipboard()->setText(client.diagnosticReport());
        status->setText("Connection log copied. Passwords, authentication and message text are redacted.");
    });
    auto *browse = connectionMenu->addAction("Discover channels…");
    browse->setEnabled(false);
    auto *channelList = new QDialog(this);
    channelList->setWindowTitle("IRC channels");
    channelList->resize(500, 420);
    auto *channelLayout = new QVBoxLayout(channelList);
    auto *listStatus = new QLabel(channelList);
    listStatus->setTextFormat(Qt::PlainText);
    channelLayout->addWidget(listStatus);
    auto *discovered = new QListWidget;
    discovered->setAccessibleName("Discovered IRC channels");
    channelLayout->addWidget(discovered);
    auto *channelButtons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto *joinDiscovered = channelButtons->addButton("Join selected", QDialogButtonBox::ActionRole);
    joinDiscovered->setEnabled(false);
    channelLayout->addWidget(channelButtons);
    auto *listing = new QTimer(channelList);
    listing->setSingleShot(true);
    listing->setInterval(20000);
    connect(channelButtons, &QDialogButtonBox::rejected, channelList, &QDialog::reject);
    connect(discovered, &QListWidget::currentRowChanged, this, [joinDiscovered](int row) {
        joinDiscovered->setEnabled(row >= 0);
    });
    connect(joinDiscovered, &QPushButton::clicked, this, [this, discovered, channelList] {
        const auto *selected = discovered->currentItem();
        if (selected && client.submit({}, "/join " + selected->data(Qt::UserRole).toString())) channelList->accept();
    });
    connect(browse, &QAction::triggered, this, [this, discovered, listStatus, listing, channelList] {
        if (!listing->isActive()) {
            if (!client.submit({}, "/list")) return;
            discovered->clear();
            listStatus->setText("Requesting channels…");
            listing->start();
        }
        channelList->show();
        channelList->raise();
    });
    connect(listing, &QTimer::timeout, this, [listStatus] { listStatus->setText("Channel listing timed out."); });
    connect(&client, &IrcClient::status, this, [browse, discovered, listing, listStatus](const QString &, bool online) {
        browse->setEnabled(online);
        if (online) return;
        listing->stop();
        discovered->clear();
        listStatus->setText("Disconnected.");
    });
    connect(&client, &IrcClient::event, this, [listing, discovered, listStatus](const QString &verb, const QString &, const QStringList &data) {
        if (!listing->isActive()) return;
        if (verb == "323") {
            listing->stop();
            listStatus->setText(QString("%1 channels shown (up to 500).").arg(discovered->count()));
        } else if (verb == "322" && discovered->count() < 500) {
            static const QRegularExpression channel(R"(^[#&][^\s,]{1,99}$)");
            const auto name = data.value(1);
            if (!channel.match(name).hasMatch()) return;
            auto *item = new QListWidgetItem(name + "  " + data.value(2).left(8) + "  " + data.value(3).left(180), discovered);
            item->setData(Qt::UserRole, name);
        }
    });
    retry = new QTimer(this);
    retry->setSingleShot(true);
    connect(retry, &QTimer::timeout, this, [this] {
        if (reconnectAllowed && !client.active() && QSettings().value("irc/reconnect", false).toBool() &&
            client.start(reconnectOptions))
            addMessage("Status",{},"Reconnecting",false);
    });
    auto *autoConnect = connectionMenu->addAction("Reconnect automatically over TLS");
    autoConnect->setCheckable(true);
    autoConnect->setChecked(QSettings().value("irc/reconnect", false).toBool());
    connect(autoConnect, &QAction::toggled, this, [this](bool enabled) {
        QSettings().setValue("irc/reconnect", enabled);
        if (!enabled) retry->stop();
    });
    connect(connectionMenu->addAction("Reconnect timing…"), &QAction::triggered, this, [this] {
        bool accepted = false;
        const auto value = QInputDialog::getInt(this, "IRC reconnect", "Initial delay in seconds",
            QSettings().value("irc/reconnectDelay", 5).toInt(), 2, 60, 1, &accepted);
        if (accepted) QSettings().setValue("irc/reconnectDelay", value);
    });
    auto *alerts = connectionMenu->addAction("Alert when a private message arrives in the background");
    alerts->setCheckable(true);
    alerts->setChecked(QSettings().value("irc/privateAlerts", false).toBool());
    connect(alerts, &QAction::toggled, this, [](bool value) { QSettings().setValue("irc/privateAlerts", value); });
    auto *restore = connectionMenu->addAction("Rejoin saved channels when connected");
    restore->setCheckable(true);
    restore->setChecked(QSettings().value("irc/rejoin", false).toBool());
    connect(restore, &QAction::toggled, this, [](bool value) { QSettings().setValue("irc/rejoin", value); });
    auto *joinChannel = connectionMenu->addAction("Join channel…");
    joinChannel->setEnabled(false);
    connect(&client, &IrcClient::status, joinChannel, [joinChannel](const QString &, bool online) {
        joinChannel->setEnabled(online);
    });
    connect(joinChannel, &QAction::triggered, this, [this] {
        bool accepted = false;
        const auto channel = QInputDialog::getText(this, tr("Join IRC channel"), tr("Channel name, including # or &"),
            QLineEdit::Normal, {}, &accepted).trimmed();
        if (accepted && !client.submit({}, "/join " + channel))
            status->setText(tr("Check the channel name and make sure IRC is connected."));
    });
    auto *partChannel = connectionMenu->addAction(tr("Leave selected channel"));
    auto *refreshNames = connectionMenu->addAction(tr("Refresh channel participants"));
    connect(connectionMenu, &QMenu::aboutToShow, this, [this, partChannel, refreshNames] {
        const auto room = rooms.constFind(currentRoom());
        const bool joined = client.ready() && room != rooms.cend() && room->joined;
        partChannel->setEnabled(joined);
        refreshNames->setEnabled(joined);
    });
    connect(partChannel, &QAction::triggered, this, [this] {
        if (!client.submit(currentRoom(), "/part")) status->setText(tr("Could not leave the channel."));
    });
    connect(refreshNames, &QAction::triggered, this, [this] {
        if (!client.submit(currentRoom(), "/names")) status->setText(tr("Could not request the participant list."));
    });
    connect(connectionMenu->addAction("Open private conversation…"), &QAction::triggered,
            this, &FellowshipWorkspace::showPrivateConversation);
    auto *logging = connectionMenu->addAction("Keep a local IRC history");
    logging->setCheckable(true);
    logging->setChecked(QSettings().value("irc/logging", true).toBool());
    connect(logging, &QAction::toggled, this, [](bool enabled) { QSettings().setValue("irc/logging", enabled); });
    connect(connectionMenu->addAction("Favorite selected channel"), &QAction::triggered, this, [this] {
        const auto room = currentRoom();
        static const QRegularExpression channelName(R"(^[#&][^\s,\x00-\x1f]{1,100}$)");
        if (!channelName.match(room).hasMatch()) {
            status->setText(tr("Select a joined channel before saving a favorite."));
            return;
        }
        auto favorites = QSettings().value("irc/favorites").toStringList();
        if (!favorites.contains(room)) favorites.append(room);
        QSettings().setValue("irc/favorites", favorites.mid(0, 40));
        status->setText(tr("Saved %1 as a favorite channel.").arg(room));
    });
    connection->addWidget(directory,2);
    connection->addWidget(nickname,1);
    connection->addWidget(start);
    connection->addWidget(stop);
    connection->addWidget(options);
    layout->insertLayout(0,connection);
    auto *suggested=new QComboBox;
    suggested->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    suggested->setAccessibleName("Suggested IRC channels");
    const auto updateSuggestedTooltip = [suggested] {
        suggested->setToolTip(suggested->currentIndex() < 0 ? QStringLiteral("Suggested channels") : suggested->currentText());
    };
    connect(suggested, &QComboBox::currentIndexChanged, this, updateSuggestedTooltip);
    auto *join=new QPushButton("Join");
    auto *channelBar=new QHBoxLayout;
    channelBar->addWidget(suggested,1);
    channelBar->addWidget(join);
    leftArea->addLayout(channelBar);
    const auto update=[=] {
        const auto id=directory->communityId();
        const auto p=directory->selected();
        nickname->setText(p.nickname);
        start->setEnabled(usableEndpoint(p));
        authenticate->setEnabled(usableEndpoint(p) && p.tls);
        suggested->clear();
        static const QRegularExpression channelName(R"(^[#&][^\s,\x00-\x1f]{1,100}$)");
        const auto addChannel=[suggested](const QString &target) {
            if (channelName.match(target).hasMatch() && suggested->findText(target)<0) suggested->addItem(target,target);
        };
        // Channels recorded for the selected network, then channel entries for the same host.
        for (const auto &item : communityEntry(id).value("channels").toArray()) addChannel(item.toString());
        for (const auto &favorite : QSettings().value("irc/favorites").toStringList()) addChannel(favorite);
        for (const auto &value : communityEntries("IRC")) {
            const auto entry=value.toObject();
            const auto host=entry.value("host").toString();
            if ((!host.isEmpty() && host.compare(p.host,Qt::CaseInsensitive)==0) || entry.value("id").toString()==id)
                addChannel(entry.value("target").toString());
        }
        suggested->setPlaceholderText("Channels");
        suggested->setCurrentIndex(-1);
        updateSuggestedTooltip();
    };
    connect(directory->selector(),&QComboBox::currentIndexChanged,this,update);
    update();
    connect(join,&QPushButton::clicked,this,[=,this] {
        const auto target=suggested->currentData().toString();
        if (!target.isEmpty() &&
            offer->property("network").toString()==directory->selected().name+" ("+
                directory->selected().host+":"+QString::number(directory->selected().port)+")")
            client.submit({},"/join "+target);
    });
    channels=new QListWidget;channels->setObjectName("ircConversations");channels->setAccessibleName("IRC conversations");leftArea->addWidget(channels,1);
    panels->addWidget(left);
    auto *middle=new QWidget;auto *center=new QVBoxLayout(middle);center->setContentsMargins(0,0,0,0);
    topic=new QLabel("IRC • /join #channel");
    topic->setWordWrap(true);topic->setTextFormat(Qt::PlainText);center->addWidget(topic);
    history=new QPlainTextEdit;history->setReadOnly(true);history->setAccessibleName("IRC message history");center->addWidget(history,1);
    composer=new QLineEdit;composer->setMaxLength(510);composer->setPlaceholderText("Message or /join #channel");
    center->addWidget(composer);
    auto *actions=new QHBoxLayout;
    send=new QPushButton("Send");send->setEnabled(false);
    auto *clear=new QPushButton("Clear session history");
    actions->addWidget(send);actions->addWidget(clear);center->addLayout(actions);
    panels->addWidget(middle);
    auto *right=new QWidget;auto *side=new QVBoxLayout(right);side->setContentsMargins(0,0,0,0);
    participants=new QPlainTextEdit;participants->setReadOnly(true);
    participants->setPlaceholderText("Channel participants");side->addWidget(participants,1);
    translations=new QComboBox;
    translations->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    translations->setAccessibleName("Chat Scripture translation");side->addWidget(translations);
    preview=new QPlainTextEdit;preview->setReadOnly(true);preview->setPlaceholderText("Select message text to preview a Scripture reference");
    side->addWidget(preview,2);
    auto *tools=new QGridLayout;
    insert=new QPushButton("Insert preview");
    open=new QPushButton("Open Scripture");
    copy=new QPushButton("Copy verse");
    connections=new QPushButton("Connections");
    save=new QPushButton("Save to Study");
    const QList<QPushButton *> buttons{insert,open,copy,connections,save};
    for(int i=0;i<buttons.size();++i) {tools->addWidget(buttons[i],i/2,i%2);buttons[i]->setEnabled(false);}
    side->addLayout(tools);
    panels->addWidget(right);panels->setStretchFactor(1,2);
    panels->setSizes({180,360,215});
    connect(start,&QPushButton::clicked,this,[this,directory,offer,nickname]{
        auto p=directory->selected();
        p.nickname=nickname->text().trimmed();
        if (p.username.isEmpty()) p.username=p.nickname;
        if (!usableEndpoint(p)){status->setText("Add and select a network first.");return;}
        if (!p.tls && QMessageBox::question(this,"Unencrypted IRC",
                "Messages and identity fields will be visible on the network. Connect anyway?",
                QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes) return;
        if (client.start(ircOptions(p))) {
            offer->setProperty("network",p.name+" ("+p.host+":"+QString::number(p.port)+")");
            useNetwork(p, p.tls);
            addMessage("Status",{},"Connecting to "+p.host+":"+QString::number(p.port),false);
        } else status->setText(client.lastError().isEmpty() ? QString("Unable to connect. Check the endpoint and identity.")
                                                             : client.lastError());
    });
    connect(authenticate,&QAction::triggered,this,[this,directory,offer,nickname] {
        auto p=directory->selected();
        p.nickname=nickname->text().trimmed();
        if (p.username.isEmpty()) p.username=p.nickname;
        if (!usableEndpoint(p) || !p.tls) { status->setText("Passwords are only sent to a configured TLS network."); return; }
        QDialog dialog(this);
        dialog.setWindowTitle("Connect with account or password");
        auto *form=new QFormLayout(&dialog);
        auto *explain=new QLabel("Most networks accept guests without an account. Use this only for a registered "
                                 "nickname or a password-protected server. Passwords are sent over verified TLS, "
                                 "kept in memory for this session so a dropped connection can sign in again, "
                                 "and never saved to disk.");
        explain->setWordWrap(true);
        form->addRow(explain);
        auto *method=new QComboBox;
        method->addItem("SASL PLAIN (recommended where supported)");
        method->addItem("NickServ IDENTIFY after connecting");
        method->addItem("Server password only");
        method->setAccessibleName("IRC authentication method");
        form->addRow("Method",method);
        auto *account=new QLineEdit;
        account->setMaxLength(100);
        account->setAccessibleName("IRC account");
        form->addRow("Account",account);
        auto *secret=new QLineEdit;
        secret->setEchoMode(QLineEdit::Password);
        secret->setMaxLength(300);
        secret->setAccessibleName("IRC account password");
        form->addRow("Account password",secret);
        auto *serverSecret=new QLineEdit;
        serverSecret->setEchoMode(QLineEdit::Password);
        serverSecret->setMaxLength(300);
        serverSecret->setPlaceholderText("Optional");
        serverSecret->setAccessibleName("IRC server password");
        form->addRow("Server password",serverSecret);
        auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
        buttons->button(QDialogButtonBox::Ok)->setText("Connect");
        form->addRow(buttons);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
        const auto refresh=[method,account,secret] {
            const bool credentials=method->currentIndex()!=2;
            account->setEnabled(credentials); secret->setEnabled(credentials);
            account->setPlaceholderText(method->currentIndex()==1 ? "Optional; defaults to the nickname" : QString{});
        };
        connect(method,&QComboBox::currentIndexChanged,&dialog,refresh);
        refresh();
        const bool accepted=dialog.exec()==QDialog::Accepted;
        auto options=ircOptions(p);
        options.auth = method->currentIndex()==0 ? IrcConnectOptions::Auth::SaslPlain :
                       method->currentIndex()==1 ? IrcConnectOptions::Auth::NickServ : IrcConnectOptions::Auth::None;
        options.account=account->text().trimmed();
        options.password=secret->text();
        options.serverPassword=serverSecret->text();
        secret->clear(); serverSecret->clear();
        if (!accepted) { options.password.fill(QChar::Null); options.serverPassword.fill(QChar::Null); return; }
        const bool started=client.start(options);
        if (started) {
            offer->setProperty("network",p.name+" ("+p.host+":"+QString::number(p.port)+")");
            useNetwork(p, p.tls);
            reconnectOptions = options;
            addMessage("Status",{},"Connecting with "+method->currentText().section(' ',0,1),false);
        } else status->setText(client.lastError().isEmpty() ? QString("Unable to connect.") : client.lastError());
        options.password.fill(QChar::Null);
        options.serverPassword.fill(QChar::Null);
    });
    connect(&client,&IrcClient::stateChanged,this,[stop](IrcClient::State state) {
        stop->setText(state==IrcClient::State::Online || state==IrcClient::State::Offline ? "Disconnect" : "Cancel");
        stop->setEnabled(state!=IrcClient::State::Offline);
    });
    stop->setEnabled(false);
    connect(stop,&QPushButton::clicked,this,[this] {
        retry->stop();
        reconnectAllowed = false;
        reconnectOptions.password.fill(QChar::Null);
        reconnectOptions.serverPassword.fill(QChar::Null);
        reconnectOptions.password.clear();
        reconnectOptions.serverPassword.clear();
        client.stop();
    });
    connect(&client,&IrcClient::status,this,[this](const QString &text,bool online) {
        status->setText(text);
        send->setEnabled(online);
        if (online) {
            registeredOnce = true;
            attempts = 0;
            if (QSettings().value("irc/rejoin", false).toBool()) {
                const auto saved = QSettings().value("irc/channels/" + networkKey).toStringList();
                for (const auto &channel : saved.mid(0, 20)) client.submit({}, "/join " + channel);
            }
        } else if (!client.active()) {
            addMessage("Status",{},text,false);
            for (auto &room : rooms) { room.names.clear(); room.joined = false; }
            refreshRoom();
            if (client.reconnectable()) scheduleReconnect();
        }
    });
    connect(&client,&IrcClient::message,this,&FellowshipWorkspace::addMessage);
    connect(&client,&IrcClient::event,this,&FellowshipWorkspace::channelEvent);
    connect(clear,&QPushButton::clicked,this,[this]{
        for(auto &room:rooms) room.lines.clear();
        refreshRoom();
    });
    connect(channels,&QListWidget::currentTextChanged,this,[this]{
        if (auto *item = channels->currentItem()) {
            auto font = item->font();
            font.setBold(false);
            item->setFont(font);
        }
        refreshRoom();
    });
    auto submit=[this]{
        const auto input=composer->text();
        const auto command=input.section(' ',0,0);
        if (command.compare("/quit", Qt::CaseInsensitive) == 0) {
            retry->stop();
            reconnectAllowed = false;
        }
        if (command=="/ignore" || command=="/unignore") {
            const auto nick=client.caseFold(input.section(' ',1).trimmed());
            if (!nick.isEmpty() && nick.size()<=100) {
                if (command=="/ignore" && ignored.size()<500) ignored.insert(nick);
                else if (command=="/unignore") ignored.remove(nick);
                QSettings().setValue("irc/ignored", QStringList(ignored.begin(), ignored.end()));
                composer->clear();
            }
        } else if (client.submit(currentRoom()=="Status"?QString{}:currentRoom(),input)) composer->clear();
        else status->setText("Message not sent. Check connection, destination, command or byte length.");
    };
    connect(send,&QPushButton::clicked,this,submit);
    connect(composer,&QLineEdit::returnPressed,this,submit);
    connect(history,&QPlainTextEdit::selectionChanged,this,[this]{
        candidate=detectScriptureReference(engine,history->textCursor().selectedText());
        if (!candidate.isEmpty() && translations->count()==0) {
            for (const auto &item:engine.translations()) translations->addItem(item.second,item.first);
        }
        previewReference();
    });
    connect(translations,&QComboBox::currentIndexChanged,this,[this]{previewReference();});
    connect(insert,&QPushButton::clicked,this,[this]{
        const auto text=verseText.simplified()+" — "+citation;
        if (text.toUtf8().size()>400) {status->setText("Preview is too long to insert into one message.");return;}
        composer->setText(text);composer->setFocus();
    });
    connect(copy,&QPushButton::clicked,this,[this]{QApplication::clipboard()->setText(verseText+" — "+citation);});
    connect(open,&QPushButton::clicked,this,[this]{if(openPassage)openPassage(translations->currentData().toString(),reference);});
    connect(save,&QPushButton::clicked,this,[this]{if(savePassage)savePassage(translations->currentData().toString(),reference);});
    connect(connections,&QPushButton::clicked,this,[this]{if(openConnections)openConnections(translations->currentData().toString(),reference);});
    const QSettings stored;
    const auto identity = stored.value(sessionKey + "/endpoint").toMap();
    if (directory->selectEndpoint(identity.value("host").toString(), identity.value("port").toInt(),
                                  identity.value("tls").toBool())) {
        auto endpoint = directory->selected();
        endpoint.nickname = identity.value("nickname", endpoint.nickname).toString();
        nickname->setText(endpoint.nickname);
        useNetwork(endpoint, false);
    }

}

void FellowshipWorkspace::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    if (summaryTimer) summaryTimer->start();
    if (channels && channels->currentItem()) {
        auto *item = channels->currentItem();
        auto font = item->font();
        font.setBold(false);
        item->setFont(font);
    }
#ifdef TESTAMENT_XMPP
    for (auto *tabs : findChildren<QTabWidget *>()) {
        const auto index = tabs->property("xmppTabIndex");
        if (index.isValid() && tabs->currentIndex() == index.toInt()) {
            tabs->setProperty("unreadXmpp", 0);
            tabs->setTabText(index.toInt(), "XMPP");
        }
    }
#endif
    updateConnectionStatus();
}

void FellowshipWorkspace::hideEvent(QHideEvent *event) {
    QWidget::hideEvent(event);
    if (summaryTimer) summaryTimer->stop();
}

void FellowshipWorkspace::updateConnectionStatus() {
    if (!connectionStatus) return;
    int online = 0;
    for (const auto *irc : findChildren<IrcClient *>()) if (irc->ready()) ++online;
    const auto *news = findChild<NntpClient *>();
    if (news && news->connected()) ++online;
    int xmppUnread = 0;
#ifdef TESTAMENT_XMPP
    const auto *xmpp = findChild<XmppSession *>();
    if (xmpp && xmpp->connected()) ++online;
    for (const auto *tabs : findChildren<QTabWidget *>()) xmppUnread += tabs->property("unreadXmpp").toInt();
#endif
    int ircUnread = 0;
    for (const auto *list : findChildren<QListWidget *>("ircConversations"))
        for (int i = 0; i < list->count(); ++i)
            if (list->item(i)->font().bold()) ++ircUnread;
    connectionStatus->setText(tr("%1 online · %2 unread IRC rooms · %3 unread XMPP messages")
                              .arg(online).arg(ircUnread).arg(xmppUnread));
}

QString FellowshipWorkspace::currentRoom() const {return channels->currentItem()?channels->currentItem()->text():QString{};}

void FellowshipWorkspace::addMessage(const QString &name,const QString &sender,const QString &text,bool action,const QDateTime &time) {
    if(ignored.contains(client.caseFold(sender))) return;
    auto room=name.left(100);
    if(room.isEmpty())room="Status";
    for(int i=0;i<channels->count();++i)
        if(channels->item(i)->text().compare(room,Qt::CaseInsensitive)==0) {room=channels->item(i)->text();break;}
    if (!rooms.contains(room)) {
        if(rooms.size()>=48)return;
        rooms.insert(room,Room{});channels->addItem(room);
        if(channels->count()==1)channels->setCurrentRow(0);
    }
    auto &lines=rooms[room].lines;
    if(lines.size()>=160)lines.removeFirst();
    lines.append((time.isValid() ? time.toLocalTime() : QDateTime::currentDateTime()).toString("HH:mm")+" "+sender+
                 (sender.isEmpty()||action?" ":": ")+text.left(510));
    if (!sender.isEmpty() && room != "Status" && QSettings().value("irc/logging", true).toBool())
        persistentHistory.append(networkKey, room, lines.last());
    if(currentRoom()==room)refreshRoom();
    if ((currentRoom() != room || !channels->isVisible()) && !sender.isEmpty() &&
        sender.compare(client.nickname(), Qt::CaseInsensitive) != 0) {
        for (auto *item : channels->findItems(room, Qt::MatchExactly)) {
            auto font = item->font();
            font.setBold(true);
            item->setFont(font);
        }
        if (!room.startsWith('#') && !room.startsWith('&') && !QApplication::activeWindow())
            if (QSettings().value("irc/privateAlerts", false).toBool()) QApplication::alert(window(), 3000);
    }
}

void FellowshipWorkspace::channelEvent(const QString &cmd,const QString &sender,const QStringList &a) {
    auto room=a.value(0);
    if (cmd=="353") room=a.value(2);
    if (cmd=="332") room=a.value(1);
    for(int i=0;i<channels->count();++i)
        if(channels->item(i)->text().compare(room,Qt::CaseInsensitive)==0){room=channels->item(i)->text();break;}
    if(cmd=="JOIN") {
        if(!rooms.contains(room))addMessage(room,{},"Channel opened",false);
        if (rooms.contains(room) && rooms[room].names.size()<500 && !rooms[room].names.contains(sender))
            rooms[room].names.insert(sender,{});
        if(sender.compare(client.nickname(),Qt::CaseInsensitive)==0) {
            rooms[room].joined = true;
            storeMembership(room, true);
            for(int i=0;i<channels->count();++i)if(channels->item(i)->text()==room)channels->setCurrentRow(i);
        }
    } else if(cmd=="353" && rooms.contains(room)) {
        for(auto name:a.value(3).split(' ',Qt::SkipEmptyParts)){
            QString prefixes;
            while (!name.isEmpty() && QString("~&@%+").contains(name.front())) {
                prefixes += name.front();
                name.remove(0,1);
            }
            if (!name.isEmpty() && (rooms[room].names.size()<500 || rooms[room].names.contains(name)))
                rooms[room].names.insert(name,prefixes);
        }
    } else if((cmd=="PART"||cmd=="KICK")&&rooms.contains(room)){
        const auto departed = cmd=="KICK"?a.value(1):sender;
        rooms[room].names.remove(departed);
        if (departed.compare(client.nickname(), Qt::CaseInsensitive) == 0) {
            rooms[room].joined = false;
            rooms[room].names.clear();
            storeMembership(room, false);
        }
    } else if(cmd=="QUIT"||cmd=="NICK"){
        for (auto &r : rooms) {
            if (!r.names.contains(sender)) continue;
            const auto prefixes = r.names.take(sender);
            if (cmd=="NICK" && !a.value(0).isEmpty()) r.names.insert(a.value(0),prefixes);
        }
    } else if((cmd=="TOPIC"||cmd=="332")&&rooms.contains(room)){
        rooms[room].topic=a.value(cmd=="TOPIC"?1:2).left(510);
    } else if(cmd=="ERROR"||(!cmd.isEmpty()&&cmd.front().isDigit()&&cmd!="366")){
        addMessage("Status",{},cmd+" "+a.join(' '),false);return;
    }
    refreshRoom();
}

void FellowshipWorkspace::showConnectionLog() {
    QDialog dialog(this);
    dialog.setWindowTitle("IRC connection log");
    dialog.resize(720, 460);
    auto *layout = new QVBoxLayout(&dialog);
    auto *note = new QLabel("Passwords, SASL payloads, service authentication and message text are redacted. "
                            "Server notices can include your network address; review before sharing.");
    note->setWordWrap(true);
    layout->addWidget(note);
    auto *text = new QPlainTextEdit(client.diagnosticReport());
    text->setReadOnly(true);
    text->setAccessibleName("IRC connection log");
    text->setLineWrapMode(QPlainTextEdit::NoWrap);
    layout->addWidget(text, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto *copyButton = buttons->addButton("Copy", QDialogButtonBox::ActionRole);
    auto *clearButton = buttons->addButton("Clear", QDialogButtonBox::ActionRole);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(copyButton, &QPushButton::clicked, &dialog, [this] { QApplication::clipboard()->setText(client.diagnosticReport()); });
    connect(clearButton, &QPushButton::clicked, &dialog, [this, text] { client.clearDiagnostics(); text->setPlainText(client.diagnosticReport()); });
    connect(&client, &IrcClient::diagnostic, text, [text](const QString &line) { text->appendPlainText(line); });
    dialog.exec();
}

void FellowshipWorkspace::useNetwork(const NetworkEntry &endpoint, bool reconnect) {
    retry->stop();
    reconnectAllowed = reconnect;
    reconnectOptions = ircOptions(endpoint);
    QSettings().setValue(sessionKey + "/endpoint", QVariantMap{{"host",endpoint.host},{"port",endpoint.port},
                        {"tls",endpoint.tls},{"nickname",endpoint.nickname}});
    registeredOnce = false;
    attempts = 0;
    const auto identity = QString("%1:%2/%3/%4").arg(endpoint.host.toLower()).arg(endpoint.port)
        .arg(endpoint.tls).arg(endpoint.nickname.toCaseFolded());
    networkKey = QString::fromLatin1(QCryptographicHash::hash(identity.toUtf8(), QCryptographicHash::Sha256).toHex());
    rooms.clear();
    channels->clear();
    history->clear();
    for (const auto &[room, line] : persistentHistory.recent(networkKey)) {
        if (!rooms.contains(room)) {
            if (rooms.size() >= 47) continue;
            rooms.insert(room, Room{});
            channels->addItem(room);
        }
        auto &lines = rooms[room].lines;
        if (lines.size() >= 160) lines.removeFirst();
        lines.append(line);
    }
    if (channels->count()) channels->setCurrentRow(0);
}

void FellowshipWorkspace::scheduleReconnect() {
    const QSettings settings;
    if (!reconnectAllowed || !registeredOnce || retry->isActive() || attempts >= 8 ||
        !settings.value("irc/reconnect", false).toBool()) return;
    const int initial = qBound(2, settings.value("irc/reconnectDelay", 5).toInt(), 60);
    const int delay = qMin(initial * (1 << attempts++), 120);
    retry->start(delay * 1000);
    status->setText(status->text() + tr(" Reconnecting in %1 s.").arg(delay));
}

void FellowshipWorkspace::storeMembership(const QString &room, bool joined) {
    if (networkKey.isEmpty() || (!room.startsWith('#') && !room.startsWith('&'))) return;
    QSettings settings;
    const auto key = "irc/channels/" + networkKey;
    auto names = settings.value(key).toStringList();
    for (auto it = names.begin(); it != names.end(); ++it) {
        if (it->compare(room, Qt::CaseInsensitive) != 0) continue;
        names.erase(it);
        break;
    }
    if (joined) names.prepend(room);
    settings.setValue(key, names.mid(0, 20));
}

void FellowshipWorkspace::showPrivateConversation() {
    if (!client.ready()) return;
    bool accepted = false;
    const auto nick = QInputDialog::getText(this, "Private IRC conversation", "Nickname",
                                           QLineEdit::Normal, {}, &accepted).trimmed();
    static const QRegularExpression token(R"(^[^#&:,\s\x00-\x1f]{1,64}$)");
    if (!accepted || !token.match(nick).hasMatch()) return;
    addMessage(nick, {}, "Conversation opened", false);
    for (int row = 0; row < channels->count(); ++row)
        if (channels->item(row)->text().compare(nick, Qt::CaseInsensitive) == 0) channels->setCurrentRow(row);
    composer->setFocus();
}

void FellowshipWorkspace::refreshRoom(){
    const auto room=currentRoom();
    const auto &value=rooms.value(room);
    history->setPlainText(value.lines.join('\n'));
    history->moveCursor(QTextCursor::End);
    auto names = value.names.keys();
    names.sort(Qt::CaseInsensitive);
    for (auto &name : names) name.prepend(value.names.value(name));
    participants->setPlainText(names.join('\n'));
    topic->setText(room+(value.topic.isEmpty()?QString{}:" • "+value.topic));
}

void FellowshipWorkspace::previewReference(){
    reference=engine.reference(candidate);
    const auto result=engine.search({candidate,translations->currentData().toString()});
    verseText.clear();citation.clear();
    if(reference.chapter&&!result.hits.isEmpty()){
        for(const auto &v:result.hits)if(verseText.size()<2500){if(!verseText.isEmpty())verseText+=' ';verseText+=v.text;}
        citation=candidate+" ("+translations->currentText()+")";
    }
    preview->setPlainText(verseText.isEmpty()?QString{}:citation+"\n\n"+verseText);
    for(auto *button:{insert,open,copy,save,connections})button->setEnabled(!verseText.isEmpty());
}
