#include "mailworkspace.h"
#include "pop3receive.h"
#include "mailaccounts.h"
#include "mailmime.h"
#include "imapmailbox.h"
#include <QMenu>
#include <QToolButton>
#include <QTimer>

#include <QComboBox>
#include <algorithm>
#include <QCryptographicHash>
#include <QFutureWatcher>
#include <QSpinBox>
#include <QtConcurrentRun>
#include <QDateTime>
#include <QLocale>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QInputDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QSignalBlocker>
#include <QSplitter>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QStandardPaths>
#include <QUuid>
#include <QVBoxLayout>

namespace {
bool prepareImapJournal(QSqlDatabase &db) {
    if (!db.transaction()) return false;
    QSqlQuery query(db);
    bool ok = query.exec("CREATE TABLE IF NOT EXISTS imap_operation("
                         "scope TEXT NOT NULL, validity INTEGER NOT NULL, uid INTEGER NOT NULL, "
                         "state INTEGER NOT NULL CHECK(state BETWEEN 0 AND 2), "
                         "operation TEXT NOT NULL DEFAULT '', destination TEXT NOT NULL DEFAULT '', "
                         "PRIMARY KEY(scope,validity,uid))");
    const auto schema = db.record("imap_operation");
    if (ok && schema.indexOf("operation") < 0)
        ok = query.exec("ALTER TABLE imap_operation ADD COLUMN operation TEXT NOT NULL DEFAULT ''");
    if (ok && schema.indexOf("destination") < 0)
        ok = query.exec("ALTER TABLE imap_operation ADD COLUMN destination TEXT NOT NULL DEFAULT ''");
    if (ok && db.commit()) return true;
    db.rollback();
    return false;
}

QString imapScope(const MailAccount &account, const QString &mailbox, const QString &login) {
    const auto binding = QString("%1\n%2\n%3\n%4\n%5\n%6").arg(
        account.id, account.imap.host.toLower(), login, mailbox).arg(account.imap.port).arg(account.imap.startTls);
    return QString::fromLatin1(QCryptographicHash::hash(binding.toUtf8(), QCryptographicHash::Sha256).toHex());
}

bool addCustomFolderMapping(QStringList &folders, QVariantMap &cached, const QString &name) {
    if (!validImapMailbox(name)) return false;
    for (int slot=7; slot<folders.size(); ++slot) {
        const auto key = QString::number(slot);
        if (!folders.at(slot).isEmpty() || cached.value(key).toString() != name) continue;
        folders[slot] = name;
        cached.remove(key);
        return true;
    }
    if (folders.size() >= 135) return false;
    folders.append(name);
    return true;
}

bool expandMailFolders(QSqlDatabase &db) {
    if (!db.transaction()) return false;
    QSqlQuery query(db);
    const bool ok = query.exec("CREATE TABLE messages_custom ("
        "id INTEGER PRIMARY KEY, folder INTEGER NOT NULL CHECK(folder BETWEEN 0 AND 134), "
        "sender TEXT NOT NULL, recipient TEXT NOT NULL, subject TEXT NOT NULL, body TEXT NOT NULL, "
        "raw BLOB NOT NULL, digest BLOB, unread INTEGER NOT NULL CHECK(unread IN (0,1)), "
        "account TEXT NOT NULL DEFAULT '', delivery TEXT NOT NULL DEFAULT '', UNIQUE(account,folder,digest))") &&
        query.exec("INSERT INTO messages_custom(id,folder,sender,recipient,subject,body,raw,digest,unread,account,delivery) "
                   "SELECT id,folder,sender,recipient,subject,body,raw,digest,unread,account,delivery FROM messages") &&
        query.exec("DROP TABLE messages") &&
        query.exec("ALTER TABLE messages_custom RENAME TO messages") &&
        query.exec("CREATE INDEX mail_folder ON messages(account,folder,id)") &&
        query.exec("PRAGMA user_version=6") && db.commit();
    if (!ok) db.rollback();
    return ok;
}

bool prepareMailDatabase(QSqlDatabase &db) {
    QSqlQuery query(db);
    if (!query.exec("PRAGMA user_version") || !query.next()) return false;
    const int version = query.value(0).toInt();
    query.finish();
    if (version == 6) return true;
    if (version == 5) return expandMailFolders(db);
    if ((version != 0 && version != 2 && version != 3 && version != 4) || !db.transaction()) return false;
    const QString columns = "id INTEGER PRIMARY KEY, folder INTEGER NOT NULL CHECK(folder BETWEEN 0 AND 6), "
        "sender TEXT NOT NULL, recipient TEXT NOT NULL, subject TEXT NOT NULL, body TEXT NOT NULL, "
        "raw BLOB NOT NULL, digest BLOB, unread INTEGER NOT NULL CHECK(unread IN (0,1)), "
        "account TEXT NOT NULL DEFAULT '', delivery TEXT NOT NULL DEFAULT '', UNIQUE(account,folder,digest)";
    bool ok = version >= 2;
    if (!version) {
        ok = query.exec("CREATE TABLE messages_new (" + columns + ")");
        if (ok && db.tables().contains("messages")) {
            ok = query.exec("INSERT INTO messages_new(id,folder,sender,recipient,subject,body,raw,digest,unread) "
                            "SELECT id,folder,sender,recipient,subject,body,raw,digest,unread FROM messages") &&
                 query.exec("DROP TABLE messages");
        }
        ok = ok && query.exec("ALTER TABLE messages_new RENAME TO messages") &&
             query.exec("CREATE INDEX mail_folder ON messages(account,folder,id)");
    }
    if (ok && query.exec("CREATE TABLE IF NOT EXISTS imap_cursor(scope TEXT PRIMARY KEY, validity INTEGER NOT NULL, last_uid INTEGER NOT NULL)") &&
        query.exec("CREATE TABLE IF NOT EXISTS imap_item(scope TEXT NOT NULL, validity INTEGER NOT NULL, uid INTEGER NOT NULL, "
                   "message_id INTEGER NOT NULL, flagged INTEGER NOT NULL, PRIMARY KEY(scope,validity,uid))") &&
        query.exec("CREATE INDEX IF NOT EXISTS imap_message_id ON imap_item(message_id)") &&
        query.exec("CREATE TABLE IF NOT EXISTS imap_pending(scope TEXT NOT NULL, validity INTEGER NOT NULL, uid INTEGER NOT NULL, "
                   "flagged INTEGER NOT NULL, enabled INTEGER NOT NULL, PRIMARY KEY(scope,validity,uid,flagged))") &&
        query.exec("CREATE TABLE imap_removed(message_id INTEGER PRIMARY KEY, removed TEXT NOT NULL)") &&
        query.exec("PRAGMA user_version=5") && db.commit()) return expandMailFolders(db);
    db.rollback();
    return false;
}

MailAccount selectedAccount(const QString &id) {
    for (const auto &account : savedMailAccounts()) if (account.id == id) return account;
    return {};
}

constexpr qint64 maxMessage = 16 * 1024 * 1024;
struct Message { QString sender, recipient, subject, body; };

QByteArray base64Lines(const QByteArray &bytes) {
    const auto encoded = bytes.toBase64();
    QByteArray lines;
    lines.reserve(encoded.size() + encoded.size() / 37 + 2);
    for (qsizetype i = 0; i < encoded.size(); i += 76) lines += encoded.mid(i, 76) + "\r\n";
    return lines;
}

QStringList addressesFrom(const QString &source) {
    static const QRegularExpression candidate(R"([A-Za-z0-9!#$%&'*+=?^_{|}~.-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,63})");
    QStringList addresses;
    auto matches = candidate.globalMatch(source);
    while (matches.hasNext()) {
        const auto address = matches.next().captured();
        if (validMailAddress(address) && !addresses.contains(address, Qt::CaseInsensitive)) addresses.append(address);
    }
    return addresses.mid(0, 30);
}

QString header(QString value) {
    value.remove(QRegularExpression("[\\x00-\\x1f\\x7f]"));
    return value.trimmed();
}
}

