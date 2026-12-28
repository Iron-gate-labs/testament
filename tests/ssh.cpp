#include "sshclient.h"
#include "terminal.h"
#include "transferqueue.h"
#include <libssh/sftp.h>
#include <sys/stat.h>
#include <libssh/server.h>
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QThread>
#include <QFileInfo>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <csignal>
#include <iostream>

class Peer {
public:
    Peer(int requested = 0, bool fileService = false) {
        const int fd = socket(AF_INET,SOCK_STREAM,0);
        if (fd < 0) return;
        int reuse = 1;
        setsockopt(fd,SOL_SOCKET,SO_REUSEADDR,&reuse,sizeof(reuse));
        sockaddr_in address{};
        address.sin_family=AF_INET;
        address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
        address.sin_port=htons(requested);
        socklen_t size=sizeof(address);
        if (bind(fd,reinterpret_cast<sockaddr *>(&address),size)==0 &&
            listen(fd,1)==0 && getsockname(fd,reinterpret_cast<sockaddr *>(&address),&size)==0) {
            port=ntohs(address.sin_port);
            child=fork();
            if (child==0) simulate(fd,fileService);
        }
        close(fd);
    }
    ~Peer() {
        if (child>0) { kill(child,SIGTERM); waitpid(child,nullptr,0); }
    }
    int port=0;
private:
    pid_t child=-1;
    static void serveFiles(ssh_session session,ssh_channel channel) {
        auto sftp=sftp_server_new(session,channel);
        if (!sftp || sftp_server_init(sftp)!=SSH_OK) _exit(2);
        sftp_attributes_struct file{}, folder{};
        file.flags=SSH_FILEXFER_ATTR_SIZE|SSH_FILEXFER_ATTR_PERMISSIONS;
        file.permissions=S_IFREG|0600;
        file.size=128*1024;
        folder.flags=SSH_FILEXFER_ATTR_PERMISSIONS;
        folder.permissions=S_IFDIR|0700;
        bool listed=false, shortRead=false;
        int handleValue=0;
        while (auto msg=sftp_get_client_message(sftp)) {
            switch (msg->type) {
            case SSH_FXP_OPENDIR:
            case SSH_FXP_OPEN: {
                if (msg->type==SSH_FXP_OPEN) {
                    if (msg->flags!=SSH_FXF_READ) _exit(3);
                    shortRead=QByteArray(msg->filename)=="/short.txt";
                }
                auto handle=sftp_handle_alloc(sftp,&handleValue);
                sftp_reply_handle(msg,handle);
                ssh_string_free(handle);
                break;
            }
            case SSH_FXP_READDIR:
                if (listed) sftp_reply_status(msg,SSH_FX_EOF,"EOF");
                else {
                    sftp_reply_names_add(msg,"read me.txt","",&file);
                    sftp_reply_names_add(msg,"folder","",&folder);
                    sftp_reply_names_add(msg,"../unsafe.txt","",&file);
                    sftp_reply_names(msg);
                    listed=true;
                }
                break;
            case SSH_FXP_LSTAT:
            case SSH_FXP_FSTAT:
                sftp_reply_attr(msg,&file);
                break;
            case SSH_FXP_READ: {
                const quint64 available=shortRead ? file.size/2 : file.size;
                if (msg->offset>=available) sftp_reply_status(msg,SSH_FX_EOF,"EOF");
                else {
                    QByteArray bytes(int(qMin<quint64>(msg->len,available-msg->offset)),'x');
                    sftp_reply_data(msg,bytes.constData(),bytes.size());
                }
                break;
            }
            case SSH_FXP_CLOSE:
                sftp_handle_remove(sftp,&handleValue);
                sftp_reply_status(msg,SSH_FX_OK,"");
                break;
            default: sftp_reply_status(msg,SSH_FX_OP_UNSUPPORTED,"Unsupported"); break;
            }
            sftp_client_message_free(msg);
        }
        sftp_server_free(sftp);
    }
    static void simulate(int listener,bool fileService) {
        alarm(12);
        ssh_bind server=ssh_bind_new();
        ssh_key key=nullptr;
        if (ssh_pki_generate(SSH_KEYTYPE_ED25519,0,&key)!=SSH_OK ||
            ssh_bind_options_set(server,SSH_BIND_OPTIONS_IMPORT_KEY,key)!=SSH_OK) _exit(1);
        ssh_session session=ssh_new();
        const int incoming=accept(listener,nullptr,nullptr);
        close(listener);
        if (incoming<0 || ssh_bind_accept_fd(server,session,incoming)!=SSH_OK ||
            ssh_handle_key_exchange(session)!=SSH_OK) _exit(1);
        ssh_channel channel=nullptr;
        while (auto message=ssh_message_get(session)) {
            const auto type=ssh_message_type(message), sub=ssh_message_subtype(message);
            if (type==SSH_REQUEST_AUTH) {
                if (sub==SSH_AUTH_METHOD_PASSWORD &&
                    QByteArray(ssh_message_auth_password(message))=="fixture-password")
                    ssh_message_auth_reply_success(message,0);
                else {
                    ssh_message_auth_set_methods(message,SSH_AUTH_METHOD_PASSWORD);
                    ssh_message_reply_default(message);
                }
            } else if (type==SSH_REQUEST_CHANNEL_OPEN && sub==SSH_CHANNEL_SESSION) {
                channel=ssh_message_channel_request_open_reply_accept(message);
            } else if (fileService && type==SSH_REQUEST_CHANNEL && sub==SSH_CHANNEL_REQUEST_SUBSYSTEM &&
                       QByteArray(ssh_message_channel_request_subsystem(message))=="sftp") {
                ssh_message_channel_request_reply_success(message);
                ssh_message_free(message);
                serveFiles(session,channel);
                break;
            } else if (type==SSH_REQUEST_CHANNEL && sub==SSH_CHANNEL_REQUEST_PTY) {
                ssh_message_channel_request_reply_success(message);
            } else if (type==SSH_REQUEST_CHANNEL && sub==SSH_CHANNEL_REQUEST_SHELL) {
                ssh_message_channel_request_reply_success(message);
                ssh_channel_write(channel,"café",5);
            } else if (type==SSH_REQUEST_CHANNEL && sub==SSH_CHANNEL_REQUEST_WINDOW_CHANGE) {
                if (ssh_message_channel_request_pty_width(message)==100) ssh_channel_write(channel," resize-ok",10);
                ssh_message_channel_request_reply_success(message);
                char bytes[64];
                const auto amount=ssh_channel_read(channel,bytes,sizeof(bytes),0);
                if (amount>0) ssh_channel_write(channel,bytes,amount);
            } else ssh_message_reply_default(message);
            ssh_message_free(message);
        }
        _exit(0);
    }
};

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    QTemporaryDir tmp;
    if (!tmp.isValid()) return 1;
    const auto known=tmp.filePath("known_hosts");
    SshClient ssh;
    bool online=false, accept=false, first=false;
    QByteArray password;
    QString status;
    Terminal terminal;
    QObject::connect(&ssh,&SshClient::status,&app,[&](const QString &message,bool ready){status=message;online=ready;});
    QObject::connect(&ssh,&SshClient::fingerprint,&app,[&](const QString &value){
        first=value.startsWith("SHA256:");
        ssh.trust(accept);
    });
    QObject::connect(&ssh,&SshClient::passwordRequired,&app,[&]{ssh.authenticate(password);});
    QObject::connect(&ssh,&SshClient::data,&app,[&](const QByteArray &bytes){terminal.feedUtf8(bytes);});
    const auto until=[&](auto check) {
        QElapsedTimer time;
        time.start();
        while (!check() && time.elapsed()<3500) { app.processEvents(); QThread::msleep(2); }
        return check();
    };
    int failures=0;
    const auto check=[&](bool passed,const char *name) {
        std::cout<<(passed?"PASS ":"FAIL ")<<name<<'\n';
        failures+=!passed;
    };
    check(!ssh.busy() && !ssh.start("-bad",22,"fixture",known),"idle and invalid endpoint");
    {
        Peer server;
        check(server.port && ssh.start("127.0.0.1",server.port,"fixture",known) &&
            until([&]{return status.contains("declined");}) && first && !QFileInfo::exists(known),
            "unknown host explicitly declined");
    }
    int port=0;
    {
        Peer server;
        port=server.port;
        password="fixture-password";
        accept=true;
        check(port && ssh.start("127.0.0.1",port,"fixture",known) &&
            until([&]{return online && terminal.visibleText().contains("café");}) && QFileInfo::exists(known),
            "accepted fingerprint, password and UTF-8 interactive PTY");
        if (online) {
            ssh.resize(100,40);
            ssh.send(" typed");
            check(until([&]{return terminal.visibleText().contains("resize-ok typed");}),"PTY resize and keyboard echo");
        }
        ssh.stop();
        check(!ssh.busy()&&!online,"explicit disconnect");
    }
    {
        Peer server(port);
        first=false;
        check(server.port && ssh.start("127.0.0.1",server.port,"fixture",known) &&
            until([&]{return status.contains("changed");}) && !first,"changed fingerprint rejected");
    }
    {
        Peer server;
        password="invalid-fixture-secret";
        check(server.port && ssh.start("127.0.0.1",server.port,"fixture",known) &&
            until([&]{return status.contains("authentication failed");}) &&
            !status.contains(QString::fromLatin1(password)),"authentication failure is redacted");
    }
    int sftpPort=0;
    const auto sftpKnown=tmp.filePath("sftp-known");
    {
        Peer server(0,true);
        sftpPort=server.port;
        TransferQueue queue(tmp.filePath("staging"));
        auto &client=queue.sftpClient();
        bool verified=false, ready=false, listed=false;
        QStringList files, folders;
        QObject::connect(&client,&SftpClient::fingerprint,&queue,[&](const QString &fingerprint) {
            verified=fingerprint.startsWith("SHA256:");
            client.trust(verified);
        });
        QObject::connect(&client,&SftpClient::passwordRequired,&queue,[&] { client.authenticate("fixture-password"); });
        QObject::connect(&client,&SftpClient::status,&queue,[&](const QString &,bool onlineNow) { ready=onlineNow; });
        QObject::connect(&client,&SftpClient::directoryListed,&queue,[&](const QString &,const QStringList &dirs,const QStringList &names) {
            listed=true;
            files=names;
            folders=dirs;
        });
        queue.connectSftp("127.0.0.1",sftpPort,"fixture",sftpKnown);
        check(until([&]{return ready;}) && verified && QFileInfo::exists(sftpKnown),"verified SFTP connection");
        client.list("/");
        check(until([&]{return listed;}) && files==QStringList{"read me.txt"} && folders==QStringList{"folder"} &&
              queue.addSftp("/../unsafe/name/").isEmpty(),"SFTP directory and unsafe names");
        const auto abortId=queue.addSftp("/read me.txt");
        bool cancelFirst=true;
        QObject::connect(&client,&SftpClient::opened,&queue,[&](const QString &,qint64) {
            if (!cancelFirst) return;
            cancelFirst=false;
            queue.cancel(abortId);
        });
        check(!abortId.isEmpty() && queue.start(abortId) &&
              until([&]{return queue.jobs().first().state=="Cancelled";}) &&
              !QFileInfo::exists(queue.destination(abortId)),"SFTP cancellation leaves no completed file");
        const auto id=abortId;
        check(queue.start(id) && until([&]{return queue.jobs().last().state=="Completed";}) &&
              QFileInfo(queue.verifiedPath(id)).size()==128*1024,"SFTP queue stages and verifies file");
        const auto shortId=queue.addSftp("/short.txt");
        check(!shortId.isEmpty() && queue.start(shortId) &&
              until([&]{return queue.jobs().last().state=="Failed";}) &&
              !QFileInfo::exists(queue.destination(shortId)),"SFTP rejects premature EOF without a completed file");
        const auto another=queue.addSftp("/read me.txt");
        check(!another.isEmpty() && queue.start(another) &&
              until([&]{return queue.jobs().last().state=="Completed";}) &&
              queue.destination(another)!=queue.destination(id) &&
              !queue.verifiedPath(id).isEmpty(),"SFTP duplicate names get independent staging destinations");
        client.stop();
        check(until([&]{return !ready;}) && !queue.start(shortId),"explicit SFTP disconnect clears remote sources");
    }
    {
        Peer server(sftpPort,true);
        TransferQueue queue(tmp.filePath("staging"));
        auto &client=queue.sftpClient();
        bool prompted=false, changed=false;
        QObject::connect(&client,&SftpClient::passwordRequired,&queue,[&] { prompted=true; });
        QObject::connect(&client,&SftpClient::status,&queue,[&](const QString &value,bool) { changed=value.contains("changed"); });
        queue.connectSftp("127.0.0.1",server.port,"fixture",sftpKnown);
        check(until([&]{return changed;}) && !prompted,"SFTP changed host rejected before authentication");
    }
    return failures?1:0;
}
