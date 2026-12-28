#pragma once

#include <QSslSocket>
#include <QSslKey>
#include <QTcpServer>
#include <QUrl>
#include <functional>

class FtpFixtureServer : public QTcpServer {
public:
    QSslCertificate certificate;
    QSslKey key;
    std::function<void(QSslSocket *)> onReady;

    void incomingConnection(qintptr fd) override {
        auto *peer=new QSslSocket(this);
        if (!peer->setSocketDescriptor(fd)) { delete peer; return; }
        if (certificate.isNull()) { onReady(peer); return; }
        peer->setLocalCertificate(certificate);
        peer->setPrivateKey(key);
        connect(peer,&QSslSocket::encrypted,this,[this,peer] { onReady(peer); });
        peer->startServerEncryption();
    }
};

class FtpFixture : public QObject {
public:
    FtpFixtureServer control,data;
    QByteArray commands;
    bool hold=false, encryptedData=false;
    QSslSocket *dataPeer=nullptr;
    QSslSocket *retrieval=nullptr;

    bool listen(const QSslCertificate &certificate=QSslCertificate{},const QSslKey &key=QSslKey{}) {
        control.certificate=data.certificate=certificate;
        control.key=data.key=key;
        data.onReady=[this](QSslSocket *peer) {
            dataPeer=peer;
            sendData();
        };
        control.onReady=[this](QSslSocket *peer) {
            peer->write("220 Testament loopback fixture\r\n");
            connect(peer,&QIODevice::readyRead,this,[this,peer] {
                while (peer->canReadLine()) {
                    const auto line=peer->readLine();
                    commands+=line;
                    const auto verb=line.split(' ').first().trimmed();
                    if (verb=="USER") peer->write("331 Password required\r\n");
                    else if (verb=="PASS") peer->write("230 Logged in\r\n");
                    else if (verb=="PWD") peer->write("257 \"/\"\r\n");
                    else if (verb=="PBSZ") peer->write("200 PBSZ accepted\r\n");
                    else if (verb=="PROT" && line.startsWith("PROT P")) peer->write("200 Private data\r\n");
                    else if (verb=="TYPE") peer->write("200 Binary type\r\n");
                    else if (verb=="SIZE") peer->write(hold?"213 12\r\n":"213 7\r\n");
                    else if (verb=="EPSV") {
                        if (data.isListening() || data.listen(QHostAddress::LocalHost)) {
                            dataPeer=nullptr;
                            retrieval=nullptr;
                            peer->write("229 Entering Extended Passive Mode (|||"+QByteArray::number(data.serverPort())+"|)\r\n");
                        } else peer->write("425 No data port\r\n");
                    } else if (verb=="RETR" && (control.certificate.isNull() || commands.contains("PROT P\r\n"))) {
                        peer->write("150 Sending file\r\n");
                        retrieval=peer;
                        sendData();
                    } else if (verb=="QUIT") peer->write("221 Goodbye\r\n");
                    else peer->write("502 Unsupported fixture command\r\n");
                }
            });
        };
        return control.listen(QHostAddress::LocalHost);
    }

    QUrl url(const QString &scheme) const {
        return QUrl(QString("%1://127.0.0.1:%2/file.txt").arg(scheme).arg(control.serverPort()));
    }

private:
    void sendData() {
        if (!dataPeer || !retrieval) return;
        encryptedData=dataPeer->isEncrypted();
        dataPeer->write("payload");
        if (!hold) {
            dataPeer->disconnectFromHost();
            retrieval->write("226 Transfer complete\r\n");
        }
        dataPeer=nullptr;
        retrieval=nullptr;
    }
};
