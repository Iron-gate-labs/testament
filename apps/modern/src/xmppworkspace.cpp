#include "savedpanels.h"
#include <QCryptographicHash>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include "xmppworkspace.h"
#include "xmppsession.h"
#include <QDateTime>
#include <QComboBox>
#include <QCheckBox>
#include <QInputDialog>
#include <QTimer>
#include <memory>
#include <QTextCursor>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QVBoxLayout>

static QWidget *xmppPanel(QWidget *parent, const QString &key, std::function<void()> incoming, QueueXmppAttachment queue) {
    auto *page = new QWidget(parent);
    auto *layout = new QVBoxLayout(page);
    auto *account = new QFormLayout;
    QSettings settings;
    auto *jid = new QLineEdit(settings.value(key + "/jid").toString());
    auto *host = new QLineEdit(settings.value(key + "/host").toString());
    auto *port = new QSpinBox;
    port->setRange(1, 65535);
    port->setValue(settings.value(key + "/port", 5222).toInt());
    auto *password = new QLineEdit;
    password->setEchoMode(QLineEdit::Password);
    password->setMaxLength(1024);
    account->addRow("Account address", jid);
    account->addRow("Server override", host);
    account->addRow("Port", port);
    account->addRow("Session password", password);
    auto *reconnect = new QCheckBox("Reconnect during this session");
    reconnect->setChecked(settings.value(key + "/reconnect", false).toBool());
    account->addRow(reconnect);
    QObject::connect(reconnect, &QCheckBox::toggled, page, [key](bool value) {
        QSettings().setValue(key + "/reconnect", value);
    });
    auto *rejoin = new QCheckBox("Rejoin saved rooms after signing in");
    rejoin->setChecked(settings.value(key + "/rejoin", false).toBool());
    account->addRow(rejoin);
    QObject::connect(rejoin, &QCheckBox::toggled, page, [key](bool value) {
        QSettings().setValue(key + "/rejoin", value);
    });

    layout->addLayout(account);
    auto *controls = new QHBoxLayout;
    auto *start = new QPushButton("Connect");
    auto *stop = new QPushButton("Disconnect");
    stop->setEnabled(false);
    auto *status = new QLabel("Disconnected");
    status->setTextFormat(Qt::PlainText);
    controls->addWidget(start);
    controls->addWidget(stop);
    controls->addWidget(status, 1);
    layout->addLayout(controls);
    auto *split = new QSplitter;
    auto *roster = new QListWidget;
    roster->setAccessibleName("XMPP contacts and presence");
    auto *history = new QPlainTextEdit;
    history->setReadOnly(true);
    history->setMaximumBlockCount(250);
    auto *roomSide = new QWidget;
    auto *roomLayout = new QVBoxLayout(roomSide);
    roomLayout->setContentsMargins(0, 0, 0, 0);
    auto *topic = new QLabel("No room topic");
    topic->setObjectName("xmppRoomTopic");
    topic->setWordWrap(true);
    topic->setTextFormat(Qt::PlainText);
    auto *occupants = new QListWidget;
    occupants->setObjectName("xmppRoomOccupants");
    occupants->setAccessibleName("XMPP room occupants");
    roomLayout->addWidget(topic);
    roomLayout->addWidget(occupants, 1);
    split->addWidget(roster);
    split->addWidget(history);
    split->addWidget(roomSide);
    split->setStretchFactor(1, 2);
    layout->addWidget(split, 1);
    auto *compose = new QHBoxLayout;
    auto *recipient = new QLineEdit;
    recipient->setPlaceholderText("Recipient address");
    auto *body = new QLineEdit;
    body->setPlaceholderText("Private message");
    body->setMaxLength(8192);
    auto *send = new QPushButton("Send");
    send->setEnabled(false);
    compose->addWidget(recipient);
    compose->addWidget(body, 1);
    compose->addWidget(send);
    layout->addLayout(compose);

    auto *session = new XmppSession(page);
    auto *files = new QHBoxLayout;
    auto *offer = new QPushButton("Send file…");
    auto *review = new QPushButton("Review file offer…");
    auto *cancelFile = new QPushButton("Cancel file transfer");
    auto *http = new QCheckBox("HTTPS upload");
    http->setToolTip("Upload to a discovered service and send its link after confirmation.");
    files->addWidget(http);
    review->setEnabled(false);
    cancelFile->setEnabled(false);
    offer->setEnabled(false);
    for (auto *control : {offer,review,cancelFile}) files->addWidget(control);
    files->addStretch();
    layout->addLayout(files);
    QObject::connect(session,&XmppSession::attachmentOffered,page,[=](const QString &sender,const QString &name,qint64 size) {
        if (!queue) { session->respondToAttachment(false); return; }
        review->setProperty("offerRevision",review->property("offerRevision").toULongLong() + 1);
        const bool https = sender.contains(QStringLiteral(" · "));
        review->setProperty("offer",size < 0 ?
            QString("Download %1 from %2 over HTTPS? The host will receive a request. Maximum size is 8 MiB.").arg(name,sender) :
            https ? QString("Download %1 (%2 bytes declared) from %3 over HTTPS? The host will receive a request. "
                            "The file is discarded unless it matches the declared size and any declared hash.")
                        .arg(name).arg(size).arg(sender) :
            QString("Receive %1 (%2 bytes) from %3?").arg(name).arg(size).arg(sender));
        review->setEnabled(true);
        cancelFile->setEnabled(true);
        offer->setEnabled(false);
        status->setText("Incoming file offer. Review it before accepting.");
        if (incoming) incoming();
    });
    QObject::connect(review,&QPushButton::clicked,page,[=] {
        const auto revision = review->property("offerRevision");
        QMessageBox prompt(QMessageBox::Question,"XMPP file offer",review->property("offer").toString(),
                           QMessageBox::Yes | QMessageBox::No,page);
        prompt.setTextFormat(Qt::PlainText);
        prompt.setDefaultButton(QMessageBox::No);
        const bool accepted = prompt.exec() == QMessageBox::Yes;
        if (!review->isEnabled() || review->property("offerRevision") != revision) return;
        session->respondToAttachment(accepted);
        review->setEnabled(false);
    });
    QObject::connect(cancelFile,&QPushButton::clicked,session,&XmppSession::cancelAttachment);
    QObject::connect(session,&XmppSession::attachmentStatus,page,[=](const QString &text,bool busy) {
        if (!busy) review->setEnabled(false);
        offer->setEnabled(session->connected() && !busy);
        cancelFile->setEnabled(busy);
        status->setText(text);
    });
    QObject::connect(session,&XmppSession::attachmentReady,page,[=](const QString &,const QString &name,const QByteArray &bytes) {
        if (!queue || !queue(name,bytes)) status->setText("The file could not be staged in Downloads.");
    });
    QObject::connect(session,&XmppSession::status,page,[=](const QString &,bool online,bool) {
        offer->setEnabled(online && !cancelFile->isEnabled());
        if (!online) review->setEnabled(false);
    });
    QObject::connect(session,&XmppSession::httpAttachmentApproval,page,
        [=](const QString &host,const QString &target,qint64 bytes) {
            QMessageBox prompt(QMessageBox::Question,"Approve HTTPS upload",
                QString("Upload %1 bytes to %2 and send the resulting link to %3? Anyone with the link may be able to download the file.")
                    .arg(bytes).arg(host,target),QMessageBox::Yes | QMessageBox::No,page);
            prompt.setTextFormat(Qt::PlainText);
            prompt.setDefaultButton(QMessageBox::No);
            session->approveHttpAttachment(prompt.exec() == QMessageBox::Yes);
        });
    QObject::connect(offer,&QPushButton::clicked,page,[=] {
        bool ok = false;
        const bool upload = http->isChecked();
        const auto target = QInputDialog::getText(page,"Send an XMPP file",
                                                 upload ? "Recipient’s bare XMPP address" : "Recipient’s full XMPP address including /resource",
                                                 QLineEdit::Normal,recipient->text().trimmed(),&ok).trimmed();
        if (!ok || target.isEmpty()) return;
        const auto path = QFileDialog::getOpenFileName(page,"Select a file to offer");
        if (path.isEmpty()) return;
        QFile file(path);
        const QFileInfo info(file);
        const qint64 limit = upload ? XmppSession::httpAttachmentLimit : 1536 * 1024;
        if (!info.isFile() || info.isSymLink() || info.size() <= 0 || info.size() > limit || !file.open(QIODevice::ReadOnly)) {
            status->setText(upload ? "Choose a regular file up to 8 MiB." : "Choose a regular file up to 1.5 MiB.");
            return;
        }
        if (upload) {
            if (!session->offerHttpAttachment(target,info.fileName(),file.read(limit + 1)))
                status->setText("Could not request an upload slot. Check the recipient, file size and upload service.");
            return;
        }
        QMessageBox prompt(QMessageBox::Question,"Offer XMPP file",QString("Offer %1 to %2?").arg(info.fileName(),target),
                           QMessageBox::Yes | QMessageBox::No,page);
        prompt.setTextFormat(Qt::PlainText);
        prompt.setDefaultButton(QMessageBox::No);
        if (prompt.exec() != QMessageBox::Yes) return;
        if (!session->sendAttachment(target,info.fileName(),file.read(limit + 1)))
            status->setText("Could not offer this file. Check the recipient, filename and connection.");
    });
    auto *join = new QPushButton("Join room…");
    auto *leave = new QPushButton("Leave room");
    auto *discover = new QPushButton("Discover rooms");
    discover->setEnabled(false);
    auto *presence = new QComboBox;
    presence->addItems({"Available", "Away", "Do not disturb"});
    presence->setAccessibleName("XMPP presence");
    for (auto *button : {join, leave, discover}) button->setEnabled(false);
    presence->setEnabled(false);
    controls->insertWidget(2, join);
    controls->insertWidget(3, leave);
    controls->insertWidget(4, discover);
    controls->insertWidget(5, presence);
    QObject::connect(presence, &QComboBox::currentIndexChanged, session,
                     [session](int index) { session->setPresence(index, {}); });
    const auto roomKey = [=] {
        const auto identity = jid->text().trimmed() + '\n' + host->text().trimmed() + '\n' + QString::number(port->value());
        return key + "/rooms/" + QString::fromLatin1(QCryptographicHash::hash(identity.toUtf8(), QCryptographicHash::Sha256).toHex());
    };
    auto *savedRooms = new QComboBox;
    savedRooms->setAccessibleName("Saved XMPP rooms");
    savedRooms->setObjectName("xmppSavedRooms");
    savedRooms->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    savedRooms->setPlaceholderText("Saved rooms");
    account->addRow("Rooms", savedRooms);
    const auto refreshRooms = [=] {
        const QSignalBlocker block(savedRooms);
        const auto chosen = savedRooms->currentData().toString();
        savedRooms->clear();
        const auto rooms = QSettings().value(roomKey()).toMap();
        for (auto it = rooms.cbegin(); it != rooms.cend() && savedRooms->count() < 20; ++it)
            savedRooms->addItem(it.key(), it.key());
        savedRooms->setCurrentIndex(savedRooms->findData(chosen));
        savedRooms->setEnabled(savedRooms->count() != 0);
    };
    QObject::connect(jid, &QLineEdit::textChanged, page, refreshRooms);
    QObject::connect(host, &QLineEdit::textChanged, page, refreshRooms);
    QObject::connect(port, &QSpinBox::valueChanged, page, refreshRooms);
    QObject::connect(savedRooms, &QComboBox::activated, page, [=] {
        recipient->setText(savedRooms->currentData().toString());
    });
    refreshRooms();
    auto pendingJoins = std::make_shared<QHash<QString, QString>>();
    QObject::connect(join, &QPushButton::clicked, page, [=] {
        bool ok = false;
        const auto known = QSettings().value(roomKey()).toMap();
        const auto selectedRoom = recipient->text().trimmed();
        const auto room = QInputDialog::getText(page, "Join XMPP room", "Room address",
            QLineEdit::Normal, known.contains(selectedRoom) ? selectedRoom : QString{}, &ok).trimmed();
        if (!ok) return;
        const auto nick = QInputDialog::getText(page, "Join XMPP room", "Nickname",
                                               QLineEdit::Normal, known.value(room, jid->text().section('@', 0)).toString(), &ok).trimmed();
        if (!ok) return;
        pendingJoins->insert(room, nick);
        if (!session->joinRoom(room, nick)) {
            pendingJoins->remove(room);
            status->setText("Could not request room membership.");
        }
    });
    QObject::connect(discover, &QPushButton::clicked, page, [=] {
        if (!session->discoverRooms()) status->setText("Connect before discovering rooms.");
        else status->setText("Looking for conference rooms…");
    });
    QObject::connect(session, &XmppSession::roomsDiscovered, page, [=](const QStringList &rooms, const QString &note) {
        status->setText(note);
        if (rooms.isEmpty()) return;
        bool ok = false;
        const auto chosen = QInputDialog::getItem(page, "Discovered XMPP rooms", "Room", rooms, 0, false, &ok);
        if (ok && !chosen.isEmpty()) recipient->setText(chosen);
    });
    QObject::connect(session, &XmppSession::roomOccupantsChanged, page, [=](const QString &room, const QStringList &names) {
        if (recipient->text().trimmed() != room) return;
        occupants->clear();
        occupants->addItems(names);
    });
    QObject::connect(session, &XmppSession::roomTopicChanged, page, [=](const QString &room, const QString &subject) {
        if (recipient->text().trimmed() != room) return;
        topic->setText(subject.isEmpty() ? "No room topic" : subject);
    });
    QObject::connect(session, &XmppSession::roomFailed, page, [=](const QString &room, const QString &reason) {
        status->setText(room + ": " + reason);
    });
    QObject::connect(recipient, &QLineEdit::textChanged, page, [=](const QString &room) {
        occupants->clear();
        occupants->addItems(session->roomOccupants(room.trimmed()));
        const auto subject = session->roomTopic(room.trimmed());
        topic->setText(subject.isEmpty() ? "No room topic" : subject);
    });
    QObject::connect(leave, &QPushButton::clicked, page, [=] {
        const auto room = recipient->text().trimmed();
        if (!session->leaveRoom(room)) {
            status->setText("Select a joined room to leave.");
            return;
        }
        QSettings stored;
        auto rooms = stored.value(roomKey()).toMap();
        rooms.remove(room);
        stored.setValue(roomKey(), rooms);
        refreshRooms();
    });
    QObject::connect(session, &XmppSession::roomStatus, page, [=](const QString &room, bool joined) {
        if (joined) {
            recipient->setText(room);
            const auto nick = pendingJoins->take(room);
            QSettings stored;
            auto rooms = stored.value(roomKey()).toMap();
            if (!nick.isEmpty() && (rooms.contains(room) || rooms.size() < 20)) {
                rooms.insert(room, nick);
                stored.setValue(roomKey(), rooms);
                refreshRooms();
            }
        } else pendingJoins->remove(room);
        status->setText(joined ? "Joined " + room : "Left " + room);
    });
    const auto historyKey = [=] {
        QSettings saved;
        const auto endpoint = saved.value(key + "/jid").toString() + '\n' +
            saved.value(key + "/host").toString() + '\n' + saved.value(key + "/port", 5222).toString();
        return key + "/history/" + QString::fromLatin1(QCryptographicHash::hash(endpoint.toUtf8(), QCryptographicHash::Sha256).toHex());
    };
    const auto refresh = [=] {
        const auto selected = recipient->text().trimmed();
        const auto messages = QSettings().value(historyKey()).toList();
        QStringList lines;
        for (const auto &value : messages.mid(qMax(0, messages.size() - 160))) {
            const auto row = value.toMap();
            if (selected.isEmpty() || row.value("address").toString() == selected) lines << row.value("text").toString();
        }
        history->setPlainText(lines.join('\n'));
        history->moveCursor(QTextCursor::End);
    };
    auto *forget = new QPushButton("Clear history…");
    controls->insertWidget(2, forget);
    QObject::connect(forget, &QPushButton::clicked, page, [=] {
        if (QMessageBox::question(page, "Clear history", "Delete the conversation history for this saved endpoint?") != QMessageBox::Yes) return;
        QSettings().remove(historyKey());
        refresh();
    });
    QObject::connect(recipient, &QLineEdit::textChanged, page, refresh);
    refresh();
    QObject::connect(start, &QPushButton::clicked, page, [=] {
        auto secret = password->text();
        password->clear();
        if (session->connectAccount(jid->text().trimmed(), host->text().trimmed(), port->value(), secret, reconnect->isChecked())) {
            QSettings accountSettings;
            accountSettings.setValue(key + "/jid", jid->text().trimmed());
            accountSettings.setValue(key + "/host", host->text().trimmed());
            accountSettings.setValue(key + "/port", port->value());
            refresh();
        } else status->setText("Enter an account address and session password.");
        secret.fill(QChar::Null);
    });
    QObject::connect(stop, &QPushButton::clicked, session, &XmppSession::disconnectAccount);
    const auto wasOnline = std::make_shared<bool>(false);
    QObject::connect(session, &XmppSession::status, page, [=](const QString &text, bool online, bool busy) {
        const bool signedIn = online && !*wasOnline;
        *wasOnline = online;
        if (!online) pendingJoins->clear();
        status->setText(text);
        start->setEnabled(!busy);
        stop->setEnabled(busy);
        jid->setEnabled(!busy);
        host->setEnabled(!busy);
        port->setEnabled(!busy);
        password->setEnabled(!busy);
        reconnect->setEnabled(!busy);
        send->setEnabled(online);
        join->setEnabled(online);
        leave->setEnabled(online);
        discover->setEnabled(online);
        presence->setEnabled(online);
        if (!online) {
            occupants->clear();
            topic->setText("No room topic");
        }
        if (signedIn && rejoin->isChecked()) {
            QTimer::singleShot(0, page, [=] {
                if (!session->connected() || !rejoin->isChecked()) return;
                const auto rooms = QSettings().value(roomKey()).toMap();
                int attempts = 0;
                for (auto it = rooms.cbegin(); it != rooms.cend() && attempts < 20; ++it, ++attempts)
                    session->joinRoom(it.key(), it->toString());
            });
        }
    });
    QObject::connect(session, &XmppSession::contacts, page, [=](const QStringList &rows) {
        roster->clear();
        roster->addItems(rows);
    });
    QObject::connect(roster, &QListWidget::itemActivated, page, [=](QListWidgetItem *item) {
        recipient->setText(item->text().section(" · ", 0, 0));
    });
    QObject::connect(session, &XmppSession::message, page, [=](const QString &address, const QString &text, bool outgoing) {
        if (!outgoing && incoming) incoming();
        QSettings saved;
        const auto name = historyKey();
        auto messages = saved.value(name).toList();
        const auto line = QString("[%1] %2 %3\n%4").arg(QDateTime::currentDateTime().toString(Qt::ISODate),
                                                      outgoing ? "To" : "From", address, text);
        messages << QVariantMap{{"address", address}, {"text", line}};
        saved.setValue(name, messages.mid(qMax(0, messages.size() - 160)));
        refresh();
    });
    const auto submit = [=] {
        if (session->sendMessage(recipient->text().trimmed(), body->text())) body->clear();
        else status->setText("Could not send. Check the recipient and connection.");
    };
    QObject::connect(send, &QPushButton::clicked, page, submit);
    QObject::connect(body, &QLineEdit::returnPressed, page, submit);
    return page;
}

QWidget *createXmppWorkspace(QWidget *parent, std::function<void()> incoming, QueueXmppAttachment queue) {
    return createSavedPanels("xmpp", "account", parent, [incoming,queue](const QString &key, QWidget *owner) {
        return xmppPanel(owner, key, incoming, queue);
    });
}