MailWorkspace::MailWorkspace(QWidget *parent) : QWidget(parent) {
    setObjectName("mailWorkspace");
    auto *layout = new QVBoxLayout(this);
    auto *accountBar = new QHBoxLayout;
    accounts = new QComboBox;
    accounts->setAccessibleName(tr("Mail accounts"));
    auto *accountOptions = new QToolButton;
    accountOptions->setText(tr("Accounts"));
    accountOptions->setPopupMode(QToolButton::InstantPopup);
    auto *accountMenu = new QMenu(accountOptions);
    accountOptions->setMenu(accountMenu);
    auto *addAccount = accountMenu->addAction(tr("Add account…"));
    auto *editAccount = accountMenu->addAction(tr("Edit selected account…"));
    accountMenu->addAction(tr("Configure OAuth application…"), this,
                           [this] { configureMailOAuth(this, selectedAccount(currentAccount())); });
    auto *discoverFolders = accountMenu->addAction(tr("Discover IMAP folders…"));
    accountMenu->addAction(tr("Map a custom IMAP folder…"), this, [this] {
        const auto id = currentAccount();
        auto account = selectedAccount(id);
        if (stopReceive || !database.isOpen() || account.imap.host.isEmpty()) return;
        bool ok = false;
        const auto mailbox = QInputDialog::getText(this, tr("Custom IMAP folder"),
            tr("Enter the exact server mailbox, including any hierarchy prefix."), QLineEdit::Normal, {}, &ok).trimmed();
        if (!ok) return;
        const auto stored = ImapMailbox::fromDisplay(mailbox);
        if (stored.isEmpty()) {
            status->setText(tr("Enter a supported mailbox name. Each account allows up to 128 custom mappings."));
            return;
        }
        saveCustomMappings(id, {stored});
    });
    accountMenu->addAction(tr("Unmap selected custom IMAP folder…"), this, &MailWorkspace::unmapCustomFolder);
    accountMenu->addAction(tr("Create server folder…"), this, [this] { modifyMailbox(false); });
    accountMenu->addAction(tr("Rename server folder…"), this, [this] { modifyMailbox(true); });
    accountMenu->addAction(tr("Sync all mapped folders…"), this, &MailWorkspace::syncAllImapFolders);
    accountMenu->addAction(tr("All-folder sync schedule…"), this, &MailWorkspace::configureSyncSchedule);
    accountMenu->addAction(tr("Stop all-folder sync"), this, [this] {
        stopImapSweep();
        status->setText(tr("All-folder sync stopped."));
    });
    imapSchedule = new QTimer(this);
    imapSchedule->setObjectName("imapSessionSchedule");
    imapSchedule->setSingleShot(true);
    connect(imapSchedule, &QTimer::timeout, this, &MailWorkspace::continueImapSweep);
    idleWatch = new QTimer(this);
    idleWatch->setObjectName("imapIdleWatch");
    idleWatch->setSingleShot(true);
    connect(idleWatch, &QTimer::timeout, this, &MailWorkspace::beginIdleWatch);
    accountMenu->addAction(tr("Watch selected IMAP folder"), this, [this] {
        if (stopReceive) return;
        auto account = selectedAccount(currentAccount());
        const int folder = folders->currentRow();
        const auto mapped = account.folders.value(folder);
        if (mapped.isEmpty() || account.imap.host.isEmpty()) {
            status->setText(tr("Select a mapped IMAP folder first."));
            return;
        }
        if (!enterMailCredential(this, account.imap, account.login.isEmpty() ? account.address : account.login, account.id, "imap")) return;
        idleEndpoint = account.imap;
        idleFolder = mapped;
        idleFolderSlot = folder;
        idleSupported = true;
        status->setText(tr("Watching %1. IMAP IDLE is used when the server offers it.").arg(mapped));
        startImapFolder(account, folder, false, [this](bool) { beginIdleWatch(); });
    });
    accountMenu->addAction(tr("Stop watching IMAP folder"), this, [this] {
        stopIdleWatch();
        status->setText(tr("IMAP folder watch stopped."));
    });
    auto *serverActions = accountMenu->addMenu(tr("IMAP server actions"));
    const QList<QPair<int, QString>> destinations{
        {2, tr("Move server message to Archive…")}, {3, tr("Move server message to Trash…")},
        {0, tr("Move server message to Inbox…")}, {6, tr("Move server message to Junk…")},
        {-1, tr("Permanently delete server message from Trash…")}
    };
    for (const auto &[folder, label] : destinations)
        serverActions->addAction(label, this, [this, folder] { editServerMessage(folder); });
    serverActions->addAction(tr("Move server message to a custom folder…"), this, [this] {
        const auto account = selectedAccount(currentAccount());
        QStringList names;
        for (const auto &name : account.folders.mid(7)) if (!name.isEmpty()) names.append(name);
        if (names.isEmpty()) {
            status->setText(tr("Map a custom IMAP folder first."));
            return;
        }
        bool ok = false;
        const auto name = QInputDialog::getItem(this, tr("Move server message"), tr("Destination"),
                                                names, 0, false, &ok);
        if (ok) editServerMessage(account.folders.indexOf(name,7));
    });
    serverActions->addSeparator();
    serverActions->addAction(tr("Clear operation lock after checking server…"), this,
                             [this] { editServerMessage(-1, true); });
    connect(accountMenu, &QMenu::aboutToShow, this, [this, serverActions] {
        serverActions->setEnabled(!stopReceive && selection() &&
            !selectedAccount(currentAccount()).folders.value(folders->currentRow()).isEmpty());
    });
    auto *replyAll = accountMenu->addAction(tr("Reply all as draft…"));
    auto *forward = accountMenu->addAction(tr("Forward as draft…"));
    auto *attachments = accountMenu->addAction(tr("Review message attachments…"));
    auto *flags = accountMenu->addMenu(tr("Message flags"));
    auto *markRead = flags->addAction(tr("Mark read"));
    auto *markUnread = flags->addAction(tr("Mark unread"));
    auto *setStar = flags->addAction(tr("Star message"));
    auto *clearStar = flags->addAction(tr("Remove star"));
    auto *recover = accountMenu->addAction(tr("Recover Outbox message as draft…"));
    auto *notJunk = accountMenu->addAction(tr("Move selected message to Junk"));
    sync = new QPushButton(tr("Sync IMAP…"));
    send = new QPushButton(tr("Send draft…"));
    accountBar->addWidget(accounts, 1);
    accountBar->addWidget(accountOptions);
    accountBar->addWidget(sync);
    accountBar->addWidget(send);
    layout->addLayout(accountBar);
    inboxStatus = new QLabel;
    inboxStatus->setObjectName("mailInboxStatus");
    layout->addWidget(inboxStatus);
    auto *tools = new QHBoxLayout;
    auto action = [tools](const QString &label) {
        auto *button = new QPushButton(label);
        tools->addWidget(button);
        return button;
    };
    auto *import = action(tr("Import EML…"));
    auto *draft = action(tr("New draft…"));
    edit = action(tr("Edit draft…"));
    reply = action(tr("Reply draft…"));
    exportFile = action(tr("Export EML…"));
    auto *organize = new QHBoxLayout;
    archive = new QPushButton(tr("Archive"));
    trash = new QPushButton(tr("Move to Trash"));
    restore = new QPushButton(tr("Move to Inbox"));
    auto *pop3 = new QPushButton(tr("Receive POP3…"));
    auto *scripture = new QPushButton(tr("Open Scripture reference"));
    for (auto *button : {archive, trash, restore, pop3, scripture}) organize->addWidget(button);
    layout->addLayout(tools);
    layout->addLayout(organize);
    search = new QLineEdit;
    search->setPlaceholderText(tr("Search this folder"));
    search->setAccessibleName(tr("Search mail folder"));
    search->setMaxLength(200);
    layout->addWidget(search);
    auto *split = new QSplitter;
    folders = new QListWidget;
    folders->setAccessibleName(tr("Local mail folders"));

    messages = new QListWidget;
    messages->setAccessibleName(tr("Messages"));
    body = new QPlainTextEdit;
    body->setAccessibleName(tr("Message reader"));
    body->setReadOnly(true);
    split->addWidget(folders);
    split->addWidget(messages);
    split->addWidget(body);
    split->setSizes({120, 230, 520});
    split->setStretchFactor(2, 1);
    layout->addWidget(split, 1);
    status = new QLabel(tr("Local mail • EML and drafts"));
    status->setTextFormat(Qt::PlainText);
    layout->addWidget(status);

    const auto path = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/mail";
    connection = QUuid::createUuid().toString();
    database = QSqlDatabase::addDatabase("QSQLITE", connection);
    database.setDatabaseName(path + "/mail.sqlite");
    const bool opened = QDir().mkpath(path) && QFile::setPermissions(path,
        QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner) &&
        !QFileInfo(database.databaseName()).isSymLink() && database.open() &&
        QFile::setPermissions(database.databaseName(), QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (!opened || !prepareMailDatabase(database) || !prepareImapJournal(database)) database.close();
    if (!database.isOpen()) {
        status->setText(tr("Could not open the local mail store."));
        for (auto *button : {import, draft, edit, reply, exportFile, archive, trash, restore, pop3, scripture, send, sync})
            button->setEnabled(false);
        return;
    }
    connect(addAccount, &QAction::triggered, this, [this] {
        if (editMailAccount(this, {})) { stopImapSweep(); reloadAccounts(); }
    });
    connect(editAccount, &QAction::triggered, this, [this] {
        auto account = selectedAccount(currentAccount());
        if (!account.id.isEmpty() && editMailAccount(this, account)) { stopImapSweep(); reloadAccounts(); }
    });
    connect(markRead, &QAction::triggered, this, [this] { setMessageFlag(false, true); });
    connect(markUnread, &QAction::triggered, this, [this] { setMessageFlag(false, false); });
    connect(setStar, &QAction::triggered, this, [this] { setMessageFlag(true, true); });
    connect(clearStar, &QAction::triggered, this, [this] { setMessageFlag(true, false); });
    connect(recover, &QAction::triggered, this, [this] {
        const auto id = selection();
        if (!id || stopReceive || folders->currentRow() != 4) return;
        if (QMessageBox::question(this, tr("Recover Outbox draft"),
            tr("An interrupted submission may already have been delivered. After checking the server, return it to Drafts?"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        QSqlQuery change(database);
        change.prepare("UPDATE messages SET folder=1,delivery='' WHERE id=? AND folder=4");
        change.addBindValue(id);
        if (!change.exec() || change.numRowsAffected() != 1) status->setText(tr("Could not recover the draft."));
        else {
            folders->setCurrentRow(1);
            refresh(id);
        }
    });
    connect(notJunk, &QAction::triggered, this, [this] {
        if (folders->currentRow() == 0 || folders->currentRow() == 2) moveMessage(6);
    });
    connect(discoverFolders, &QAction::triggered, this, &MailWorkspace::browseImapFolders);
    connect(attachments, &QAction::triggered, this, &MailWorkspace::reviewAttachments);
    connect(replyAll, &QAction::triggered, this, [this] { if (selection()) compose(2); });
    connect(forward, &QAction::triggered, this, [this] { if (selection()) compose(3); });
    connect(accounts, &QComboBox::currentIndexChanged, this, [this] { stopImapSweep(); reloadFolderList(0); });
    connect(sync, &QPushButton::clicked, this, [this] {
        if (!syncingImap) { syncImap(); return; }
        stopReceive->store(true);
        status->setText(tr("Stopping IMAP synchronization…"));
        read();
    });
    connect(send, &QPushButton::clicked, this, &MailWorkspace::sendDraft);
    reloadAccounts();
    connect(import, &QPushButton::clicked, this, &MailWorkspace::importMessage);
    connect(pop3, &QPushButton::clicked, this, &MailWorkspace::downloadPop3);
    connect(exportFile, &QPushButton::clicked, this, &MailWorkspace::exportMessage);
    connect(draft, &QPushButton::clicked, this, [this] { compose(false); });
    connect(edit, &QPushButton::clicked, this, [this] { compose(false); });
    connect(reply, &QPushButton::clicked, this, [this] { compose(true); });
    connect(folders, &QListWidget::currentRowChanged, this, [this] { refresh(); });
    connect(search, &QLineEdit::returnPressed, this, [this] { refresh(); });
    connect(messages, &QListWidget::currentRowChanged, this, [this] { read(true); });
    connect(archive, &QPushButton::clicked, this, [this] { moveMessage(2); });
    connect(trash, &QPushButton::clicked, this, [this] { moveMessage(3); });
    connect(restore, &QPushButton::clicked, this, [this] { moveMessage(0); });
    connect(scripture, &QPushButton::clicked, this, [this] {
        if (!openScripture || !openScripture(body->textCursor().selectedText().trimmed()))
            status->setText(tr("Select a Scripture reference in the message first."));
    });
    folders->setCurrentRow(0);
}

void MailWorkspace::stopIdleWatch() {
    if (idleWatch) idleWatch->stop();
    idleEndpoint.secret.fill('\0');
    idleEndpoint = {};
    idleFolder.clear();
    idleFolderSlot = -1;
}

void MailWorkspace::beginIdleWatch() {
    if (idleFolder.isEmpty() || idleEndpoint.host.isEmpty() || stopReceive) return;
    if (!idleSupported) {
        auto account = selectedAccount(currentAccount());
        account.imap = idleEndpoint;
        if (idleFolderSlot >= 0) startImapFolder(account, idleFolderSlot, true, [this](bool) {
            if (!idleFolder.isEmpty()) idleWatch->start(60 * 1000);
        });
        return;
    }
    auto *watcher = new QFutureWatcher<ImapIdleResult>(this);
    connect(watcher, &QFutureWatcher<ImapIdleResult>::finished, this, [this, watcher] {
        const auto result = watcher->result();
        watcher->deleteLater();
        if (idleFolder.isEmpty()) return;
        if (!result.error.isEmpty() && !result.supported) {
            idleSupported = false;
            status->setText(result.error);
            idleWatch->start(60 * 1000);
            return;
        }
        if (!result.error.isEmpty()) {
            status->setText(result.error);
            stopIdleWatch();
            return;
        }
        if (result.changed) {
            auto account = selectedAccount(currentAccount());
            account.imap = idleEndpoint;
            if (idleFolderSlot >= 0) startImapFolder(account, idleFolderSlot, true, [this](bool) { beginIdleWatch(); });
            return;
        }
        beginIdleWatch();
    });
    watcher->setFuture(QtConcurrent::run([endpoint = idleEndpoint, folder = idleFolder]() mutable {
        return waitImapIdle(std::move(endpoint), folder, 25000);
    }));
}

MailWorkspace::~MailWorkspace() {
    stopIdleWatch();
    stopImapSweep();
    if (stopReceive) stopReceive->store(true);
    database = {};
    QSqlDatabase::removeDatabase(connection);
}

int MailWorkspace::unreadInboxCount() const {
    if (!database.isOpen()) return -1;
    QSqlQuery query(database);
    query.prepare("SELECT count(*) FROM messages WHERE folder=0 AND unread=1 AND account=?");
    query.addBindValue(currentAccount());
    return query.exec() && query.next() ? query.value(0).toInt() : -1;
}

qint64 MailWorkspace::selection() const {
    const auto *item = messages->currentItem();
    return item ? item->data(Qt::UserRole).toLongLong() : 0;
}

void MailWorkspace::refresh(qint64 selected) {
    const QSignalBlocker block(messages);
    messages->clear();
    QSqlQuery query(database);
    const auto term = search->text();
    const auto searchClause = term.isEmpty() ? QString{} :
        QStringLiteral(" AND (instr(lower(subject),lower(?)) OR instr(lower(sender),lower(?)) OR instr(lower(body),lower(?)))");
    query.prepare("SELECT id, subject, sender, unread, EXISTS(SELECT 1 FROM imap_item "
                  "WHERE message_id=messages.id AND flagged=1) FROM messages WHERE folder=? AND account=?" +
                  searchClause + " ORDER BY id DESC LIMIT 1000");
    query.addBindValue(folders->currentRow());
    query.addBindValue(currentAccount());
    if (!term.isEmpty()) for (int i = 0; i < 3; ++i) query.addBindValue(term);
    if (!query.exec()) status->setText(tr("Could not list local messages."));
    while (query.next()) {
        const auto subject = query.value(1).toString();
        auto *item = new QListWidgetItem((query.value(4).toBool() ? QStringLiteral("★ ") : QString{}) +
                                         (subject.isEmpty() ? tr("(No subject)") : subject), messages);
        item->setData(Qt::UserRole, query.value(0));
        item->setToolTip(query.value(2).toString().toHtmlEscaped().prepend("<qt>") + "</qt>");
        auto font = item->font();
        font.setBold(query.value(3).toBool());
        item->setFont(font);
        if (query.value(0).toLongLong() == selected) messages->setCurrentItem(item);
    }
    read();
}

void MailWorkspace::updateInboxStatus() {
    const int unread = unreadInboxCount();
    inboxStatus->setText(unread < 0 ? tr("Inbox storage unavailable") : tr("%1 unread in Inbox").arg(unread));
}

void MailWorkspace::read(bool markSeen) {
    const auto id = selection();
    const auto folder = folders->currentRow();
    const auto account = selectedAccount(currentAccount());
    sync->setText(syncingImap ? tr("Stop IMAP sync") : tr("Sync IMAP…"));
    sync->setEnabled(syncingImap ? !stopReceive->load()
                                : !stopReceive && !account.imap.host.isEmpty() && !account.folders.value(folder).isEmpty());
    send->setEnabled(!stopReceive && id && folder == 1 && !account.smtp.host.isEmpty());
    edit->setEnabled(id && folder == 1);
    reply->setEnabled(id && folder != 1);
    exportFile->setEnabled(id);
    archive->setEnabled(id && folder == 0);
    trash->setEnabled(id && folder != 3 && folder != 1 && folder != 4);
    restore->setEnabled(id && (folder == 2 || folder == 3 || folder == 6));
    body->clear();
    if (!id) { updateInboxStatus(); return; }
    QSqlQuery query(database);
    query.prepare("SELECT sender,recipient,subject,body,delivery,unread, EXISTS(SELECT 1 FROM imap_removed WHERE message_id=messages.id) AND NOT EXISTS(SELECT 1 FROM imap_item WHERE message_id=messages.id) FROM messages WHERE id=?");
    query.addBindValue(id);
    bool unread = false;
    if (query.exec() && query.next()) {
        unread = query.value(5).toBool();
        body->setPlainText(tr("From: %1\nTo: %2\nSubject: %3\n\n%4").arg(query.value(0).toString(),
            query.value(1).toString(), query.value(2).toString(), query.value(3).toString()));
        if (!query.value(4).toString().isEmpty()) body->appendPlainText("\nDelivery: " + query.value(4).toString());
        if (query.value(6).toBool()) body->appendPlainText("\n" + tr("Server copy removed. This local copy is still available."));
    }
    query.finish();
    query.prepare("SELECT o.state,o.operation,o.destination FROM imap_operation o JOIN imap_item i "
                  "ON i.scope=o.scope AND i.validity=o.validity AND i.uid=o.uid WHERE i.message_id=? "
                  "ORDER BY CASE WHEN o.state=1 THEN 1 ELSE 0 END LIMIT 1");
    query.addBindValue(id);
    if (query.exec() && query.next()) {
        const auto action = query.value(1).toString();
        const auto label = action == "move" ? tr("Server move to %1").arg(query.value(2).toString())
                         : action == "delete" ? tr("Server deletion") : tr("Server operation");
        const auto detail = query.value(0).toInt() == 1 ? tr("Accepted. Sync the mapped folders.")
            : tr("Outcome unconfirmed. Check the server before clearing the operation lock.");
        body->appendPlainText("\n" + label + " · " + detail);
    }
    query.finish();
    bool queued = false;
    if (markSeen && unread) {
        if (saveMessageFlag(id, false, true, queued)) {
            auto font = messages->currentItem()->font();
            font.setBold(false);
            messages->currentItem()->setFont(font);
        } else {
            status->setText(tr("Could not save the message read state."));
        }
    }
    updateInboxStatus();
}

void MailWorkspace::importMessage() {
    const auto path = QFileDialog::getOpenFileName(this, tr("Import a local message"), {}, "Email (*.eml)");
    if (path.isEmpty()) return;
    QFile file(path);
    if (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly)) {
        status->setText(tr("Could not open that message."));
        return;
    }
    const auto raw = file.read(maxMessage + 1);
    const int stored = file.error() == QFileDevice::NoError ? storeReceived(raw, currentAccount()) : -1;
    status->setText(stored < 0 ? tr("Could not store this EML. Check the file format and the 16 MiB size limit.") :
                    stored == 0 ? tr("This message is already stored.") : tr("Imported into Inbox."));
    folders->setCurrentRow(0);
    refresh();
}

int MailWorkspace::storeReceived(const QByteArray &raw, const QString &account, int folder) {
    const auto decoded = decodeMailText(raw);
    if (!decoded) return -1;
    const auto &message = *decoded;
    QSqlQuery query(database);
    query.prepare("INSERT INTO messages(folder,sender,recipient,subject,body,raw,digest,unread,account) "
                  "SELECT ?,?,?,?,?,?,?,1,? WHERE NOT EXISTS "
                  "(SELECT 1 FROM messages WHERE account=? AND digest=?) ON CONFLICT DO NOTHING");
    query.addBindValue(folder);
    for (const auto &field : {message.sender, message.recipient, message.subject, message.body})
        query.addBindValue(field.isNull() ? QString("") : field);
    query.addBindValue(raw);
    const auto digest = QCryptographicHash::hash(raw, QCryptographicHash::Sha256);
    query.addBindValue(digest);
    query.addBindValue(account);
    query.addBindValue(account);
    query.addBindValue(digest);
    return query.exec() ? query.numRowsAffected() : -1;
}

void MailWorkspace::downloadPop3() {
    auto *receive = qobject_cast<QPushButton *>(sender());
    if (!receive || !receive->isEnabled() || stopReceive) return;
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Receive mail over POP3"));
    auto *form = new QFormLayout(&dialog);
    auto *host = new QLineEdit;
    host->setMaxLength(253);
    auto *port = new QSpinBox;
    port->setRange(1, 65535);
    port->setValue(995);
    auto *mode = new QComboBox;
    mode->addItems({tr("Implicit TLS"), tr("Require STARTTLS")});
    auto *user = new QLineEdit;
    auto *password = new QLineEdit;
    user->setMaxLength(512);
    password->setMaxLength(512);
    password->setEchoMode(QLineEdit::Password);
    form->addRow(tr("Server"), host);
    form->addRow(tr("Port"), port);
    form->addRow(tr("Encryption"), mode);
    form->addRow(tr("Username"), user);
    form->addRow(tr("Session password"), password);
    auto *scope = new QLabel(tr("Receive checks up to 20 recent messages. Mail stays on the server. Credentials are used for this request."));
    scope->setWordWrap(true);
    form->addRow(scope);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Connect and receive"));
    form->addRow(buttons);
    connect(mode, &QComboBox::currentIndexChanged, port, [port](int index) { port->setValue(index ? 110 : 995); });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;
    Pop3Mailbox mailbox{host->text().trimmed(), port->value(), mode->currentIndex() == 1,
                        user->text().toUtf8(), password->text().toUtf8()};
    password->clear();
    receive->setEnabled(false);
    status->setText(tr("Connecting to POP3 with verified TLS…"));
    auto *watcher = new QFutureWatcher<Pop3Result>(this);
    connect(watcher, &QFutureWatcher<Pop3Result>::finished, this, [this, watcher, receive, account = currentAccount()] {
        const auto result = watcher->result();
        watcher->deleteLater();
        stopReceive.reset();
        receive->setEnabled(true);
        int imported = 0, duplicates = 0, skipped = result.oversized;
        for (const auto &raw : result.messages) {
            const int stored = storeReceived(raw, account);
            if (stored < 0) ++skipped;
            else if (stored == 0) ++duplicates;
            else ++imported;
        }
        auto summary = tr("POP3: %1 imported, %2 already stored, %3 skipped.").arg(imported).arg(duplicates).arg(skipped);
        if (!result.error.isEmpty()) summary += " " + result.error;
        status->setText(summary);
        folders->setCurrentRow(0);
        refresh();
    });
    stopReceive = std::make_shared<std::atomic_bool>(false);
    watcher->setFuture(QtConcurrent::run([mailbox = std::move(mailbox), cancel = stopReceive]() mutable {
        return receivePop3(std::move(mailbox), {}, cancel.get());
    }));
}

void MailWorkspace::exportMessage() {
    QSqlQuery query(database);
    query.prepare("SELECT raw FROM messages WHERE id=?");
    query.addBindValue(selection());
    if (!query.exec() || !query.next()) return;
    const auto raw = query.value(0).toByteArray();
    query.finish();
    const auto path = QFileDialog::getSaveFileName(this, tr("Export message"), "message.eml", "Email (*.eml)");
    if (path.isEmpty()) return;
    QSaveFile output(path);
    if (!output.open(QIODevice::WriteOnly) ||
        !output.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) ||
        output.write(raw) != raw.size() || !output.commit()) status->setText(tr("Could not export the message."));
    else status->setText(tr("Message exported."));
}

void MailWorkspace::compose(int replying) {
    const auto id = sender() == edit ? selection() : 0;
    Message initial;
    QByteArray original;
    if (id || replying) {
        QSqlQuery query(database);
        query.prepare("SELECT sender,recipient,subject,body,raw FROM messages WHERE id=?");
        query.addBindValue(selection());
        if (!query.exec() || !query.next()) return;
        initial = {query.value(0).toString(), query.value(1).toString(), query.value(2).toString(), query.value(3).toString()};
        original = query.value(4).toByteArray();
        if (replying == 3) initial = {{}, {}, "Fwd: " + initial.subject, "\n\n" + initial.body};
        else if (replying) {
            auto recipients = addressesFrom(replying == 2 ? initial.sender + " " + initial.recipient : initial.sender);
            for (auto it = recipients.begin(); it != recipients.end(); ) {
                if (it->compare(selectedAccount(currentAccount()).address, Qt::CaseInsensitive) == 0) it = recipients.erase(it);
                else ++it;
            }
            initial = {{}, recipients.join(", "), "Re: " + initial.subject, "\n\n> " + initial.body.replace("\n", "\n> ")};
        }
    }
    const auto account = selectedAccount(currentAccount());
    if (!id && !account.id.isEmpty()) {
        initial.sender = account.address;
        if (!account.signature.isEmpty()) initial.body += "\n\n-- \n" + account.signature;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Local draft"));
    dialog.resize(640, 460);
    auto *form = new QFormLayout(&dialog);
    auto *from = new QLineEdit(initial.sender);
    auto *to = new QLineEdit(initial.recipient);
    auto *subject = new QLineEdit(initial.subject);
    for (auto *field : {from, to, subject}) field->setMaxLength(240);
    auto *text = new QPlainTextEdit(initial.body);
    form->addRow(tr("From"), from);
    form->addRow(tr("To"), to);
    form->addRow(tr("Subject"), subject);
    form->addRow(tr("Message"), text);
    auto *files = new QListWidget;
    files->setAccessibleName(tr("Draft attachments"));
    files->setMaximumHeight(70);
    form->addRow(tr("Attachments"), files);
    QList<NewsAttachment> attachments;
    if (id || replying == 3) {
        original.replace("\r\n", "\n");
        QStringList names;
        const auto first = decodeNewsAttachment(original, 0, &names, 1536 * 1024, true);
        for (int i = 0; i < names.size(); ++i) {
            const auto item = i == 0 ? first : decodeNewsAttachment(original, i, nullptr, 1536 * 1024, true);
            if (!item.isValid()) continue;
            attachments.append(item);
            files->addItem(item.filename);
        }
    }
    auto *attachmentButtons = new QWidget;
    auto *attachmentLayout = new QHBoxLayout(attachmentButtons);
    auto *attach = new QPushButton(tr("Attach file…"));
    auto *remove = new QPushButton(tr("Remove selected"));
    auto *contacts = new QPushButton(tr("Contacts…"));
    attachmentLayout->addWidget(attach);
    attachmentLayout->addWidget(remove);
    attachmentLayout->addWidget(contacts);
    form->addRow(attachmentButtons);
    connect(attach, &QPushButton::clicked, &dialog, [&] {
        const QString path = QFileDialog::getOpenFileName(&dialog, tr("Choose an attachment"));
        if (path.isEmpty()) return;
        const QFileInfo info(path);
        QFile file(path);
        if (attachments.size() >= 8 || mailAttachmentParameter(info.fileName()).isEmpty() ||
            !info.isFile() || !file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), tr("Choose a regular file with a simple name, up to 1 MiB."));
            return;
        }
        const auto bytes = file.read(1024 * 1024 + 1);
        if (bytes.isEmpty() || bytes.size() > 1024 * 1024 || file.error() != QFileDevice::NoError) return;
        attachments.append({info.fileName(), "base64", {}, bytes});
        files->addItem(info.fileName());
    });
    connect(remove, &QPushButton::clicked, &dialog, [&] {
        const int row = files->currentRow();
        if (row < 0) return;
        attachments.removeAt(row);
        delete files->takeItem(row);
    });
    connect(contacts, &QPushButton::clicked, &dialog, [&] {
        const auto key = "mail/contacts/" + (account.id.isEmpty() ? QString("local") : account.id);
        QSettings settings;
        auto saved = settings.value(key).toStringList();
        QStringList entries{tr("Add an email address…")};
        entries.append(saved);
        bool ok = false;
        auto selected = QInputDialog::getItem(&dialog, tr("Local contacts"), tr("Address"), entries, 0, false, &ok);
        if (!ok) return;
        if (selected == entries.first()) {
            selected = QInputDialog::getText(&dialog, tr("Add local contact"), tr("Email address"),
                                             QLineEdit::Normal, {}, &ok).trimmed();
            if (!ok || !validMailAddress(selected)) return;
            if (!saved.contains(selected, Qt::CaseInsensitive)) {
                saved.prepend(selected);
                settings.setValue(key, saved.mid(0, 150));
            }
        }
        to->setText(to->text().isEmpty() ? selected : to->text() + ", " + selected);
    });
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        const auto sender = header(from->text());
        const auto recipient = header(to->text());
        const auto title = header(subject->text());
        const auto content = text->toPlainText();
        QByteArray utf8 = content.toUtf8();
        if (utf8.size() > maxMessage / 2) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), tr("The draft body exceeds 8 MiB."));
            return;
        }
        utf8.replace("\n", "\r\n");
        const auto date = QLocale::c().toString(QDateTime::currentDateTimeUtc(),
                                               "ddd, dd MMM yyyy HH:mm:ss '+0000'").toLatin1();
        const auto messageId = QUuid::createUuid().toString(QUuid::WithoutBraces).toLatin1();
        QByteArray raw = "Date: " + date + "\r\nMessage-ID: <" + messageId +
            "@testament.local>\r\nFrom: " + sender.toUtf8() + "\r\nTo: " + recipient.toUtf8() +
            "\r\nSubject: " + encodeMailSubject(title) + "\r\nMIME-Version: 1.0\r\n";
        const QByteArray boundary = "testament-" + messageId;
        if (!attachments.isEmpty()) raw += "Content-Type: multipart/mixed; boundary=\"" + boundary +
                                           "\"\r\n\r\n--" + boundary + "\r\n";
        raw += "Content-Type: text/plain; charset=UTF-8\r\nContent-Transfer-Encoding: base64\r\n\r\n" + base64Lines(utf8);
        if (!raw.endsWith("\r\n")) raw += "\r\n";
        for (const auto &attachment : attachments) {
            raw += "--" + boundary + "\r\nContent-Type: application/octet-stream\r\n"
                "Content-Transfer-Encoding: base64\r\nContent-Disposition: attachment; " +
                mailAttachmentParameter(attachment.filename) + "\r\n\r\n" + base64Lines(attachment.bytes);
        }
        if (!attachments.isEmpty()) raw += "--" + boundary + "--\r\n";
        if (raw.size() > maxMessage || (!attachments.isEmpty() && raw.size() > 2 * 1024 * 1024)) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), tr("Reduce the draft or its attachment size."));
            return;
        }
        QSqlQuery query(database);
        query.prepare(id ? "UPDATE messages SET sender=?,recipient=?,subject=?,body=?,raw=?,digest=NULL WHERE id=? AND folder=1"
                         : "INSERT INTO messages(folder,sender,recipient,subject,body,raw,unread,account) VALUES(1,?,?,?,?,?,0,?)");
        for (const auto &value : {sender,recipient,title,content}) query.addBindValue(value.isNull() ? QString("") : value);
        query.addBindValue(raw);
        if (id) query.addBindValue(id);
        else query.addBindValue(currentAccount());
        if (!query.exec() || query.numRowsAffected() != 1) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), tr("Could not save the local draft."));
            return;
        }
        folders->setCurrentRow(1);
        refresh(id ? id : query.lastInsertId().toLongLong());
        status->setText(tr("Draft saved locally."));
        dialog.accept();
    });
    dialog.exec();
}

