#include "sshclient.h"
#include "ircclient.h"

#include <QFile>
#include <QRegularExpression>

SshClient::SshClient(QObject *parent) : QObject(parent) {
    poll.setInterval(15);
    connect(&poll, &QTimer::timeout, this, &SshClient::advance);
}
SshClient::~SshClient() { close(); }

bool SshClient::start(const QString &host, int port, const QString &user, const QString &knownHosts, bool subsystem) {
    static const QRegularExpression login("^[A-Za-z0-9_][A-Za-z0-9_.@-]{0,63}$");
    if (busy() || !networkHostValid(host) || !login.match(user).hasMatch() ||
        port < 1 || port > 65535 || knownHosts.isEmpty()) return false;
    subsystemMode = subsystem;
    session = ssh_new();
    if (!session) return false;
    const auto hostBytes = host.toUtf8(), userBytes = user.toUtf8(), path = QFile::encodeName(knownHosts);
    const auto noConfig = false;
    const unsigned int netPort = port;
    if (ssh_options_set(session, SSH_OPTIONS_PROCESS_CONFIG, &noConfig) ||
        ssh_options_set(session, SSH_OPTIONS_HOST, hostBytes.constData()) ||
        ssh_options_set(session, SSH_OPTIONS_PORT, &netPort) ||
        ssh_options_set(session, SSH_OPTIONS_USER, userBytes.constData()) ||
        ssh_options_set(session, SSH_OPTIONS_KNOWNHOSTS, path.constData()) ||
        ssh_options_set(session, SSH_OPTIONS_GLOBAL_KNOWNHOSTS, path.constData())) {
        close();
        return false;
    }
    ssh_set_blocking(session, 0);
    state = State::Connect;
    remoteColumns = remoteRows = 0;
    deadline.start();
    poll.start();
    emit status("Connecting to SSH…", false);
    return true;
}

void SshClient::close() {
    poll.stop();
    secret.fill('\0');
    secret.clear();
    outgoing.clear();
    if (channel) { ssh_channel_free(channel); channel = nullptr; }
    if (session) { ssh_disconnect(session); ssh_free(session); session = nullptr; }
}

void SshClient::fail(const QString &message) { close(); emit status(message, false); }
void SshClient::stop() { fail("SSH disconnected."); }

void SshClient::requestPassword() {
    state = State::Password;
    emit status("SSH host key verified.", false);
    emit passwordRequired();
}

void SshClient::trust(bool accept) {
    if (!busy() || state != State::Trust) return;
    if (!accept) { fail("SSH host key was declined."); return; }
    if (ssh_session_update_known_hosts(session) != SSH_OK) { fail("Could not save the SSH host key."); return; }
    requestPassword();
}

void SshClient::authenticate(QByteArray password) {
    if (busy() && state == State::Password) {
        if (password.isEmpty() || password.size() > 1024 || password.contains('\0'))
            fail("SSH authentication cancelled or invalid.");
        else {
            secret.swap(password);
            state = State::Auth;
            deadline.restart();
        }
    }
    password.fill('\0');
}

bool SshClient::send(const QByteArray &bytes) {
    if (!busy() || state != State::Online || bytes.size() > 65536 - outgoing.size()) return false;
    outgoing += bytes;
    return true;
}

void SshClient::resize(int width, int height) {
    columns = qBound(40,width,160);
    rows = qBound(10,height,60);
}

void SshClient::advance() {
    if (!busy() || state == State::Trust || state == State::Password) return;
    if (state != State::Online && deadline.elapsed() > 15000) {
        fail("SSH setup timed out.");
        return;
    }
    int result;
    switch (state) {
    case State::Connect:
        result = ssh_connect(session);
        if (result == SSH_AGAIN) return;
        if (result != SSH_OK) { fail("SSH handshake failed."); return; }
        switch (ssh_session_is_known_server(session)) {
        case SSH_KNOWN_HOSTS_OK: requestPassword(); return;
        case SSH_KNOWN_HOSTS_UNKNOWN:
        case SSH_KNOWN_HOSTS_NOT_FOUND: {
            ssh_key key = nullptr;
            unsigned char *hash = nullptr;
            size_t length = 0;
            if (ssh_get_server_publickey(session,&key) != SSH_OK) { fail("SSH host key unavailable."); return; }
            result = ssh_get_publickey_hash(key,SSH_PUBLICKEY_HASH_SHA256,&hash,&length);
            ssh_key_free(key);
            if (result != SSH_OK) { fail("SSH host fingerprint unavailable."); return; }
            char *display = ssh_get_fingerprint_hash(SSH_PUBLICKEY_HASH_SHA256,hash,length);
            ssh_clean_pubkey_hash(&hash);
            if (!display) { fail("SSH host fingerprint unavailable."); return; }
            const auto fingerprintText = QString::fromLatin1(display);
            ssh_string_free_char(display);
            state = State::Trust;
            emit fingerprint(fingerprintText);
            return;
        }
        default: fail("SSH host key changed or could not be verified."); return;
        }
    case State::Auth:
        result = ssh_userauth_password(session,nullptr,secret.constData());
        if (result == SSH_AUTH_AGAIN) return;
        secret.fill('\0'); secret.clear();
        if (result != SSH_AUTH_SUCCESS) { fail("SSH password authentication failed."); return; }
        if (subsystemMode) {
            poll.stop();
            auto authenticated = session;
            session = nullptr;
            emit authenticatedSession(authenticated);
            return;
        }
        channel = ssh_channel_new(session);
        if (!channel) { fail("Could not allocate the SSH session."); return; }
        state = State::Channel;
        return;
    case State::Channel:
        result = ssh_channel_open_session(channel);
        if (result == SSH_AGAIN) return;
        if (result != SSH_OK) { fail("SSH session channel refused."); return; }
        remoteColumns = columns; remoteRows = rows;
        state = State::Pty;
        return;
    case State::Pty:
        result = ssh_channel_request_pty_size(channel,"xterm",remoteColumns,remoteRows);
        if (result == SSH_AGAIN) return;
        if (result != SSH_OK) { fail("SSH terminal allocation refused."); return; }
        state = State::Shell;
        return;
    case State::Shell:
        result = ssh_channel_request_shell(channel);
        if (result == SSH_AGAIN) return;
        if (result != SSH_OK) { fail("SSH interactive session refused."); return; }
        state = State::Online;
        emit status("Connected • SSH host key verified",true);
        return;
    case State::Online: {
        if (!outgoing.isEmpty()) {
            result = ssh_channel_write(channel,outgoing.constData(),outgoing.size());
            if (result > 0) outgoing.remove(0,result);
            else if (result != SSH_AGAIN) { fail("SSH terminal write failed."); return; }
        }
        if (columns != remoteColumns || rows != remoteRows) {
            result = ssh_channel_change_pty_size(channel,columns,rows);
            if (result == SSH_OK) { remoteColumns = columns; remoteRows = rows; }
            else if (result != SSH_AGAIN) { fail("SSH terminal resize failed."); return; }
        }
        char buffer[8192];
        for (int stream = 0; stream < 2; ++stream) {
            result = ssh_channel_read_nonblocking(channel,buffer,sizeof(buffer),stream);
            if (result > 0) emit data(QByteArray(buffer,result));
            else if (result == SSH_ERROR && !ssh_channel_is_eof(channel)) { fail("SSH terminal read failed."); return; }
        }
        if (ssh_channel_is_eof(channel) || !ssh_is_connected(session)) stop();
        return;
    }
    default: return;
    }
}
