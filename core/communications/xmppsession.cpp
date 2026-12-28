#include "xmppsession.h"
#include "pinnedhttps.h"
#include "qxmppdisco.h"
#include <QFutureWatcher>
#include <QSslConfiguration>
#include <QSslCertificate>
#include <QtConcurrent/QtConcurrentRun>
#include <atomic>
#include <QXmppClient.h>
#include <QXmppConfiguration.h>
#include <QXmppMessage.h>
#include <QXmppOutOfBandUrl.h>
#include <QXmppMucManager.h>
#include <QXmppPresence.h>
#include <QXmppRosterManager.h>
#include <QXmppTransferManager.h>
#include <QXmppDiscoveryManager.h>
#include <QXmppDiscoveryIq.h>
#include <QXmppStanza.h>
#include <QXmppHttpUploadIq.h>
#include <QXmppUploadRequestManager.h>
#include <QXmppTask.h>
#include <QMimeDatabase>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <optional>
#include <algorithm>
#include <QBuffer>
#include <QPointer>
#include <QSslError>
#include <QTimer>
#include <QSet>
#include <QRegularExpression>
#include <QCryptographicHash>
#include <QHostAddress>
#include <QHostInfo>
#include <QXmppFileShare.h>
#include <QXmppEncryptedFileSource.h>
#include <QXmppFileMetadata.h>
#include <QXmppHash.h>
#include <QXmppHttpFileSource.h>

namespace {
constexpr qint64 attachmentLimit = 1536 * 1024;

bool safeAttachmentName(const QString &name) {
    static const QRegularExpression safe(R"(^[A-Za-z0-9][A-Za-z0-9._ -]{0,119}\z)");
    return safe.match(name).hasMatch() && !name.endsWith('.') && !name.endsWith(' ');
}

bool secureSlotUrl(const QUrl &url) {
    return url.isValid() && url.scheme() == "https" && !url.host().isEmpty() &&
           url.userInfo().isEmpty() && !url.hasFragment() && url.toEncoded().size() <= 4096;
}

QNetworkRequest attachmentRequest(const QUrl &url) {
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,QNetworkRequest::Manual);
    request.setTransferTimeout(20000);
    return request;
}

class BoundedAttachment final : public QBuffer {
public:
    BoundedAttachment(qint64 size, QObject *parent) : QBuffer(parent), limit(size) {}
protected:
    qint64 writeData(const char *bytes, qint64 size) override {
        if (size < 0 || pos() < 0 || pos() > limit || size > limit - pos()) return -1;
        return QBuffer::writeData(bytes, size);
    }
private:
    const qint64 limit;
};