void MailWorkspace::moveMessage(int folder) {
    QSqlQuery query(database);
    query.prepare("UPDATE OR IGNORE messages SET folder=? WHERE id=? AND folder NOT IN (1,4)");
    query.addBindValue(folder);
    query.addBindValue(selection());
    if (!query.exec()) status->setText(tr("Could not move the local message."));
    else if (query.numRowsAffected() == 1) {
        refresh();
        status->setText(tr("Moved the local copy. The server folder was unchanged."));
    } else status->setText(tr("The destination already contains this message. Both copies were preserved."));
}

QString MailWorkspace::currentAccount() const {
    const auto id = accounts->currentData().toString();
    return id.isNull() ? QStringLiteral("") : id;
}

void MailWorkspace::reloadAccounts() {
    const auto previous = currentAccount();
    {
        const QSignalBlocker blocker(accounts);
        accounts->clear();
        accounts->addItem(tr("Local mail"), QStringLiteral(""));
        for (const auto &account : savedMailAccounts()) accounts->addItem(account.label, account.id);
        accounts->setCurrentIndex(qMax(0, accounts->findData(previous)));
    }
    reloadFolderList(folders->currentRow());
}

void MailWorkspace::reloadFolderList(int preferred) {
    {
        const QSignalBlocker blocked(folders);
        folders->clear();
        folders->addItems({tr("Inbox"), tr("Drafts"), tr("Archive"), tr("Trash"), tr("Outbox"), tr("Sent"), tr("Junk")});
        const auto account = selectedAccount(currentAccount());
        const auto cached = QSettings().value("mail/accounts/" + account.id + "/cachedFolderLabels").toMap();
        for (int slot=7; slot<account.folders.size(); ++slot) {
            const auto name = account.folders.at(slot);
            const auto label = name.isEmpty() ?
                tr("%1 (cached only)").arg(cached.contains(QString::number(slot))
                    ? ImapMailbox::display(cached.value(QString::number(slot)).toString())
                    : tr("Custom folder %1").arg(slot-6)) : ImapMailbox::display(name);
            auto *item = new QListWidgetItem(label,folders);
            item->setToolTip("<qt>" + label.toHtmlEscaped() + "</qt>");
        }
        folders->setCurrentRow(qBound(0, preferred, folders->count() - 1));
    }
    refresh();
}

