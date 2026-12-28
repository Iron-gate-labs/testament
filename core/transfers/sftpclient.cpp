#include "sftpclient.h"
#include "sshclient.h"

#include <QChar>
#include <fcntl.h>
#include <libssh/sftp.h>

namespace {
constexpr quint64 maxSize = 512ULL * 1024 * 1024;
}

bool SftpClient::safePath(const QString &path) {
    if (!path.startsWith('/') || path.toUtf8().size() > 4096) return false;
    if (path == "/") return true;
    for (const auto &leaf : path.mid(1).split('/'))
        if (!SftpClient::safeLeaf(leaf)) return false;
    return true;
}

bool SftpClient::safeLeaf(const QString &name) {
    if (name.isEmpty() || name == "." || name == ".." || name.toUtf8().size() > 255) return false;
    for (const auto ch : name)
        if (ch == '/' || ch == '\\' || ch.category() == QChar::Other_Control ||
            ch.category() == QChar::Other_Format || ch == QChar::ReplacementCharacter) return false;
    return true;
}

class SftpWorker : public QObject {
public:
    explicit SftpWorker(SftpClient *client) : owner(client) {}

    void setup() {
        ssh = new SshClient(this);
        connect(ssh, &SshClient::status, this, [this](const QString &message,bool online) {
            emit owner->status(message,online);
            if (!ssh->busy()) emit owner->disconnected();
        });
        connect(ssh, &SshClient::fingerprint, owner, &SftpClient::fingerprint);
        connect(ssh, &SshClient::passwordRequired, owner, &SftpClient::passwordRequired);
        connect(ssh, &SshClient::authenticatedSession, this, [this](ssh_session verified) {
            session = verified;
            const long seconds = 5;
            ssh_options_set(session, SSH_OPTIONS_TIMEOUT, &seconds);
            ssh_set_blocking(session, 1);
            sftp = sftp_new(session);
            if (!sftp || sftp_init(sftp) != SSH_OK) {
                reset();
                emit owner->status("SFTP subsystem refused or timed out.", false);
                emit owner->disconnected();
                return;
            }
            emit owner->status("SFTP connected. SSH host key verified.", true);
        });
    }

    void start(const QString &host, int port, const QString &user, const QString &knownHosts) {
        if (session || ssh->busy()) return;
        if (!ssh->start(host, port, user, knownHosts, true)) {
            emit owner->status("SFTP could not start. Check the server and username.", false);
            emit owner->disconnected();
        }
    }

    void list(const QString &path) {
        if (!sftp || !SftpClient::safePath(path) || file) return;
        auto directory = sftp_opendir(sftp, path.toUtf8().constData());
        if (!directory) {
            emit owner->status("Could not open the SFTP directory.", true);
            return;
        }
        QStringList folders, files;
        bool truncated = true;
        QElapsedTimer limit;
        limit.start();
        for (int i = 0; i < 1000 && limit.elapsed() < 5000 && !QThread::currentThread()->isInterruptionRequested(); ++i) {
            auto item = sftp_readdir(sftp, directory);
            if (!item) { truncated = !sftp_dir_eof(directory); break; }
            const auto name = QString::fromUtf8(item->name);
            if (SftpClient::safeLeaf(name)) {
                if (item->type == SSH_FILEXFER_TYPE_DIRECTORY) folders.append(name);
                if (item->type == SSH_FILEXFER_TYPE_REGULAR) files.append(name);
            }
            sftp_attributes_free(item);
        }
        sftp_closedir(directory);
        folders.sort(Qt::CaseInsensitive);
        files.sort(Qt::CaseInsensitive);
        emit owner->directoryListed(path, folders, files);
        if (truncated) emit owner->status("Directory listing incomplete or limited to 1,000 entries.", true);
    }