bool bareAddress(const QString &value) {
    static const QRegularExpression address(QStringLiteral(R"(^[^\s@/]+@[^\s@/]+$)"));
    return value.size() <= 512 && address.match(value).hasMatch();
}
}
struct XmppSession::Impl {
    QXmppClient client;
    QXmppMucManager *muc = nullptr;
    QXmppTransferManager *transfers = nullptr;
    QPointer<QXmppTransferJob> attachment;
    QXmppUploadRequestManager *uploads = nullptr;
    QNetworkAccessManager network;
    QSet<QString> uploadDiscoveryTargets;
    QPointer<QNetworkReply> uploadReply;
    struct Download {
        QUrl url;
        QString sender, name;
        qint64 size = -1;                                   // Declared by XEP-0446 metadata.
        QList<QPair<QCryptographicHash::Algorithm, QByteArray>> hashes;  // XEP-0300 digests.
    };
    QString accountHost;
    bool resolving = false;  // An approved download is resolving, checking or transferring.
    std::shared_ptr<std::atomic_bool> downloadStop;
    std::optional<Download> offeredDownload;
    QPointer<QNetworkReply> downloadReply;
    bool attachmentBusy() const {
        return attachment || !uploadBytes.isEmpty() || offeredDownload || downloadReply || resolving;
    }
    quint64 downloadGeneration = 0;
    std::optional<QXmppHttpUploadSlotIq> slot;
    QByteArray uploadBytes;
    QString uploadRecipient;
    quint64 uploadGeneration = 0;
    bool busy = false;
    QString failure;
    QTimer retry;
    QXmppConfiguration saved;
    bool allowReconnect = false, wasOnline = false, transient = true;
    int failures = 0;
};
XmppSession::XmppSession(QObject *parent) : QObject(parent), impl(std::make_unique<Impl>()) {
    auto &client = impl->client;
    impl->muc = new QXmppMucManager;
    client.addExtension(impl->muc);
    impl->transfers = new QXmppTransferManager;
    impl->transfers->setSupportedMethods(QXmppTransferJob::InBandMethod);
    client.addExtension(impl->transfers);
    impl->uploads = new QXmppUploadRequestManager;
    client.addExtension(impl->uploads);
    connect(&client, &QXmppClient::connected, this, [this] {
        auto *discovery = impl->client.findExtension<QXmppDiscoveryManager>();
        if (!discovery) return;
        const auto domain = impl->client.configuration().domain();
        impl->uploadDiscoveryTargets = {domain};
        discovery->requestInfo(domain);
        testamentRequestDiscoItems(discovery, this, domain, [this, discovery, domain](const QList<TestamentDiscoItem> &items) {
            if (!connected() || impl->client.configuration().domain() != domain) return;
            for (const auto &item : items.mid(0,16))
                if (item.node.isEmpty() && !item.jid.isEmpty() &&
                    !item.jid.contains(QRegularExpression("[@/\\s]"))) {
                    impl->uploadDiscoveryTargets.insert(item.jid);
                    discovery->requestInfo(item.jid);
                }
        });
    });
    connect(impl->transfers, &QXmppTransferManager::fileReceived, this, [this](QXmppTransferJob *job) {
        if (!connected() || impl->attachmentBusy() || !safeAttachmentName(job->fileName()) ||
            job->fileSize() <= 0 || job->fileSize() > attachmentLimit) {
            connect(job, &QXmppTransferJob::finished, job, &QObject::deleteLater);
            job->abort();
            return;
        }
        impl->attachment = job;
        auto *output = new BoundedAttachment(job->fileSize(),job);
        connect(job, &QXmppTransferJob::finished, this, [this, job, output] {
            impl->attachment.clear();
            const bool complete = job->error() == QXmppTransferJob::NoError && output->data().size() == job->fileSize();
            emit attachmentStatus(complete ? tr("Attachment received.") : tr("Attachment declined, incomplete or cancelled."),false);
            if (complete) emit attachmentReady(job->jid(),job->fileName(),output->data());
            job->deleteLater();
        });
        job->setProperty("receiptBuffer",QVariant::fromValue(static_cast<QObject *>(output)));
        QTimer::singleShot(120000,job,[job] { if (job->state() != QXmppTransferJob::FinishedState) job->abort(); });
        emit attachmentOffered(job->jid(),job->fileName(),job->fileSize());
    });
    impl->retry.setSingleShot(true);
    connect(&impl->retry, &QTimer::timeout, this, [this] {
        if (!impl->allowReconnect) return;
        impl->failure.clear();
        impl->transient = true;
        impl->client.connectToServer(impl->saved);
    });
    connect(&client, &QXmppClient::connected, this, [this] {
        impl->wasOnline = true;
        impl->failures = 0;
        emit status(tr("Connected (TLS)"), true, true);
    });
    connect(&client, &QXmppClient::disconnected, this, [this] {
        cancelAttachment();
        impl->uploadDiscoveryTargets.clear();
        impl->client.configuration().setPassword({});
        emit contacts({});
        if (impl->allowReconnect && impl->wasOnline && impl->transient && impl->failures < 5) {
            const int delay = 5 << impl->failures++;
            impl->retry.start(delay * 1000);
            emit status(tr("Disconnected. Reconnecting in %1 s.").arg(delay), false, true);
            return;
        }
        impl->saved.setPassword({});
        impl->allowReconnect = false;
        impl->busy = false;
        emit status(impl->failure.isEmpty() ? tr("Disconnected") : impl->failure, false, false);
    });
    connect(&client, &QXmppClient::sslErrors, this, [this](const QList<QSslError> &) {
        impl->transient = false;
        impl->failure = tr("TLS certificate verification failed.");
        emit status(impl->failure, false, impl->busy);
    });
    connect(&client, &QXmppClient::errorOccurred, this, [this](const auto &) {
        const auto socket = impl->client.socketError();
        impl->transient = impl->transient && (socket == QAbstractSocket::RemoteHostClosedError ||
            socket == QAbstractSocket::NetworkError || socket == QAbstractSocket::SocketTimeoutError ||
            socket == QAbstractSocket::ConnectionRefusedError);
        if (impl->failure.isEmpty())
            impl->failure = tr("Connection or authentication failed.");
        emit status(impl->failure, false, impl->busy);
    });
    connect(&client, &QXmppClient::messageReceived, this, [this](const QXmppMessage &message) {
        if (message.type() == QXmppMessage::GroupChat) return;
        const auto sender = message.from().section('/',0,0).left(512);
        if (!message.body().isEmpty()) emit this->message(sender,message.body().left(8192),false);
        if (impl->attachmentBusy() || !bareAddress(sender)) return;
        Impl::Download offer;
        offer.sender = sender;
        QString refusal;
        const auto &shares = message.sharedFiles();
        if (!shares.isEmpty()) {
            // XEP-0447 Stateless File Sharing carries name, size and hashes with its sources.
            // When a client also adds an XEP-0066 fallback, the share is the single offer.
            if (shares.size() != 1) refusal = tr("only one shared file per message is supported");
            else {
                const auto &share = shares.first();
                for (const auto &source : share.httpSources()) {
                    const QUrl candidate(source.url().toString(QUrl::FullyEncoded), QUrl::StrictMode);
                    if (secureSlotUrl(candidate)) { offer.url = candidate; break; }
                }
                if (offer.url.isEmpty())
                    refusal = !share.encryptedSources().isEmpty() && share.httpSources().isEmpty()
                        ? tr("encrypted file sharing is not supported; ask the sender to share the file unencrypted")
                        : tr("the file has no HTTPS source");
                const auto &metadata = share.metadata();
                if (metadata.size()) {
                    if (*metadata.size() == 0 || *metadata.size() > quint64(httpAttachmentLimit))
                        refusal = tr("the sender declares %1 bytes; the limit is 8 MiB").arg(*metadata.size());
                    else offer.size = qint64(*metadata.size());
                }
                for (const auto &hash : metadata.hashes()) {
                    std::optional<QCryptographicHash::Algorithm> algorithm;
                    switch (hash.algorithm()) {
                    case QXmpp::HashAlgorithm::Sha256: algorithm = QCryptographicHash::Sha256; break;
                    case QXmpp::HashAlgorithm::Sha384: algorithm = QCryptographicHash::Sha384; break;
                    case QXmpp::HashAlgorithm::Sha512: algorithm = QCryptographicHash::Sha512; break;
                    case QXmpp::HashAlgorithm::Sha3_256: algorithm = QCryptographicHash::Sha3_256; break;
                    case QXmpp::HashAlgorithm::Sha3_512: algorithm = QCryptographicHash::Sha3_512; break;
                    case QXmpp::HashAlgorithm::Blake2b_256: algorithm = QCryptographicHash::Blake2b_256; break;
                    case QXmpp::HashAlgorithm::Blake2b_512: algorithm = QCryptographicHash::Blake2b_512; break;
                    default: break;  // MD5 and SHA-1 are not accepted as integrity evidence.
                    }
                    if (algorithm && !hash.hash().isEmpty()) offer.hashes.append({*algorithm, hash.hash()});
                }
                offer.name = stagingName(metadata.filename().value_or(offer.url.fileName()));
            }
        } else if (message.outOfBandUrls().size() == 1) {
            const QUrl url(message.outOfBandUrl(),QUrl::StrictMode);
            if (!secureSlotUrl(url)) refusal = tr("the file link does not use HTTPS");
            else {
                offer.url = url;
                const auto basename = url.fileName();
                offer.name = safeAttachmentName(basename) ? basename : stagingName(basename);
            }
        } else return;
        if (refusal.isEmpty() && !fileHostPermitted(offer.url, impl->accountHost))
            refusal = tr("the file host is on a private or local network");
        if (!refusal.isEmpty()) {
            emit attachmentStatus(tr("An incoming file from %1 was not offered: %2.").arg(sender, refusal), false);
            return;
        }
        impl->offeredDownload = offer;
        const auto generation = ++impl->downloadGeneration;
        emit attachmentOffered(sender + " · " + offer.url.authority(), offer.name, offer.size);
        QTimer::singleShot(120000,this,[this,generation] {
            if (generation == impl->downloadGeneration && impl->offeredDownload) cancelAttachment();
        });
    });
    auto *roster = client.findExtension<QXmppRosterManager>();
    if (roster) {
        const auto refresh = [this, roster] {
            QStringList rows;
            for (const auto &jid : roster->getRosterBareJids()) {
                if (rows.size() == 500) break;
                rows << jid + (roster->getAllPresencesForBareJid(jid).isEmpty() ? " · Offline" : " · Online");
            }
            emit contacts(rows);
        };
        connect(roster, &QXmppRosterManager::rosterReceived, this, refresh);
        connect(roster, &QXmppRosterManager::itemAdded, this, refresh);
        connect(roster, &QXmppRosterManager::itemChanged, this, refresh);
        connect(roster, &QXmppRosterManager::itemRemoved, this, refresh);
        connect(roster, &QXmppRosterManager::presenceChanged, this, refresh);
    }
}
XmppSession::~XmppSession() {
    if (impl->downloadStop) impl->downloadStop->store(true);
    if (impl->uploadReply) impl->uploadReply->disconnect(this);
    if (impl->downloadReply) impl->downloadReply->disconnect(this);
    if (impl->attachment) impl->attachment->disconnect(this);
    impl->client.disconnect(this);
    impl->client.disconnectFromServer();
}
bool XmppSession::connected() const { return impl->client.isConnected(); }
bool XmppSession::connectAccount(const QString &jid, const QString &host, int port, const QString &password, bool reconnect) {
    if (impl->busy || !bareAddress(jid) || host.size() > 253 || host.contains(QRegularExpression("[\\s/@]"))
        || port < 1 || port > 65535 || password.isEmpty() || password.size() > 1024)
        return false;
    QXmppConfiguration configuration;
    configuration.setUser(jid.section('@', 0, 0));
    configuration.setDomain(jid.section('@', 1, 1));
    configuration.setHost(host);
    configuration.setPort(port);
    impl->accountHost = host;
    configuration.setPassword(password);
    configuration.setStreamSecurityMode(QXmppConfiguration::TLSRequired);
    configuration.setIgnoreSslErrors(false);
    configuration.setAutoReconnectionEnabled(false);
    impl->busy = true;
    impl->allowReconnect = reconnect;
    impl->wasOnline = false;
    impl->transient = true;
    impl->failures = 0;
    if (reconnect) impl->saved = configuration;
    impl->failure.clear();
    emit status(tr("Connecting…"), false, true);
    impl->client.connectToServer(configuration);
    return true;
}
void XmppSession::disconnectAccount() {
    const bool waiting = impl->retry.isActive();
    impl->allowReconnect = false;
    impl->retry.stop();
    impl->saved.setPassword({});
    if (waiting) {
        impl->busy = false;
        emit status(tr("Disconnected"), false, false);
    } else impl->client.disconnectFromServer();
}
bool XmppSession::sendMessage(const QString &jid, const QString &body) {
    if (!connected() || !bareAddress(jid) || body.trimmed().isEmpty() || body.size() > 8192)
        return false;
    for (auto *room : impl->muc->rooms()) {
        if (room->jid() == jid) return room->isJoined() && room->sendMessage(body);
    }
    QXmppMessage packet({}, jid, body);
    packet.setType(QXmppMessage::Chat);
    if (!impl->client.sendPacket(packet)) return false;
    emit message(jid, body, true);
    return true;
}