bool MailWorkspace::mappingQuiescent(const QString &scope) const {
    QSqlQuery query(database);
    query.prepare("SELECT EXISTS(SELECT 1 FROM imap_pending WHERE scope=?) OR "
                  "EXISTS(SELECT 1 FROM imap_operation WHERE scope=?)");
    query.addBindValue(scope);
    query.addBindValue(scope);
    return query.exec() && query.next() && !query.value(0).toBool();
}

void MailWorkspace::unmapCustomFolder() {
    auto account = selectedAccount(currentAccount());
    const int slot = folders->currentRow();
    const auto name = account.folders.value(slot);
    if (stopReceive || !database.isOpen() || slot < 7 || name.isEmpty()) {
        status->setText(tr("Select a mapped custom folder to unmap."));
        return;
    }
    const auto login = account.login.isEmpty() ? account.address : account.login;
    const auto scope = imapScope(account,name,login);
    if (!mappingQuiescent(scope)) {
        status->setText(tr("Resolve pending flags and server operations before unmapping this folder."));
        return;
    }
    QMessageBox confirm(QMessageBox::Question,tr("Unmap custom IMAP folder"),
        tr("Stop synchronizing %1 and keep its cached messages?").arg(name),
        QMessageBox::Yes | QMessageBox::No,this);
    confirm.setTextFormat(Qt::PlainText);
    confirm.setDefaultButton(QMessageBox::No);
    if (confirm.exec() != QMessageBox::Yes) return;
    // Modal confirmation can run timers. Check the scope again before committing.
    if (stopReceive || currentAccount() != account.id || selectedAccount(account.id).folders != account.folders ||
        !mappingQuiescent(scope)) return;
    stopImapSweep();
    QSettings settings;
    const auto key = "mail/accounts/" + account.id + '/';
    auto labels = settings.value(key+"cachedFolderLabels").toMap();
    labels.insert(QString::number(slot),name);
    account.folders[slot].clear();
    settings.setValue(key+"cachedFolderLabels",labels);
    settings.setValue(key+"folders",account.folders);
    settings.sync();
    reloadFolderList(slot);
    status->setText(settings.status() == QSettings::NoError ? tr("Folder unmapped. Cached messages remain available.") :
                    tr("Could not save the folder change."));
}

