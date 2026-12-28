#include "telnetclient.h"
#include "ircclient.h"
#include <QNetworkProxy>
#include <QTimer>

namespace {
constexpr unsigned char Iac=255, Do=253, Dont=254, Will=251, Wont=252, Sb=250, Se=240;
constexpr unsigned char Binary=0, Echo=1, Sga=3, Ttype=24, Naws=31;
QByteArray bytes(std::initializer_list<unsigned char> values){
    QByteArray result;
    for(auto value:values) result.append(char(value));
    return result;
}
}

QByteArray TelnetDecoder::escape(QByteArray value){
    return value.replace(bytes({Iac}),bytes({Iac,Iac}));
}

QByteArray TelnetDecoder::requestBinary(bool enabled) {
    if (binaryRequested == enabled) return {};
    binaryRequested = enabled;
    afterCr = false;
    if (enabled) return bytes({Iac,Will,Binary,Iac,Do,Binary});
    binaryIn = binaryOut = false;
    return bytes({Iac,Wont,Binary,Iac,Dont,Binary});
}

QByteArray TelnetDecoder::resize(int width,int height){
    columns=qBound(1,width,255);rows=qBound(1,height,255);
    if(!windowSize)return {};
    return bytes({Iac,Sb,Naws})+escape(bytes({0,static_cast<unsigned char>(columns),0,
           static_cast<unsigned char>(rows)}))+bytes({Iac,Se});
}

TelnetChunk TelnetDecoder::ingest(const QByteArray &data){
    TelnetChunk output;
    auto appendSub=[&](unsigned char byte){
        if(sub.size()<256)sub.append(char(byte));else overflow=true;
    };
    for(unsigned char byte:data){
        switch(state){
        case Text:
            if(byte==Iac){state=Command;break;}
            if(binaryIn || !(afterCr&&byte==0))output.display.append(char(byte));
            afterCr=!binaryIn && byte=='\r';
            break;
        case Command:
            if(byte==Iac){output.display.append(char(byte));afterCr=false;state=Text;}
            else if(byte==Do||byte==Dont||byte==Will||byte==Wont){command=byte;state=Option;}
            else if(byte==Sb){sub.clear();overflow=false;state=Sub;}
            else state=Text;
            break;
        case Option:
            if (byte == Binary) {
                if (command == Do) {
                    binaryOut = binaryRequested;
                    if (!binaryRequested) output.reply += bytes({Iac,Wont,Binary});
                } else if (command == Will) {
                    binaryIn = binaryRequested;
                    if (!binaryRequested) output.reply += bytes({Iac,Dont,Binary});
                } else if (command == Dont) binaryOut = false;
                else if (command == Wont) binaryIn = false;
            } else if(command==Do){
                bool *supported=byte==Naws?&windowSize:byte==Ttype?&terminalType:nullptr;
                if(!supported)output.reply+=bytes({Iac,Wont,byte});
                else if(!*supported){*supported=true;output.reply+=bytes({Iac,Will,byte});
                    if(byte==Naws)output.reply+=resize(columns,rows);}
            } else if(command==Dont){
                bool *supported=byte==Naws?&windowSize:byte==Ttype?&terminalType:nullptr;
                if(supported&&*supported){*supported=false;output.reply+=bytes({Iac,Wont,byte});}
            } else if(command==Will){
                bool *supported=byte==Echo?&remoteEcho:byte==Sga?&suppressGoAhead:nullptr;
                if(!supported)output.reply+=bytes({Iac,Dont,byte});
                else if(!*supported){*supported=true;output.reply+=bytes({Iac,Do,byte});}
            } else if(command==Wont){
                bool *supported=byte==Echo?&remoteEcho:byte==Sga?&suppressGoAhead:nullptr;
                if(supported&&*supported){*supported=false;output.reply+=bytes({Iac,Dont,byte});}
            }
            state=Text;break;
        case Sub:
            if(byte==Iac)state=SubCommand;else appendSub(byte);
            break;
        case SubCommand:
            if(byte==Iac){appendSub(Iac);state=Sub;}
            else if(byte==Se){
                if(!overflow&&terminalType&&sub==bytes({Ttype,1}))
                    output.reply+=bytes({Iac,Sb,Ttype,0})+"ANSI"+bytes({Iac,Se});
                state=Text;
            } else state=Sub;
            break;
        }
    }
    return output;
}

TelnetClient::TelnetClient(QObject *parent):QObject(parent){
    socket.setProxy(QNetworkProxy::NoProxy);
    socket.setReadBufferSize(32768);
    connect(&socket,&QTcpSocket::connected,this,[this]{emit status("Connected • unencrypted Telnet",true);});
    connect(&socket,&QTcpSocket::disconnected,this,[this]{emit status("Disconnected",false);});
    connect(&socket,&QTcpSocket::errorOccurred,this,[this](auto){emit status(socket.errorString(),false);});
    connect(&socket,&QTcpSocket::readyRead,this,[this]{
        const bool prior = decoder.binaryReady();
        const auto chunk=decoder.ingest(socket.read(32768));
        if(!chunk.reply.isEmpty()&&!queue(chunk.reply)){socket.abort();return;}
        if (prior != decoder.binaryReady()) emit binaryChanged(decoder.binaryReady());
        if(!chunk.display.isEmpty())emit data(chunk.display);
    });
}

bool TelnetClient::start(const QString &host,int port){
    if(socket.state()!=QAbstractSocket::UnconnectedState||!networkHostValid(host)||port<1||port>65535)return false;
    decoder={};decoder.resize(columns,rows);
    emit status("Connecting • unencrypted Telnet",false);
    socket.connectToHost(host,quint16(port));
    return true;
}

void TelnetClient::stop(){socket.abort();}
bool TelnetClient::queue(const QByteArray &data){
    return socket.state()==QAbstractSocket::ConnectedState&&socket.bytesToWrite()+data.size()<=65536&&
           socket.write(data)==data.size();
}
bool TelnetClient::requestBinary(bool enabled) {
    const auto request = decoder.requestBinary(enabled);
    return request.isEmpty() || queue(request);
}
bool TelnetClient::send(const QByteArray &data){return data.size()<=(binaryReady() ? 32768 : 4096)&&!data.isEmpty()&&queue(TelnetDecoder::escape(data));}
void TelnetClient::resize(int width,int height){
    columns=width;rows=height;
    const auto message=decoder.resize(width,height);
    if(!message.isEmpty())queue(message);
}