bool XmppSession::joinRoom(const QString &jid, const QString &nick) {
    if (!connected() || !bareAddress(jid) || nick.isEmpty() || nick.size() > 64 ||
        nick.contains(QRegularExpression("[/\\x00-\\x1f]"))) return false;
    for (auto *room : impl->muc->rooms()) {
        if (room->jid() != jid) continue;
        if (room->isJoined()) return true;
        room->setNickName(nick);
        return room->join();
    }
    if (impl->muc->rooms().size() >= 20) return false;
    auto *room = impl->muc->addRoom(jid);
    if (!room) return false;
    room->setNickName(nick);
    connect(room, &QXmppMucRoom::isJoinedChanged, this, [this, room] {
        emit roomStatus(room->jid(), room->isJoined());
        if (room->isJoined()) {
            emit roomTopicChanged(room->jid(), room->subject());
            emit roomOccupantsChanged(room->jid(), roomOccupants(room->jid()));
        }
    });
    connect(room, &QXmppMucRoom::participantsChanged, this, [this, room] {
        emit roomOccupantsChanged(room->jid(), roomOccupants(room->jid()));
    });
    connect(room, &QXmppMucRoom::subjectChanged, this, [this, room](const QString &subject) {
        emit roomTopicChanged(room->jid(), subject.left(500));
    });
    connect(room, &QXmppMucRoom::kicked, this, [this, room](const QString &, const QString &reason) {
        emit roomFailed(room->jid(), reason.isEmpty() ? tr("You were removed from the room.") : reason.left(240));
    });
    connect(room, &QXmppMucRoom::error, this, [this, room](const QXmppStanza::Error &error) {
        emit roomFailed(room->jid(), error.text().isEmpty() ? tr("The room request failed.") : error.text().left(240));
    });
    connect(room, &QXmppMucRoom::messageReceived, this, [this, room](const QXmppMessage &message) {
        if (message.body().isEmpty()) return;
        const auto nick = message.from().section('/', 1).left(64);
        emit this->message(room->jid(), nick + ": " + message.body().left(8000), nick == room->nickName());
    });
    return room->join();
}