bool MailWorkspace::reconcileMailboxRename(const MailAccount &original,int slot,const QString &newName) {
    auto account = selectedAccount(original.id);
    const auto login = [](const MailAccount &value) { return value.login.isEmpty() ? value.address : value.login; };
    if (slot < 0 || slot >= account.folders.size() || account.folders != original.folders ||
        imapScope(account,QString{},login(account)) != imapScope(original,QString{},login(original))) return false;
    const auto sourceScope = imapScope(account,account.folders.at(slot),login(account));
    account.folders[slot] = newName;
    if (!distinctMailFolders(account.folders)) return false;
    const auto destinationScope = imapScope(account,newName,login(account));
    // Discover the destination's UID epoch on the next sync. Cached messages
    // keep the same local folder and the next fetch deduplicates by digest.
    if (!mappingQuiescent(sourceScope) || !mappingQuiescent(destinationScope) || !database.transaction()) return false;
    QSqlQuery query(database);
    bool ok = true;
    for (const auto &table : {"imap_item","imap_cursor"}) {
        query.prepare(QString("DELETE FROM %1 WHERE scope IN (?,?)").arg(QString::fromLatin1(table)));
        query.addBindValue(sourceScope);
        query.addBindValue(destinationScope);
        ok = ok && query.exec();
    }
    if (!ok || !database.commit()) { database.rollback(); return false; }
    QSettings settings;
    settings.setValue("mail/accounts/" + account.id + "/folders",account.folders);
    settings.sync();
    if (currentAccount() == account.id) reloadFolderList(slot);
    return settings.status() == QSettings::NoError;
}

void MailWorkspace::saveCustomMappings(const QString &id, const QStringList &mailboxes) {
    auto account = selectedAccount(id);
    if (account.id.isEmpty() || currentAccount() != id || mailboxes.isEmpty()) return;
    auto mappings = account.folders;
    while (mappings.size() < 7) mappings.append(QString{});
    QSettings settings;
    const auto key = "mail/accounts/" + id + '/';
    auto cached = settings.value(key+"cachedFolderLabels").toMap();
    for (const auto &name : mailboxes) {
        if (!addCustomFolderMapping(mappings,cached,name)) {
            status->setText(tr("Enter a supported mailbox name. Each account allows up to 128 custom mappings."));
            return;
        }
    }
    if (!distinctMailFolders(mappings)) {
        status->setText(tr("Each server mailbox can be mapped only once."));
        return;
    }
    stopImapSweep();
    settings.setValue(key+"cachedFolderLabels",cached);
    settings.setValue(key+"folders",mappings);
    settings.sync();
    reloadFolderList(folders->currentRow());
    status->setText(settings.status() == QSettings::NoError ? tr("Custom IMAP folders mapped.") :
                     tr("Could not save the folder mappings."));
}

QList<ImapFlagChange> MailWorkspace::pendingFlags(const QString &scope, quint32 validity) const {
    QList<ImapFlagChange> changes;
    QSqlQuery query(database);
    query.prepare("SELECT uid,flagged,enabled FROM imap_pending WHERE scope=? AND validity=? ORDER BY uid LIMIT 20");
    query.addBindValue(scope);
    query.addBindValue(validity);
    if (query.exec()) while (query.next())
        changes.append({query.value(0).toUInt(), query.value(1).toBool(), query.value(2).toBool()});
    return changes;
}

bool MailWorkspace::saveMessageFlag(qint64 id, bool flagged, bool enabled, bool &queued) {
    if (!id || !database.transaction()) return false;
    const auto account = selectedAccount(currentAccount());
    const auto mapped = account.folders.value(folders->currentRow());
    const auto login = account.login.isEmpty() ? account.address : account.login;
    const auto scope = mapped.isEmpty() ? QStringLiteral("") : imapScope(account,mapped,login);
    QSqlQuery query(database);
    query.prepare("INSERT INTO imap_pending(scope,validity,uid,flagged,enabled) "
                  "SELECT scope,validity,uid,?,? FROM imap_item WHERE message_id=? AND scope=? "
                  "ON CONFLICT(scope,validity,uid,flagged) DO UPDATE SET enabled=excluded.enabled");
    query.addBindValue(flagged);
    query.addBindValue(enabled);
    query.addBindValue(id);
    query.addBindValue(scope);
    bool ok = query.exec();
    queued = ok && query.numRowsAffected() > 0;
    query.prepare(flagged ? "UPDATE imap_item SET flagged=? WHERE message_id=?" :
                            "UPDATE messages SET unread=? WHERE id=?");
    query.addBindValue(flagged ? enabled : !enabled);
    query.addBindValue(id);
    ok = ok && query.exec();
    if (ok && database.commit()) return true;
    database.rollback();
    return false;
}

void MailWorkspace::setMessageFlag(bool flagged, bool enabled) {
    const auto id = selection();
    if (!id) return;
    bool queued = false;
    if (!saveMessageFlag(id, flagged, enabled, queued)) {
        status->setText(tr("Could not save the message flag."));
        return;
    }
    refresh(id);
    status->setText(queued ? tr("Flag saved locally. Sync the mapped IMAP folder to apply it on the server.") :
        flagged ? tr("Stars are available for IMAP messages.") : tr("Read state saved."));
}

ImapCursor MailWorkspace::imapCursor(const QString &scope) const {
    QSqlQuery cursor(database);
    cursor.prepare("SELECT validity,last_uid FROM imap_cursor WHERE scope=?");
    cursor.addBindValue(scope);
    if (!cursor.exec() || !cursor.next()) return {};
    return {cursor.value(0).toUInt(), cursor.value(1).toUInt()};
}

