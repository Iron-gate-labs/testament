#pragma once

#include <QObject>
#include <QThread>
#include <QStringList>

class SftpWorker;

class SftpClient : public QObject {
    Q_OBJECT
public:
    explicit SftpClient(QObject *parent = nullptr);
    ~SftpClient() override;
    void start(QString host, int port, QString user, QString knownHosts);
    void trust(bool accept);
    void authenticate(QByteArray password);
    void list(QString directory);
    void open(QString id, QString path);
    void read(QString id);
    void close(QString id);
    void stop();
    static bool safePath(const QString &path);
    static bool safeLeaf(const QString &name);

signals:
    void disconnected();
    void status(const QString &message, bool online);
    void fingerprint(const QString &fingerprint);
    void passwordRequired();
    void directoryListed(const QString &directory, const QStringList &folders, const QStringList &files);
    void opened(const QString &id, qint64 size);
    void block(const QString &id, const QByteArray &bytes);
    void finished(const QString &id, const QString &error);

private:
    QThread thread;
    SftpWorker *worker;
};
