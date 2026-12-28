#pragma once
#include "ircclient.h"
#include "irchistory.h"
#include "networkdirectory.h"
#include "dccoffer.h"
#include "newsattachment.h"
#include "scriptureengine.h"
#include <QWidget>
#include <QSet>
#include <QUrl>
#include <functional>

class QListWidget;
class QLabel;
class QComboBox;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTimer;

QString detectScriptureReference(ScriptureEngine &engine, const QString &message);

QString localScripturePreview(ScriptureEngine &engine, const QString &text, ScriptureReference &reference);

class FellowshipWorkspace : public QWidget {
public:
    explicit FellowshipWorkspace(ScriptureEngine &engine, QWidget *parent);
    std::function<void(const ScriptureReference &,const QString &,const QString &)> saveNewsQuotation;
    std::function<bool(const QString &,int,const QString &,const QString &,const QString &,int)> queueNewsArticle;
    std::function<bool(const QString &,const NewsAttachment &)> queueNewsAttachment;
    std::function<bool(const QString &,const QByteArray &)> queueXmppAttachment;
    std::function<bool(const DccOffer &)> acceptTransfer;
    std::function<void(const QUrl &)> queueEnclosure;
    std::function<void(const QString &,const QString &,int,const QString &)> trackXdcc;
    std::function<void(const QString &,const QString &,const QString &)> noteXdccQueue;
    std::function<void(const QString &,const ScriptureReference &)> openPassage;
    std::function<void(const QString &,const ScriptureReference &)> savePassage;
    std::function<void(const QString &,const ScriptureReference &)> openConnections;
protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
private:
    FellowshipWorkspace(ScriptureEngine &engine, QWidget *parent, bool primary, const QString &sessionId);
    struct Room {QStringList lines; QHash<QString,QString> names; QString topic; bool joined = false;};
    ScriptureEngine &engine;
    IrcClient client;
    IrcHistory persistentHistory;
    QString networkKey, sessionKey;
    IrcConnectOptions reconnectOptions;
    QTimer *retry = nullptr;
    QTimer *summaryTimer = nullptr;
    QLabel *connectionStatus = nullptr;
    void updateConnectionStatus();
    bool reconnectAllowed = false, registeredOnce = false;
    int attempts = 0;
    void useNetwork(const NetworkEntry &endpoint, bool reconnect);
    void showConnectionLog();
    void scheduleReconnect();
    void storeMembership(const QString &room, bool joined);
    void showPrivateConversation();
    QHash<QString,Room> rooms;
    QSet<QString> ignored;
    QListWidget *channels = nullptr;
    QPlainTextEdit *history, *participants, *preview;
    QLineEdit *composer;
    QLabel *status, *topic;
    QComboBox *translations;
    QPushButton *send,*insert,*open,*copy,*save,*connections;
    ScriptureReference reference;
    QString verseText, citation, candidate;
    QString currentRoom() const;
    void addMessage(const QString &room,const QString &sender,const QString &text,bool action,const QDateTime &time = {});
    void channelEvent(const QString &command,const QString &sender,const QStringList &args);
    void refreshRoom();
    void previewReference();
};
