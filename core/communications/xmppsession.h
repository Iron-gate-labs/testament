#pragma once
#include <QObject>
#include <QStringList>
#include <memory>
#include <functional>
#include <QList>

class QHostAddress;
class QUrl;

class XmppSession final : public QObject {
    Q_OBJECT
public:
    explicit XmppSession(QObject *parent = nullptr);
    ~XmppSession() override;
    bool connectAccount(const QString &jid, const QString &host, int port, const QString &password, bool reconnect = false);
    void disconnectAccount();
    bool sendMessage(const QString &jid, const QString &body);
    bool connected() const;
    bool sendAttachment(const QString &recipient, const QString &name, const QByteArray &bytes);
    static constexpr qint64 httpAttachmentLimit = 8 * 1024 * 1024;
    bool offerHttpAttachment(const QString &recipient, const QString &name, const QByteArray &bytes);
    void approveHttpAttachment(bool accepted);
    void respondToAttachment(bool accept);
    void cancelAttachment();
    bool joinRoom(const QString &room, const QString &nick);
    bool leaveRoom(const QString &room);
    bool discoverRooms();
    QStringList roomOccupants(const QString &room) const;
    QString roomTopic(const QString &room) const;
    void setPresence(int state, const QString &text);
    // Remote file hosts must be public unless the account's own server is on a loopback or
    // private network. Hostnames are resolved again before any request.
    static bool fileHostPermitted(const QUrl &url, const QString &accountHost);
    static bool privateNetworkAddress(const QHostAddress &address);
    // Reduces a sender-supplied file name to a safe local staging name.
    static QString stagingName(const QString &suggested);
    // Replaces host resolution for incoming HTTPS files in loopback fixtures only.
    static void setResolverForTesting(const std::function<QList<QHostAddress>(const QString &)> &resolver);
signals:
    void status(const QString &message, bool online, bool busy);
    void roomStatus(const QString &room, bool joined);
    void roomOccupantsChanged(const QString &room, const QStringList &occupants);
    void roomTopicChanged(const QString &room, const QString &topic);
    void roomFailed(const QString &room, const QString &reason);
    void roomsDiscovered(const QStringList &rooms, const QString &note);
    void httpAttachmentApproval(const QString &host, const QString &recipient, qint64 bytes);
    void attachmentOffered(const QString &sender, const QString &name, qint64 bytes);
    void attachmentReady(const QString &sender, const QString &name, const QByteArray &bytes);
    void attachmentStatus(const QString &message, bool busy);
    void contacts(const QStringList &addresses);
    void message(const QString &address, const QString &body, bool outgoing);
private:
    void downloadOfferedFile();
    struct Impl;
    std::unique_ptr<Impl> impl;
};