QStringList XmppSession::roomOccupants(const QString &jid) const {
    for (auto *room : impl->muc->rooms()) {
        if (room->jid() != jid) continue;
        QStringList occupants;
        for (const auto &participant : room->participants()) {
            const auto nick = participant.section('/', 1).left(64);
            if (!nick.isEmpty() && !occupants.contains(nick)) occupants.append(nick);
        }
        occupants.sort(Qt::CaseInsensitive);
        return occupants;
    }
    return {};
}

QString XmppSession::roomTopic(const QString &jid) const {
    for (auto *room : impl->muc->rooms())
        if (room->jid() == jid) return room->subject();
    return {};
}

bool XmppSession::discoverRooms() {
    if (!connected()) return false;
    auto *discovery = impl->client.findExtension<QXmppDiscoveryManager>();
    if (!discovery) {
        emit roomsDiscovered({}, tr("This session cannot discover rooms."));
        return false;
    }
    const auto domain = impl->client.configuration().domain();
    const auto collect = [this, discovery](const QString &service) {
        testamentRequestDiscoItems(discovery, this, service, [this, service](const QList<TestamentDiscoItem> &items) {
            QStringList rooms;
            for (const auto &item : items) {
                if (bareAddress(item.jid) && !rooms.contains(item.jid) && rooms.size() < 200) rooms.append(item.jid);
            }
            emit roomsDiscovered(rooms, rooms.isEmpty()
                ? tr("No rooms were listed by %1.").arg(service)
                : tr("%1 rooms listed by %2.").arg(rooms.size()).arg(service));
        });
    };
    testamentRequestDiscoItems(discovery, this, domain, [this, discovery, domain, collect](const QList<TestamentDiscoItem> &items) {
        QStringList services;
        for (const auto &item : items.mid(0, 16)) {
            if (!item.jid.isEmpty() && !item.jid.contains('/') && !services.contains(item.jid)) services.append(item.jid);
        }
        if (services.isEmpty()) services.append(QStringLiteral("conference.") + domain);
        for (const auto &service : services.mid(0, 4)) {
            testamentRequestDiscoInfo(discovery, this, service, [collect, service](const auto &info) {
                bool conference = service.startsWith(QLatin1String("conference.")) || testamentDiscoIsConference(info);
                if (conference) collect(service);
            });
        }
    });
    return true;
}

