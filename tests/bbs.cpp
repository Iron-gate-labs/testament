#include "modemtransfer.h"
#include <QFile>
#include <QDir>
#include <QTemporaryDir>
#include <QStandardPaths>
#include "telnetclient.h"
#include "terminal.h"
#include "networkdirectory.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QNetworkProxy>
#include <QTcpServer>
#include <QTextStream>
#include <QThread>

template<class Condition> bool until(Condition condition) {
    QElapsedTimer timer;timer.start();
    do {
        QCoreApplication::processEvents();
        if(condition())return true;
        QThread::msleep(1);
    }while(timer.elapsed()<3000);
    return false;
}

int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    QTextStream out(stdout);
    int failures=0;
    auto check=[&](bool ok,const char *name){out<<(ok?"PASS ":"FAIL ")<<name<<Qt::endl;failures+=!ok;};
    Terminal terminal;
    check(terminal.columns()==80&&terminal.rows()==25,"80×25 default");
    check(Terminal::decode(0xda)==u'┌'&&Terminal::decode(0xb3)==u'│'&&Terminal::encode("┌│").toHex()=="dab3",
          "CP437 line drawing round trip");
    terminal.feed("Hello\x1b[");
    terminal.feed("2;3H\x1b[31;1mX");
    check(terminal.line(1).at(2).ch==u'X'&&terminal.line(1).at(2).fg==1&&terminal.line(1).at(2).bold,
          "fragmented ANSI cursor and color attributes");
    terminal.feed("\x1b[2K");
    check(terminal.line(1).at(2).ch==u' ',"ANSI line clearing");
    terminal.feed("\x1b[2J\x1b[H");
    check(terminal.visibleText().trimmed().isEmpty()&&terminal.cursorY()==0&&terminal.cursorX()==0,"erase and home");
    terminal.feed("\x1b]52;c;clipboard-attack\x1b\\OK");
    terminal.feed("\x1bPnot-for-display\x1b\\!");
    terminal.feed("\x1b["+QByteArray(500,'1')+"m");
    check(terminal.visibleText().trimmed()=="OK!","ignored unsafe terminal strings and oversized CSI");
    terminal.resize(90,30);
    for(int i=0;i<900;++i)terminal.feed("\r\nline");
    check(terminal.columns()==90&&terminal.rows()==30&&terminal.scrollback()==600&&terminal.cursorY()==29,
          "logical resizing and bounded scrollback");

    TelnetDecoder decoder;
    check(decoder.ingest(QByteArray::fromHex("ff")).display.isEmpty(),"fragmented IAC waits for command");
    check(decoder.ingest(QByteArray::fromHex("fd1f")).reply.toHex()=="fffb1ffffa1f00500019fff0","NAWS negotiation");
    check(decoder.resize(100,40).toHex()=="fffa1f00640028fff0","NAWS resizing");
    check(decoder.ingest(QByteArray::fromHex("fd")).display==QByteArray::fromHex("fd"),"ordinary bytes are not commands");
    check(decoder.ingest(QByteArray::fromHex("fffd18fffa1801fff0")).reply.toHex()=="fffb18fffa1800414e5349fff0","terminal type");
    check(decoder.ingest(QByteArray::fromHex("fffb01fffb2a4142ffff")).reply.toHex()=="fffd01fffe2a",
          "echo accepted and unsupported option rejected");
    check(decoder.ingest(QByteArray::fromHex("ff")).display.isEmpty()&&
          decoder.ingest(QByteArray::fromHex("ff")).display.toHex()=="ff","escaped IAC data");
    auto directory=readNetworkDirectory(writeNetworkDirectory({{"Fixture","127.0.0.1","","","","local",23,false}}));
    check(directory.size()==1&&!directory[0].tls,"isolated directory round trip");

    QTcpServer server;server.setProxy(QNetworkProxy::NoProxy);
    check(server.listen(QHostAddress::LocalHost,0),"Telnet loopback listener");
    TelnetClient socket;
    bool online=false;QByteArray displayed,received;
    QObject::connect(&socket,&TelnetClient::status,&app,[&](const QString &,bool value){online=value;});
    QObject::connect(&socket,&TelnetClient::data,&app,[&](const QByteArray &chunk){displayed+=chunk;});
    check(!server.hasPendingConnections()&&!online,"no automatic BBS connection");
    check(socket.start("127.0.0.1",server.serverPort())&&until([&]{return online&&server.hasPendingConnections();}),
          "explicit Telnet connection");
    if(auto *peer=server.nextPendingConnection()){
        peer->write(QByteArray::fromHex("fffb"));peer->flush();
        QCoreApplication::processEvents();
        peer->write(QByteArray::fromHex("01da"));peer->flush();
        check(until([&]{received+=peer->readAll();return received.toHex().contains("fffd01")&&displayed.toHex()=="da";}),
              "loopback fragmented negotiation separated from CP437");
        check(socket.send(QByteArray::fromHex("61ff"))&&
              until([&]{received+=peer->readAll();return received.toHex().contains("61ffff");}),
              "user bytes escaped on wire");
        received.clear(); displayed.clear();
        check(socket.requestBinary(true) &&
              until([&]{received += peer->readAll(); return received.toHex().contains("fffb00fffd00");}),
              "explicit bidirectional Telnet BINARY request");
        TelnetDecoder remote;
        remote.requestBinary(true);
        remote.ingest(QByteArray::fromHex("fffb00fffd00"));
        peer->write(QByteArray::fromHex("fffd00fffb00")); peer->flush();
        check(until([&]{return socket.binaryReady();}), "Telnet BINARY acknowledgements");
        if (!QStandardPaths::findExecutable("lrzsz-sz").isEmpty()) {
          for (const auto &protocol : {QString("XMODEM"), QString("YMODEM"), QString("ZMODEM")}) {
            QTemporaryDir fixture;
            check(fixture.isValid() && QDir(fixture.path()).mkdir("receive"), "modem loopback staging");
            const auto source = fixture.filePath("sample.bin");
            const auto payload = QByteArray::fromHex("0d00ff008010").repeated(1024);
            QFile input(source);
            check(input.open(QIODevice::WriteOnly) && input.write(payload) == payload.size(), "binary payload with CR-NUL and IAC");
            input.close();
            ModemTransfer sending, receiving;
            auto wire = QObject::connect(peer,&QTcpSocket::readyRead,&receiving,[&] {
                receiving.receive(remote.ingest(peer->readAll()).display);
            });
            auto stream = QObject::connect(&socket,&TelnetClient::data,&sending,&ModemTransfer::receive);
            QObject::connect(&sending,&ModemTransfer::transmit,&socket,[&](const QByteArray &data) { socket.send(data); });
            QObject::connect(&receiving,&ModemTransfer::transmit,peer,[&](const QByteArray &data) {
                peer->write(TelnetDecoder::escape(data)); peer->flush();
            });
            bool sent=false, got=false;
            QObject::connect(&sending,&ModemTransfer::finished,[&](bool good, const QString &) { sent=good; });
            QObject::connect(&receiving,&ModemTransfer::finished,[&](bool good, const QString &) { got=good; });
            const auto destination = protocol == "XMODEM" ? fixture.filePath("receive/sample.bin") : fixture.filePath("receive");
            check(receiving.start(protocol,true,destination) && sending.start(protocol,false,source) &&
                  until([&]{return sent && got;}), qPrintable(protocol + " crosses loopback Telnet BINARY transport"));
            QFile saved(fixture.filePath("receive/sample.bin"));
            check(saved.open(QIODevice::ReadOnly) && saved.readAll() == payload, "Telnet modem preserves exact binary payload");
            QObject::disconnect(wire); QObject::disconnect(stream);
          }
        }
        displayed.clear();
        check(socket.requestBinary(false) && !socket.binaryReady(), "return to nonbinary Telnet");
        peer->write(QByteArray::fromHex("410d0042")); peer->flush();
        check(until([&]{return displayed.toHex().endsWith("410d42");}), "terminal CR-NUL decoding restored");
        socket.stop();check(until([&]{return !online;}),"Telnet disconnect");
    }
    return failures?1:0;
}