bool MailWorkspace::commitImap(const QString &scope, const QString &account, int folder, ImapCursor expected,
                               const ImapBatch &batch, int &imported, int &detached) {
    if (!batch.validity || !database.transaction()) return false;
    const auto saved = imapCursor(scope);
    bool ok = expected.validity == saved.validity && expected.lastUid == saved.lastUid;
    quint32 checkpoint = saved.validity == batch.validity ? saved.lastUid : 0;
    // A changed epoch invalidates remote identities, while preserving previously received local mail.
    QSqlQuery query(database);
    if (ok && saved.validity && saved.validity != batch.validity) {
        query.prepare("DELETE FROM imap_item WHERE scope=?");
        query.addBindValue(scope);
        ok = query.exec();
        query.prepare("DELETE FROM imap_pending WHERE scope=? AND validity<>?");
        query.addBindValue(scope);
        query.addBindValue(batch.validity);
        ok = ok && query.exec();
        query.prepare("DELETE FROM imap_operation WHERE scope=? AND validity<>?");
        query.addBindValue(scope);
        query.addBindValue(batch.validity);
        ok = ok && query.exec();
    }
    for (const auto &item : batch.messages) {
        if (!ok || item.uid <= checkpoint) { ok = false; break; }
        const auto decoded = decodeMailText(item.raw);
        const MailText text = decoded.value_or(MailText{
            QStringLiteral(""), QStringLiteral(""), tr("Unrecognized message (UID %1)").arg(item.uid),
            tr("The original message is stored as EML.")});
        const auto digest = QCryptographicHash::hash(item.raw, QCryptographicHash::Sha256);
        query.prepare("INSERT INTO messages(folder,sender,recipient,subject,body,raw,digest,unread,account) "
                      "VALUES(?,?,?,?,?,?,?,?,?) ON CONFLICT(account,folder,digest) DO NOTHING");
        query.addBindValue(folder);
        for (const auto &field : {text.sender,text.recipient,text.subject,text.body})
            query.addBindValue(field.isNull() ? QStringLiteral("") : field);
        query.addBindValue(item.raw);
        query.addBindValue(digest);
        query.addBindValue(!item.seen);
        query.addBindValue(account);
        if (!query.exec()) { ok = false; break; }
        imported += query.numRowsAffected() > 0;
        query.prepare("INSERT INTO imap_item(scope,validity,uid,message_id,flagged) "
                      "SELECT ?,?,?,id,? FROM messages WHERE account=? AND folder=? AND digest=?");
        for (const auto &value : {QVariant(scope),QVariant(batch.validity),QVariant(item.uid),QVariant(item.flagged),
                                  QVariant(account),QVariant(folder),QVariant(digest)}) query.addBindValue(value);
        ok = query.exec() && query.numRowsAffected() == 1;
        checkpoint = item.uid;
    }
    if (ok && batch.searched) {
        QList<QPair<quint32, qint64>> removed;
        query.prepare("SELECT uid,message_id FROM imap_item WHERE scope=? AND validity=?");
        query.addBindValue(scope);
        query.addBindValue(batch.validity);
        ok = query.exec();
        while (ok && query.next()) {
            const auto uid = query.value(0).toUInt();
            if (!batch.inventory.contains(uid)) removed.append({uid, query.value(1).toLongLong()});
        }
        for (const auto &[uid, message] : removed) {
            if (!ok) break;
            query.prepare("INSERT OR IGNORE INTO imap_removed VALUES(?,datetime('now'))");
            query.addBindValue(message);
            ok = query.exec();
            for (const auto &table : {"imap_pending", "imap_operation", "imap_item"}) {
                query.prepare(QString("DELETE FROM %1 WHERE scope=? AND validity=? AND uid=?").arg(table));
                query.addBindValue(scope);
                query.addBindValue(batch.validity);
                query.addBindValue(uid);
                ok = ok && query.exec();
            }
        }
        detached = removed.size();
    }
    for (const auto &change : batch.confirmedChanges) {
        if (!ok) break;
        query.prepare("DELETE FROM imap_pending WHERE scope=? AND validity=? AND uid=? AND flagged=? AND enabled=?");
        query.addBindValue(scope);
        query.addBindValue(batch.validity);
        query.addBindValue(change.uid);
        query.addBindValue(change.flagged);
        query.addBindValue(change.enabled);
        ok = query.exec();
    }
    for (const auto &flag : batch.flagUpdates) {
        if (!ok) break;
        query.prepare("UPDATE imap_item SET flagged=? WHERE scope=? AND validity=? AND uid=? AND NOT EXISTS "
                      "(SELECT 1 FROM imap_pending p WHERE p.scope=imap_item.scope AND "
                      "p.validity=imap_item.validity AND p.uid=imap_item.uid AND p.flagged=1)");
        query.addBindValue(flag.flagged);
        query.addBindValue(scope);
        query.addBindValue(batch.validity);
        query.addBindValue(flag.uid);
        ok = query.exec();
        query.prepare("UPDATE messages SET unread=? WHERE folder=? AND id IN "
                      "(SELECT message_id FROM imap_item i WHERE scope=? AND validity=? AND uid=? AND NOT EXISTS "
                      "(SELECT 1 FROM imap_pending p WHERE p.scope=i.scope AND p.validity=i.validity AND p.uid=i.uid AND p.flagged=0))");
        query.addBindValue(!flag.seen);
        query.addBindValue(folder);
        query.addBindValue(scope);
        query.addBindValue(batch.validity);
        query.addBindValue(flag.uid);
        ok = ok && query.exec();
    }
    query.prepare("INSERT INTO imap_cursor VALUES(?,?,?) ON CONFLICT(scope) "
                  "DO UPDATE SET validity=excluded.validity,last_uid=excluded.last_uid");
    query.addBindValue(scope);
    query.addBindValue(batch.validity);
    query.addBindValue(checkpoint);
    if (ok && query.exec() && database.commit()) return true;
    database.rollback();
    imported = 0;
    return false;
}

void MailWorkspace::browseImapFolders() {
    if (stopReceive) return;
    auto account = selectedAccount(currentAccount());
    if (account.imap.host.isEmpty()) {
        status->setText(tr("Select a configured IMAP account."));
        return;
    }
    if (!enterMailCredential(this, account.imap, account.login.isEmpty() ? account.address : account.login, account.id, "imap"))
        return;
    stopReceive = std::make_shared<std::atomic_bool>(false);
    status->setText(tr("Discovering IMAP folders…"));
    read();
    auto *watcher = new QFutureWatcher<ImapFolders>(this);
    connect(watcher, &QFutureWatcher<ImapFolders>::finished, this, [this, watcher, id = account.id] {
        const auto discovered = watcher->result();
        watcher->deleteLater();
        stopReceive.reset();
        read();
        if (discovered.names.isEmpty()) {
            status->setText(discovered.error.isEmpty() ? tr("No selectable, supported server folders were returned.") : discovered.error);
            return;
        }
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Map IMAP folders"));
        QFormLayout layout(&dialog);
        const QStringList folderTitles{tr("Inbox"), tr("Drafts"), tr("Archive"), tr("Trash"), {}, tr("Sent"), tr("Junk")};
        const auto original = selectedAccount(id);
        auto choices = original.folders;
        while (choices.size() < folderTitles.size()) choices.append(QString{});
        QList<QPair<int, QComboBox *>> mapping;
        const QStringList roles{"","drafts","archive","trash","","sent","junk"};
        QList<QPair<QComboBox *,QString>> suggestions;
        for (int index = 0; index < folderTitles.size(); ++index) {
            if (folderTitles.at(index).isEmpty()) continue;
            auto *row = new QComboBox;
            row->addItem(tr("(Local folder only)"), QStringLiteral(""));
            for (const auto &folder : discovered.names) row->addItem(ImapMailbox::display(folder), folder);
            const auto mapped = choices.value(index);
            if (!mapped.isEmpty() && row->findData(mapped) < 0) row->addItem(ImapMailbox::display(mapped), mapped);
            row->setCurrentIndex(qMax(0, row->findData(mapped)));
            layout.addRow(folderTitles.at(index), row);
            mapping.append({index,row});
            const auto options = discovered.specialUse.value(roles.value(index));
            if (mapped.isEmpty() && options.size() == 1 && !choices.contains(options.first()))
                suggestions.append({row,options.first()});
        }
        if (!suggestions.isEmpty()) {
            auto *suggest = new QPushButton(tr("Suggest server folders"),&dialog);
            layout.addRow(suggest);
            if (!discovered.nameSuggestedRoles.isEmpty()) {
                auto *note = new QLabel(tr("Some suggestions are based on folder names because the server did not "
                                           "label those folders. Review them before saving."), &dialog);
                note->setWordWrap(true);
                layout.addRow(note);
            }
            connect(suggest,&QPushButton::clicked,&dialog,[&] {
                QSet<QString> used;
                for (const auto &[index,row] : mapping) used.insert(row->currentData().toString());
                for (const auto &[row,name] : suggestions) {
                    if (!row->currentData().toString().isEmpty() || used.contains(name)) continue;
                    row->setCurrentIndex(row->findData(name));
                    used.insert(name);
                }
            });
        }
        auto *custom = new QListWidget(&dialog);
        custom->setSelectionMode(QAbstractItemView::MultiSelection);
        custom->setMaximumHeight(135);
        for (const auto &name : discovered.names) {
            if (choices.contains(name)) continue;
            auto *item = new QListWidgetItem(ImapMailbox::display(name), custom);
            item->setData(Qt::UserRole, name);
            if (ImapMailbox::display(name) != name) item->setToolTip(tr("Server name: %1").arg(name));
        }
        if (discovered.unsupported)
            layout.addRow(new QLabel(tr("%n listed folder(s) use names Testament cannot map safely.", nullptr,
                                        discovered.unsupported), &dialog));
        layout.addRow(tr("Add custom folders"), custom);
        QDialogButtonBox buttons(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
        layout.addRow(&buttons);
        connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted) return;
        for (const auto &[index, row] : mapping) choices[index] = row->currentData().toString();
        if (currentAccount() != id || stopReceive || selectedAccount(id).folders != original.folders) return;
        QSettings settings;
        const auto key = "mail/accounts/" + id + '/';
        auto cached = settings.value(key+"cachedFolderLabels").toMap();
        for (const auto *item : custom->selectedItems()) {
            if (addCustomFolderMapping(choices,cached,item->data(Qt::UserRole).toString())) continue;
            status->setText(tr("Each account allows up to 128 supported custom mappings."));
            return;
        }
        if (!distinctMailFolders(choices)) {
            status->setText(tr("Folder mappings were kept. Map each server folder to only one local folder."));
            return;
        }
        stopImapSweep();
        settings.setValue(key+"cachedFolderLabels",cached);
        settings.setValue(key+"folders",choices);
        settings.sync();
        status->setText(settings.status() == QSettings::NoError ? tr("Folder mappings saved.") :
                        tr("Could not save the folder mappings."));
        reloadFolderList(folders->currentRow());
    });
    watcher->setFuture(QtConcurrent::run([endpoint = std::move(account.imap), stop = stopReceive]() mutable {
        return discoverImapFolders(std::move(endpoint), stop.get());
    }));
}