bool XmppSession::leaveRoom(const QString &jid) {
    for (auto *room : impl->muc->rooms()) if (room->jid() == jid && room->isJoined()) return room->leave();
    return false;
}

void XmppSession::setPresence(int state, const QString &text) {
    if (!connected() || state < 0 || state > 2) return;
    QXmppPresence value;
    const QXmppPresence::AvailableStatusType states[]{QXmppPresence::Online, QXmppPresence::Away, QXmppPresence::DND};
    value.setAvailableStatusType(states[state]);
    value.setStatusText(text.left(160));
    impl->client.setClientPresence(value);
}

bool XmppSession::sendAttachment(const QString &recipient, const QString &name, const QByteArray &bytes) {
    const auto slash = recipient.indexOf('/');
    if (!connected() || impl->attachmentBusy() || slash < 1 || slash == recipient.size()-1 || recipient.size() > 768 ||
        !bareAddress(recipient.left(slash)) || recipient.contains(QRegularExpression("[\\p{Cc}\\p{Cf}]")) ||
        !safeAttachmentName(name) || bytes.isEmpty() || bytes.size() > attachmentLimit) return false;
    auto *input = new QBuffer(this);
    input->setData(bytes);
    if (!input->open(QIODevice::ReadOnly)) { delete input; return false; }
    QXmppTransferFileInfo file;
    file.setName(name);
    file.setSize(bytes.size());
    auto *job = impl->transfers->sendFile(recipient,input,file);
    if (!job) { delete input; return false; }
    input->setParent(job);
    impl->attachment = job;
    connect(job,&QXmppTransferJob::finished,this,[this,job] {
        impl->attachment.clear();
        emit attachmentStatus(job->error() == QXmppTransferJob::NoError ? tr("Attachment sent.") :
                              tr("Attachment could not be sent."),false);
        job->deleteLater();
    });
    QTimer::singleShot(120000,job,[job] { if (job->state() != QXmppTransferJob::FinishedState) job->abort(); });
    emit attachmentStatus(tr("Waiting for the recipient to accept the file…"),true);
    return true;
}

