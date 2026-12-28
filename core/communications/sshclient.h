#pragma once
#include <QObject>
#include <QTimer>
#include <QElapsedTimer>
#include <libssh/libssh.h>

class SshClient : public QObject {
    Q_OBJECT
public:
    explicit SshClient(QObject *parent = nullptr);
    ~SshClient() override;
    bool start(const QString &host, int port, const QString &user, const QString &knownHosts, bool subsystem = false);
    bool busy() const { return session != nullptr; }
    void trust(bool accept);
    void authenticate(QByteArray password);
    void stop();
    bool send(const QByteArray &bytes);
    void resize(int width, int height);
signals:
    void status(const QString &message, bool online);
    void fingerprint(const QString &sha256);
    void passwordRequired();
    void authenticatedSession(ssh_session session);
    void data(const QByteArray &bytes);
private:
    enum class State { Connect, Trust, Password, Auth, Channel, Pty, Shell, Online };
    ssh_session session = nullptr;
    ssh_channel channel = nullptr;
    State state = State::Connect;
    QTimer poll;
    bool subsystemMode = false;
    QElapsedTimer deadline;
    QByteArray secret, outgoing;
    int columns = 80, rows = 25, remoteColumns = 0, remoteRows = 0;
    void advance();
    void requestPassword();
    void close();
    void fail(const QString &message);
};