void MailWorkspace::editServerMessage(int destinationFolder, bool resetBlocked) {
    if (stopReceive || !database.isOpen()) return;
    const auto messageId = selection();
    const auto sourceFolder = folders->currentRow();
    auto account = selectedAccount(currentAccount());
    const auto source = account.folders.value(sourceFolder);
    const auto destination = account.folders.value(destinationFolder);
    const bool expunge = destinationFolder < 0;
    const auto login = account.login.isEmpty() ? account.address : account.login;
    if (!messageId || source.isEmpty() || account.imap.host.isEmpty() || login.isEmpty() ||
        !distinctMailFolders(account.folders) ||
        (!resetBlocked && (expunge ? sourceFolder != 3 : destination.isEmpty() || destinationFolder == sourceFolder))) {
        status->setText(tr("Choose a synchronized message and a different mapped destination. Permanent deletion is available from Trash."));
        return;
    }

    const auto scope = imapScope(account, source, login);
    const auto cursor = imapCursor(scope);
    QSqlQuery identity(database);
    identity.prepare("SELECT uid FROM imap_item WHERE scope=? AND validity=? AND message_id=? LIMIT 2");
    identity.addBindValue(scope);
    identity.addBindValue(cursor.validity);
    identity.addBindValue(messageId);
    if (!cursor.validity || !identity.exec() || !identity.next()) {
        status->setText(tr("Sync this folder first. There is no verified server copy for this message."));
        return;
    }
    const quint32 uid = identity.value(0).toUInt();
    if (!uid || identity.next()) {
        status->setText(tr("More than one server copy matches this message. Use your provider’s mail client to resolve it."));
        return;
    }
    identity.finish();
    const auto prepareJournal = [this, &scope, cursor, uid](const QString &statement) {
        QSqlQuery query(database);
        query.prepare(statement);
        query.addBindValue(scope);
        query.addBindValue(cursor.validity);
        query.addBindValue(uid);
        return query;
    };
    auto existing = prepareJournal("SELECT state FROM imap_operation WHERE scope=? AND validity=? AND uid=?");
    if (!existing.exec()) { status->setText(tr("Could not read the local IMAP operation journal.")); return; }
    const bool blocked = existing.next();
    const auto priorState = blocked ? existing.value(0).toInt() : -1;
    existing.finish();
    if (resetBlocked ? !blocked : blocked) {
        status->setText(!blocked ? tr("There is no operation lock for this message.") :
                        priorState == 1 ? tr("The server already accepted this operation. Sync the source and destination.") :
                        tr("A previous request may have reached the server. Verify the server state before clearing the operation lock."));
        return;
    }
    const auto question = resetBlocked
        ? tr("After checking the source and destination in your provider’s client, clear this operation lock?")
        : expunge ? tr("Permanently delete this message from the mapped server Trash? Its local copy will remain available.")
                  : tr("Move this message from %1 to %2 on the server? Its local copy will remain available.").arg(source, destination);
    QMessageBox confirm(QMessageBox::Question, tr("IMAP server action"), question,
                        QMessageBox::Yes | QMessageBox::No, this);
    confirm.setTextFormat(Qt::PlainText);
    confirm.setDefaultButton(QMessageBox::No);
    if (confirm.exec() != QMessageBox::Yes) return;

    if (resetBlocked) {
        auto remove = prepareJournal("DELETE FROM imap_operation WHERE scope=? AND validity=? AND uid=?");
        status->setText(remove.exec() ? tr("Operation lock cleared. Sync before choosing another server action.")
                                     : tr("Could not clear the operation lock."));
        return;
    }
    if (!enterMailCredential(this, account.imap, login, account.id, "imap")) return;
    if (imapScope(account, source, QString::fromUtf8(account.imap.login)) != scope) {
        status->setText(tr("The login differs from the synchronized account. Sync the folder with this login first."));
        return;
    }
    auto insert = prepareJournal("INSERT OR IGNORE INTO imap_operation(scope,validity,uid,state,operation,destination) "
                                 "VALUES(?,?,?,0,?,?)");
    insert.addBindValue(expunge ? QStringLiteral("delete") : QStringLiteral("move"));
    insert.addBindValue(expunge ? QStringLiteral("") : destination);
    if (!insert.exec() || insert.numRowsAffected() != 1) {
        status->setText(tr("Could not reserve the IMAP operation. No server change was requested."));
        return;
    }
    stopReceive = std::make_shared<std::atomic_bool>(false);
    status->setText(tr("Applying the confirmed IMAP server action…"));
    read();
    auto *watcher = new QFutureWatcher<ImapEditResult>(this);
    connect(watcher, &QFutureWatcher<ImapEditResult>::finished, this,
            [this, watcher, scope, cursor, uid] {
        const auto result = watcher->result();
        watcher->deleteLater();
        stopReceive.reset();
        QSqlQuery journal(database);
        if (result.outcome == ImapEditOutcome::Blocked) {
            journal.prepare("DELETE FROM imap_operation WHERE scope=? AND validity=? AND uid=?");
        } else {
            journal.prepare("UPDATE imap_operation SET state=? WHERE scope=? AND validity=? AND uid=?");
            journal.addBindValue(result.outcome == ImapEditOutcome::Accepted ? 1 : 2);
        }
        journal.addBindValue(scope);
        journal.addBindValue(cursor.validity);
        journal.addBindValue(uid);
        const bool saved = journal.exec();
        status->setText(result.message + (saved ? QString{} : tr(" The operation lock remains for review.")));
        read();
    });
    watcher->setFuture(QtConcurrent::run([endpoint = std::move(account.imap), source, destination, validity = cursor.validity,
                                         uid, stop = stopReceive]() mutable {
        return editImapMessage(std::move(endpoint), source, destination, validity, uid, stop.get());
    }));
}

void MailWorkspace::syncImap() {
    if (stopReceive) return;
    auto account = selectedAccount(currentAccount());
    const int folder = folders->currentRow();
    const auto mapped = account.folders.value(folder);
    if (mapped.isEmpty() || account.imap.host.isEmpty()) return;
    if (!distinctMailFolders(account.folders)) {
        status->setText(tr("Edit this account so each server folder maps to only one local folder."));
        return;
    }
    if (!enterMailCredential(this, account.imap, account.login.isEmpty() ? account.address : account.login, account.id, "imap")) return;
    startImapFolder(account, folder, false);
}

void MailWorkspace::modifyMailbox(bool rename) {
    if (stopReceive || !database.isOpen()) return;
    auto account = selectedAccount(currentAccount());
    if (account.imap.host.isEmpty()) { status->setText(tr("Select an IMAP account first.")); return; }
    bool ok = false;
    QString oldName;
    if (rename) {
        const auto mapped = account.folders.value(folders->currentRow());
        const auto typed = QInputDialog::getText(this, tr("Rename server folder"), tr("Exact current folder name"),
                                      QLineEdit::Normal, {}, &ok).trimmed();
        if (!ok || typed.isEmpty()) return;
        // Keep the stored spelling of a mapped folder; otherwise encode the typed name once.
        oldName = !mapped.isEmpty() && typed == ImapMailbox::display(mapped) ? mapped : ImapMailbox::fromDisplay(typed);
        if (oldName.isEmpty()) return;
    }
    const auto typedName = QInputDialog::getText(this, tr("IMAP server folder"), tr("New folder name on the server"),
                                               QLineEdit::Normal, {}, &ok).trimmed();
    const auto newName = ImapMailbox::fromDisplay(typedName);
    if (!ok || newName.isEmpty() || !validImapMailbox(newName)) {
        if (ok) status->setText(tr("Enter a supported folder name. INBOX is reserved."));
        return;
    }
    const int slot = rename ? account.folders.indexOf(oldName) : -1;
    const auto login = account.login.isEmpty() ? account.address : account.login;
    if (rename && slot >= 0) {
        auto proposed = account.folders;
        proposed[slot] = newName;
        if (!distinctMailFolders(proposed) || !mappingQuiescent(imapScope(account,oldName,login)) ||
            !mappingQuiescent(imapScope(account,newName,login))) {
            status->setText(tr("The destination is already mapped, or a folder has unresolved server operations."));
            return;
        }
    }
    QMessageBox confirm(QMessageBox::Question, tr("Confirm server folder change"),
        rename ? tr("Rename %1 to %2 on this account? Review the folder mappings afterward.")
                     .arg(ImapMailbox::display(oldName), ImapMailbox::display(newName))
               : tr("Create %1 on this account?").arg(ImapMailbox::display(newName)),
        QMessageBox::Yes | QMessageBox::No, this);
    confirm.setTextFormat(Qt::PlainText);
    confirm.setDefaultButton(QMessageBox::No);
    if (confirm.exec() != QMessageBox::Yes ||
        !enterMailCredential(this, account.imap, account.login.isEmpty() ? account.address : account.login, account.id, "imap"))
        return;
    stopImapSweep();
    stopReceive = std::make_shared<std::atomic_bool>(false);
    status->setText(tr("Requesting the confirmed folder change…"));
    read();
    auto *watcher = new QFutureWatcher<ImapEditResult>(this);
    const auto mappingAccount = selectedAccount(account.id);
    connect(watcher, &QFutureWatcher<ImapEditResult>::finished, this,
            [this, watcher, account = mappingAccount, slot, newName] {
        const auto result = watcher->result();
        watcher->deleteLater();
        stopReceive.reset();
        auto message = result.message;
        if (slot >= 0 && result.outcome == ImapEditOutcome::Accepted)
            message += reconcileMailboxRename(account,slot,newName)
                ? tr(" Local mapping updated. Sync to verify the new folder identity.")
                : tr(" The server accepted the rename, but the local mapping needs manual review.");
        status->setText(message);
        read();
    });
    watcher->setFuture(QtConcurrent::run([endpoint = std::move(account.imap), oldName, newName, stop = stopReceive]() mutable {
        return modifyImapMailbox(std::move(endpoint), oldName, newName, stop.get());
    }));
}

void MailWorkspace::configureSyncSchedule() {
    const auto id = currentAccount();
    if (id.isEmpty()) { status->setText(tr("Select an IMAP account first.")); return; }
    const auto key = "mail/accounts/" + id + "/syncMinutes";
    bool accepted = false;
    const int minutes = QInputDialog::getInt(this, tr("All-folder sync schedule"),
        tr("Minutes between read-only sweeps during this session. Use 0 for manual only, or 5–240 for repeat."),
        QSettings().value(key, 0).toInt(), 0, 240, 1, &accepted);
    if (!accepted) return;
    if (minutes > 0 && minutes < 5) { status->setText(tr("Choose at least five minutes for repeat sync.")); return; }
    stopImapSweep();
    QSettings().setValue(key, minutes);
    status->setText(tr("Schedule saved. Use Sync all mapped folders to start this session."));
}

void MailWorkspace::stopImapSweep() {
    if (imapSchedule) imapSchedule->stop();
    if (sweepRunning && stopReceive) stopReceive->store(true);
    sweepRunning = false;
    pendingFolders.clear();
    sweepEndpoint.secret.fill('\0');
    sweepEndpoint = {};
    sweepAccount.clear();
    sweepMappings.clear();
    sweepMinutes = 0;
}