void XmppSession::respondToAttachment(bool accept) {
    if (impl->offeredDownload) {
        if (accept) downloadOfferedFile();
        else cancelAttachment();
        return;
    }
    auto *job = impl->attachment.data();
    if (!job || job->direction() != QXmppTransferJob::IncomingDirection || job->state() != QXmppTransferJob::OfferState) return;
    auto *output = qobject_cast<QBuffer *>(job->property("receiptBuffer").value<QObject *>());
    if (!accept || !output || !output->open(QIODevice::WriteOnly)) { job->abort(); return; }
    job->accept(output);
    emit attachmentStatus(tr("Receiving in-band attachment…"),true);
}

namespace {
bool localNetworkHost(const QString &host) {
    const auto name = host.toLower();
    if (name.isEmpty()) return false;
    QHostAddress literal;
    if (literal.setAddress(name)) return XmppSession::privateNetworkAddress(literal);
    return name == "localhost" || name.endsWith(".localhost") || name.endsWith(".local") ||
           name.endsWith(".internal") || name.endsWith(".home.arpa") || !name.contains('.');
}
}

namespace {
PinnedResolver &testResolver() {
    static PinnedResolver resolver;
    return resolver;
}
}

void XmppSession::setResolverForTesting(const std::function<QList<QHostAddress>(const QString &)> &resolver) {
    testResolver() = resolver;
}

void XmppSession::downloadOfferedFile() {
    if (!impl->offeredDownload || !connected()) return;
    const auto offer = *impl->offeredDownload;
    impl->offeredDownload.reset();
    const auto generation = ++impl->downloadGeneration;
    emit attachmentStatus(tr("Downloading approved XMPP attachment over HTTPS…"),true);
    // The worker resolves the host once, checks every address and pins the connection to them.
    PinnedFetch fetch;
    fetch.url = offer.url;
    fetch.allowPrivate = localNetworkHost(impl->accountHost);
    fetch.limit = offer.size > 0 ? offer.size : httpAttachmentLimit;
    for (const auto &certificate : QSslConfiguration::defaultConfiguration().caCertificates())
        fetch.caCertificatesPem += certificate.toPem();
    impl->downloadStop = std::make_shared<std::atomic_bool>(false);
    impl->resolving = true;
    auto *watcher = new QFutureWatcher<PinnedResult>(this);
    connect(watcher, &QFutureWatcher<PinnedResult>::finished, this, [this, watcher, offer, generation] {
        watcher->deleteLater();
        auto result = watcher->result();
        if (generation != impl->downloadGeneration) { result.body.fill('\0'); return; }
        impl->resolving = false;
        impl->downloadStop.reset();
        bool complete = result.error.isEmpty() && result.status == 200 && !result.body.isEmpty();
        QString problem = result.error.isEmpty()
            ? (result.status >= 300 && result.status < 400 ? tr("The file host answered with a redirect, which Testament does not follow. Nothing was kept.")
                                                            : tr("The file could not be downloaded securely or exceeded 8 MiB."))
            : result.error;
        if (complete && offer.size > 0 && result.body.size() != offer.size) {
            complete = false;
            problem = tr("The file size differs from the size the sender declared. It was discarded.");
        }
        for (const auto &[algorithm, digest] : offer.hashes) {
            if (!complete) break;
            if (QCryptographicHash::hash(result.body, algorithm) != digest) {
                complete = false;
                problem = tr("The file does not match the sender's declared hash. It was discarded.");
            }
        }
        if (!complete) result.body.fill('\0');
        emit attachmentStatus(complete ? (offer.hashes.isEmpty() ? tr("Attachment downloaded.")
                                                                  : tr("Attachment downloaded and matched the sender's hash."))
                                       : problem,false);
        if (complete) emit attachmentReady(offer.sender,offer.name,result.body);
    });
    watcher->setFuture(QtConcurrent::run([fetch, stop = impl->downloadStop, resolver = testResolver()] {
        return pinnedHttpsGet(fetch, stop.get(), &XmppSession::privateNetworkAddress, resolver);
    }));
}

