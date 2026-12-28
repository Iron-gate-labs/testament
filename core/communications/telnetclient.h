#pragma once
#include <QObject>
#include <QTcpSocket>

struct TelnetChunk {QByteArray display, reply;};

class TelnetDecoder {
public:
    TelnetChunk ingest(const QByteArray &data);
    QByteArray resize(int columns,int rows);
    QByteArray requestBinary(bool enabled);
    bool binaryReady() const { return binaryIn && binaryOut; }
    static QByteArray escape(QByteArray bytes);
private:
    enum State { Text, Command, Option, Sub, SubCommand } state=Text;
    unsigned char command=0;
    QByteArray sub;
    bool overflow=false, windowSize=false, terminalType=false, remoteEcho=false, suppressGoAhead=false, afterCr=false;
    bool binaryRequested=false, binaryIn=false, binaryOut=false;
    int columns=80,rows=25;
};

class TelnetClient : public QObject {
    Q_OBJECT
public:
    explicit TelnetClient(QObject *parent=nullptr);
    bool start(const QString &host,int port);
    bool active() const { return socket.state()!=QAbstractSocket::UnconnectedState; }
    void stop();
    bool requestBinary(bool enabled);
    bool binaryReady() const { return decoder.binaryReady(); }
    bool send(const QByteArray &bytes);
    void resize(int columns,int rows);
signals:
    void data(const QByteArray &bytes);
    void binaryChanged(bool enabled);
    void status(const QString &text,bool online);
private:
    QTcpSocket socket;
    TelnetDecoder decoder;
    int columns=80,rows=25;
    bool queue(const QByteArray &bytes);
};