    void open(const QString &id, const QString &path) {
        if (!sftp || file || !SftpClient::safePath(path) || path == "/") {
            emit owner->finished(id, "SFTP session or file is unavailable.");
            return;
        }
        const auto encoded = path.toUtf8();
        auto entry = sftp_lstat(sftp, encoded.constData());
        const bool regular = entry && entry->type == SSH_FILEXFER_TYPE_REGULAR;
        if (entry) sftp_attributes_free(entry);
        if (regular) file = sftp_open(sftp, encoded.constData(), O_RDONLY, 0);
        transfer = id;
        auto info = file ? sftp_fstat(file) : nullptr;
        const bool valid = info && info->type == SSH_FILEXFER_TYPE_REGULAR &&
                           (info->flags & SSH_FILEXFER_ATTR_SIZE) && info->size <= maxSize;
        const auto size = info ? info->size : 0;
        if (info) sftp_attributes_free(info);
        if (!valid) {
            close(id);
            emit owner->finished(id, "SFTP file is inaccessible, unsupported or too large.");
        } else emit owner->opened(id, qint64(size));
    }

    void read(const QString &id) {
        if (!file || id != transfer) return;
        QByteArray bytes(64 * 1024, Qt::Uninitialized);
        const auto count = sftp_read(file, bytes.data(), bytes.size());
        if (count > 0) {
            bytes.resize(count);
            emit owner->block(id, bytes);
        } else {
            close(id);
            emit owner->finished(id, count < 0 ? "SFTP read failed or timed out." : QString{});
        }
    }

    void close(const QString &id) {
        if (id != transfer) return;
        if (file) sftp_close(file);
        file = nullptr;
        transfer.clear();
    }

    void reset() {
        close(transfer);
        if (sftp) sftp_free(sftp);
        sftp = nullptr;
        if (session) { ssh_disconnect(session); ssh_free(session); }
        session = nullptr;
    }

    void stop() {
        const auto interrupted = transfer;
        reset();
        if (ssh->busy()) ssh->stop();
        else {
            emit owner->status("SFTP disconnected.", false);
            emit owner->disconnected();
        }
        if (!interrupted.isEmpty()) emit owner->finished(interrupted, "SFTP disconnected.");
    }

    SshClient *ssh = nullptr;

private:
    SftpClient *owner;
    ssh_session session = nullptr;
    sftp_session sftp = nullptr;
    sftp_file file = nullptr;
    QString transfer;
};

SftpClient::SftpClient(QObject *parent) : QObject(parent), worker(new SftpWorker(this)) {
    worker->moveToThread(&thread);
    connect(&thread, &QThread::started, worker, [w=worker] { w->setup(); });
    connect(&thread, &QThread::finished, worker, [w=worker] { w->reset(); w->deleteLater(); });
    thread.start();
}

SftpClient::~SftpClient() {
    thread.requestInterruption();
    thread.quit();
    thread.wait();
}

void SftpClient::start(QString host, int port, QString user, QString knownHosts) {
    QMetaObject::invokeMethod(worker, [w=worker, host, port, user, knownHosts] { w->start(host, port, user, knownHosts); });
}
void SftpClient::trust(bool accept) {
    QMetaObject::invokeMethod(worker, [w=worker, accept] { w->ssh->trust(accept); });
}
void SftpClient::authenticate(QByteArray password) {
    QMetaObject::invokeMethod(worker, [w=worker, password=std::move(password)]() mutable { w->ssh->authenticate(std::move(password)); });
}
void SftpClient::list(QString directory) {
    QMetaObject::invokeMethod(worker, [w=worker, directory] { w->list(directory); });
}
void SftpClient::open(QString id, QString path) {
    QMetaObject::invokeMethod(worker, [w=worker, id, path] { w->open(id,path); });
}
void SftpClient::read(QString id) {
    QMetaObject::invokeMethod(worker, [w=worker, id] { w->read(id); });
}
void SftpClient::close(QString id) {
    QMetaObject::invokeMethod(worker, [w=worker, id] { w->close(id); });
}
void SftpClient::stop() {
    QMetaObject::invokeMethod(worker, [w=worker] { w->stop(); });
}