bool XmppSession::privateNetworkAddress(const QHostAddress &input) {
    QHostAddress address = input;
    bool mapped = false;
    const auto v4 = address.toIPv4Address(&mapped);
    if (mapped) address = QHostAddress(v4);
    if (address.isNull() || address.isLoopback() || address.isMulticast() || address.isLinkLocal() ||
        address.isSiteLocal() || address.isUniqueLocalUnicast() || address.isBroadcast() ||
        address == QHostAddress::AnyIPv4 || address == QHostAddress::AnyIPv6) return true;
    if (address.protocol() == QAbstractSocket::IPv4Protocol) {
        const auto value = address.toIPv4Address();
        for (const auto &[network, bits] : {qMakePair(0x00000000u, 8), qMakePair(0x0a000000u, 8), qMakePair(0x64400000u, 10),
                                            qMakePair(0xa9fe0000u, 16), qMakePair(0xac100000u, 12), qMakePair(0xc0a80000u, 16),
                                            qMakePair(0xc0000000u, 24), qMakePair(0xc6120000u, 15), qMakePair(0xf0000000u, 4)})
            if ((value >> (32 - bits)) == (network >> (32 - bits))) return true;
    }
    return false;
}

bool XmppSession::fileHostPermitted(const QUrl &url, const QString &accountHost) {
    if (!url.isValid() || url.host().isEmpty()) return false;
    if (localNetworkHost(accountHost)) return true;
    return !localNetworkHost(url.host());
}

QString XmppSession::stagingName(const QString &suggested) {
    auto name = suggested.section('/', -1).section('\\', -1).normalized(QString::NormalizationForm_KC).trimmed();
    static const QRegularExpression extensionSyntax(R"(\.[A-Za-z0-9]{1,10}$)");
    const auto extensionMatch = extensionSyntax.match(name);
    const auto extension = extensionMatch.hasMatch() ? extensionMatch.captured(0) : QString{};
    auto stem = name.left(name.size() - extension.size());
    QString safe;
    for (const auto c : stem) {
        const bool allowed = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                             c == '.' || c == '_' || c == '-' || c == ' ';
        safe += allowed ? c : QChar('_');
    }
    while (!safe.isEmpty() && !(safe.front().isLetterOrNumber() && safe.front().unicode() < 128)) safe.remove(0, 1);
    while (!safe.isEmpty() && (safe.endsWith('.') || safe.endsWith(' '))) safe.chop(1);
    bool meaningful = false;
    for (const auto c : safe) meaningful |= c.isLetterOrNumber();
    if (!meaningful) safe = QStringLiteral("xmpp-attachment");
    safe = safe.left(120 - extension.size()) + extension;
    return safeAttachmentName(safe) ? safe : QStringLiteral("xmpp-attachment");
}