void MailWorkspace::syncAllImapFolders() {
    if (stopReceive || !database.isOpen()) return;
    auto account = selectedAccount(currentAccount());
    if (account.imap.host.isEmpty() || !distinctMailFolders(account.folders) ||
        std::none_of(account.folders.begin(), account.folders.end(), [](const QString &folder) { return !folder.isEmpty(); })) {
        status->setText(tr("Map at least one folder for this IMAP account first."));
        return;
    }
    const int interval = qBound(0, QSettings().value("mail/accounts/" + account.id + "/syncMinutes", 0).toInt(), 240);
    if (QMessageBox::question(this, tr("Read-only IMAP sweep"),
            interval >= 5 ? tr("Read all mapped folders now and repeat during this session when the credentials support it?")
                          : tr("Read all mapped folders now?"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    if (!enterMailCredential(this, account.imap, account.login.isEmpty() ? account.address : account.login, account.id, "imap")) return;
    stopImapSweep();
    sweepAccount = account.id;
    sweepEndpoint = std::move(account.imap);
    sweepMappings = account.folders;
    sweepMinutes = sweepEndpoint.oauthBearer || interval < 5 ? 0 : interval;
    continueImapSweep();
}

void MailWorkspace::continueImapSweep() {
    if (sweepAccount.isEmpty()) return;
    if (stopReceive) {
        imapSchedule->start(30 * 1000);
        return;
    }
    auto account = selectedAccount(sweepAccount);
    const auto login = account.login.isEmpty() ? account.address : account.login;
    if (currentAccount() != sweepAccount || account.folders != sweepMappings ||
        account.imap.host.compare(sweepEndpoint.host, Qt::CaseInsensitive) != 0 ||
        account.imap.port != sweepEndpoint.port || account.imap.startTls != sweepEndpoint.startTls ||
        login.toUtf8() != sweepEndpoint.login) {
        stopImapSweep();
        status->setText(tr("Account settings changed. Start a new all-folder sync."));
        return;
    }
    if (!sweepRunning) {
        for (int i = 0; i < sweepMappings.size(); ++i)
            if (i != 4 && !sweepMappings.at(i).isEmpty()) pendingFolders.append(i);
        sweepRunning = true;
    }
    if (pendingFolders.isEmpty()) {
        sweepRunning = false;
        if (sweepMinutes > 0) {
            imapSchedule->start(sweepMinutes * 60 * 1000);
            status->setText(tr("Mapped IMAP folders checked. The next sweep is scheduled in %1 minutes.").arg(sweepMinutes));
        } else {
            const bool oauth = sweepEndpoint.oauthBearer;
            stopImapSweep();
            status->setText(oauth ? tr("Mapped IMAP folders checked. OAuth sessions use manual sweeps.")
                                  : tr("Mapped IMAP folders checked."));
        }
        return;
    }
    const int next = pendingFolders.takeFirst();
    account.imap = sweepEndpoint;
    startImapFolder(account, next, true, [this](bool success) {
        if (!sweepRunning) return;
        if (!success) {
            stopImapSweep();
            status->setText(status->text() + tr(" All-folder sync stopped."));
            return;
        }
        continueImapSweep();
    });
}

void MailWorkspace::startImapFolder(const MailAccount &account, int folder, bool readOnly,
                                   std::function<void(bool)> complete) {
    const auto mapped = account.folders.value(folder);
    stopReceive = std::make_shared<std::atomic_bool>(false);
    syncingImap = true;
    const auto scope = imapScope(account, mapped, QString::fromUtf8(account.imap.login));
    const auto cursor = imapCursor(scope);
    const auto changes = readOnly ? QList<ImapFlagChange>{} : pendingFlags(scope, cursor.validity);
    status->setText(tr("Synchronizing up to 20 messages from %1…").arg(mapped));
    read();
    auto *watcher = new QFutureWatcher<ImapBatch>(this);
    connect(watcher, &QFutureWatcher<ImapBatch>::finished, this, [this, watcher, folder, scope, cursor, id = account.id, complete] {
        const auto batch = watcher->result();
        watcher->deleteLater();
        const bool stopped = stopReceive->load();
        syncingImap = false;
        stopReceive.reset();
        int imported = 0, detached = 0;
        auto text = tr("IMAP: %1 new messages.").arg(imported);
        const bool stored = batch.searched && commitImap(scope, id, folder, cursor, batch, imported, detached);
        if (batch.searched) {
            if (stored) {
                text = tr("IMAP: %1 new messages.").arg(imported);
                if (detached) text += tr(" %1 server copies disappeared. Local copies were kept.").arg(detached);
                if (batch.more) text += tr(" Sync again to continue.");
                if (cursor.validity && cursor.validity != batch.validity)
                    text += tr(" The mailbox changed UIDVALIDITY. Previous UID mappings and queued flag changes were cleared.");
            } else text = tr("Could not save the IMAP batch. Sync again to retry.");
        }
        if (stopped) text += tr(" Stop requested. Sync again to continue.");
        else if (!batch.error.isEmpty()) text += " " + batch.error;
        status->setText(text);
        refresh();
        if (complete) complete(!stopped && stored && batch.error.isEmpty());
    });
    watcher->setFuture(QtConcurrent::run([endpoint = account.imap, mapped, cursor, changes, stop = stopReceive]() mutable {
        return readImap(std::move(endpoint), mapped, stop.get(), {}, cursor, changes);
    }));
}

void MailWorkspace::sendDraft() {
    if (stopReceive || folders->currentRow() != 1) return;
    const auto id = selection();
    auto account = selectedAccount(currentAccount());
    if (!id || account.smtp.host.isEmpty()) return;
    QSqlQuery message(database);
    message.prepare("SELECT sender,recipient,subject,raw FROM messages WHERE id=? AND account=? AND folder=1 AND digest IS NULL");
    message.addBindValue(id);
    message.addBindValue(account.id);
    if (!message.exec() || !message.next()) {
        status->setText(tr("Save an editable local draft before sending."));
        return;
    }
    const auto from = message.value(0).toString();
    const auto to = message.value(1).toString().split(',');
    QStringList addresses;
    for (const auto &address : to) addresses.append(address.trimmed());
    const auto title = message.value(2).toString();
    const auto raw = message.value(3).toByteArray();
    message.finish();
    if (from != account.address || !validMailAddress(from) || addresses.isEmpty() ||
        !std::all_of(addresses.cbegin(), addresses.cend(), validMailAddress)) {
        status->setText(tr("Use the selected account address and comma-separated recipient email addresses."));
        return;
    }
    QMessageBox review(QMessageBox::Question, tr("Confirm SMTP send"),
        tr("Send “%1” from %2 to %3 through %4?").arg(title, from, addresses.join(", "), account.smtp.host),
        QMessageBox::Yes | QMessageBox::No, this);
    review.setTextFormat(Qt::PlainText);
    review.setDefaultButton(QMessageBox::No);
    if (review.exec() != QMessageBox::Yes ||
        !enterMailCredential(this, account.smtp, account.login.isEmpty() ? account.address : account.login, account.id, "smtp")) return;
    QSqlQuery stage(database);
    stage.prepare("UPDATE messages SET folder=4,delivery=? WHERE id=? AND folder=1");
    stage.addBindValue(tr("Delivery pending or interrupted. Check the server before attempting another send."));
    stage.addBindValue(id);
    if (!stage.exec() || stage.numRowsAffected() != 1) {
        status->setText(tr("Could not stage the message in Outbox."));
        return;
    }
    stopReceive = std::make_shared<std::atomic_bool>(false);
    folders->setCurrentRow(4);
    refresh(id);
    status->setText(tr("Submitting with verified TLS…"));
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, id] {
        const auto error = watcher->result();
        watcher->deleteLater();
        stopReceive.reset();
        QSqlQuery finish(database);
        finish.prepare("UPDATE messages SET folder=?,delivery=? WHERE id=? AND folder=4");
        finish.addBindValue(error.isEmpty() ? 5 : 4);
        finish.addBindValue(error.isEmpty() ? QStringLiteral("") :
            tr("Delivery unconfirmed. Check the server before resending. %1").arg(error));
        finish.addBindValue(id);
        if (!finish.exec()) status->setText(tr("Delivery status could not be saved. Check the server."));
        else status->setText(error.isEmpty() ? tr("Server accepted the message.") : tr("Delivery could not be confirmed."));
        refresh();
    });
    watcher->setFuture(QtConcurrent::run([endpoint = std::move(account.smtp), from, addresses, raw, stop = stopReceive]() mutable {
        return submitSmtp(std::move(endpoint), from, addresses, raw, stop.get());
    }));
}


void MailWorkspace::reviewAttachments() {
    QSqlQuery message(database);
    message.prepare("SELECT raw FROM messages WHERE id=?");
    message.addBindValue(selection());
    if (!message.exec() || !message.next()) return;
    auto raw = message.value(0).toByteArray();
    raw.replace("\r\n", "\n");
    const auto headers = raw.left(raw.indexOf("\n\n")).toLower();
    if (!headers.contains("content-disposition:") && !headers.contains("multipart/")) {
        status->setText(tr("No supported attachment was found."));
        return;
    }
    QStringList names;
    const auto first = decodeNewsAttachment(raw, 0, &names, 1536 * 1024, true);
    if (names.isEmpty()) {
        status->setText(tr("No supported MIME attachment was found."));
        return;
    }
    QStringList choices;
    for (int index = 0; index < names.size(); ++index) choices.append(QString("%1. %2").arg(index + 1).arg(names.at(index)));
    bool accepted = false;
    const auto selected = QInputDialog::getItem(this, tr("Mail attachments"), tr("Choose a file to review"),
                                                choices, 0, false, &accepted);
    if (!accepted) return;
    const int index = choices.indexOf(selected);
    const auto attachment = index == 0 ? first : decodeNewsAttachment(raw, index, nullptr, 1536 * 1024, true);
    if (!attachment.isValid()) {
        status->setText(tr("The attachment is invalid, oversized or uses an unsupported encoding."));
        return;
    }
    QMessageBox review(QMessageBox::Question, tr("Accept mail attachment"),
        tr("Stage %1 (%2 bytes) in Downloads?").arg(attachment.filename).arg(attachment.bytes.size()),
        QMessageBox::Yes | QMessageBox::No, this);
    review.setTextFormat(Qt::PlainText);
    review.setDefaultButton(QMessageBox::No);
    if (review.exec() == QMessageBox::Yes && (!acceptAttachment || !acceptAttachment(attachment)))
        status->setText(tr("Could not stage the attachment in Downloads."));
}