bool XmppSession::offerHttpAttachment(const QString &recipient, const QString &name, const QByteArray &bytes) {
    if (!connected() || impl->attachmentBusy() || !bareAddress(recipient) ||
        recipient.contains(QRegularExpression("[\\p{Cc}\\p{Cf}]")) ||
        !safeAttachmentName(name) || bytes.isEmpty() || bytes.size() > httpAttachmentLimit) return false;
    QString service;
    for (const auto &candidate : impl->uploads->uploadServices()) {
        if (impl->uploadDiscoveryTargets.contains(candidate.jid()) &&
            (candidate.sizeLimit() <= 0 || candidate.sizeLimit() >= bytes.size())) {
            service = candidate.jid();
            break;
        }
    }
    if (service.isEmpty()) {
        emit attachmentStatus(tr("No discovered upload service accepts this file size. Try in-band transfer for smaller files."),false);
        return false;
    }
    const auto generation = ++impl->uploadGeneration;
    impl->uploadBytes = bytes;
    impl->uploadRecipient = recipient;
    emit attachmentStatus(tr("Requesting an HTTPS upload slot…"),true);
    QTimer::singleShot(120000,this,[this,generation] {
        if (generation == impl->uploadGeneration && !impl->uploadBytes.isEmpty()) cancelAttachment();
    });
    impl->uploads->requestSlot(name,bytes.size(),QMimeDatabase().mimeTypeForName("application/octet-stream"),service)
        .then(this,[this,generation](auto result) {
            if (generation != impl->uploadGeneration) return;
            const auto *slot = std::get_if<QXmppHttpUploadSlotIq>(&result);
            if (!slot || !secureSlotUrl(slot->putUrl()) || !secureSlotUrl(slot->getUrl())) {
                impl->uploadBytes.clear();
                emit attachmentStatus(tr("The service did not provide a valid HTTPS upload slot."),false);
                return;
            }
            impl->slot = *slot;
            emit httpAttachmentApproval(slot->putUrl().host(),impl->uploadRecipient,impl->uploadBytes.size());
        });
    return true;
}

void XmppSession::approveHttpAttachment(bool accepted) {
    if (!impl->slot || impl->uploadReply) return;
    if (!accepted || !connected()) { cancelAttachment(); return; }
    const auto slot = *impl->slot;
    auto request = attachmentRequest(slot.putUrl());
    request.setHeader(QNetworkRequest::ContentTypeHeader,"application/octet-stream");
    const auto headers = slot.putHeaders();
    for (auto it = headers.cbegin(); it != headers.cend(); ++it) {
        const auto key = it.key().toLower();
        const auto value = it.value();
        if ((key != "authorization" && key != "cookie" && key != "expires") ||
            value.size() > 2048 || value.contains(QRegularExpression("[\\p{Cc}\\p{Cf}]"))) {
            cancelAttachment();
            emit attachmentStatus(tr("The upload slot supplied an unsupported header."),false);
            return;
        }
        request.setRawHeader(key.toLatin1(),value.toUtf8());
    }
    auto *reply = impl->network.put(request,impl->uploadBytes);
    impl->uploadReply = reply;
    const auto generation = impl->uploadGeneration;
    connect(reply,&QIODevice::readyRead,reply,[reply] {
        if (reply->bytesAvailable() > 4096) reply->abort();
    });
    connect(reply,&QNetworkReply::finished,this,[this,reply,generation] {
        reply->deleteLater();
        if (generation != impl->uploadGeneration) return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto url = impl->slot->getUrl().toString(QUrl::FullyEncoded);
        const auto recipient = impl->uploadRecipient;
        impl->uploadReply.clear();
        impl->slot.reset();
        impl->uploadBytes.clear();
        if (reply->error() != QNetworkReply::NoError || status < 200 || status >= 300) {
            emit attachmentStatus(tr("Upload could not be confirmed. No link was sent."),false);
            return;
        }
        QXmppMessage packet({},recipient,url);
        packet.setOutOfBandUrl(url);
        packet.setType(QXmppMessage::Chat);
        const bool sent = connected() && impl->client.sendPacket(packet);
        emit attachmentStatus(sent ? tr("Upload link sent.") : tr("File uploaded, but the link could not be sent."),false);
    });
    emit attachmentStatus(tr("Uploading over HTTPS…"),true);
}

void XmppSession::cancelAttachment() {
    if (impl->offeredDownload || impl->downloadReply || impl->resolving) {
        ++impl->downloadGeneration;
        impl->resolving = false;
        if (impl->downloadStop) impl->downloadStop->store(true);
        impl->downloadStop.reset();
        impl->offeredDownload.reset();
        if (auto *reply = impl->downloadReply.data()) reply->abort();
        impl->downloadReply.clear();
        emit attachmentStatus(tr("Download declined or stopped."),false);
    }
    if (!impl->uploadBytes.isEmpty()) {
        ++impl->uploadGeneration;
        impl->slot.reset();
        impl->uploadBytes.clear();
        if (auto *reply = impl->uploadReply.data()) reply->abort();
        impl->uploadReply.clear();
        emit attachmentStatus(tr("Upload stopped. No link was sent."),false);
    }
    if (impl->attachment && impl->attachment->state() != QXmppTransferJob::FinishedState) impl->attachment->abort();
}
