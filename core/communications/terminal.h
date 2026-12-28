#pragma once
#include <QByteArray>
#include <QChar>
#include <QList>
#include <QString>
#include <QStringDecoder>

struct TerminalCell {QChar ch=u' ';quint8 fg=7,bg=0;bool bold=false,reverse=false;};

class Terminal {
public:
    Terminal();
    void resize(int columns,int rows);
    void reset();
    void feed(const QByteArray &data);
    void feedUtf8(const QByteArray &data);
    QList<TerminalCell> line(int row) const;
    QString visibleText() const;
    int columns() const{return width;}
    int rows() const{return height;}
    int cursorX() const{return x;}
    int cursorY() const{return y;}
    int scrollback() const{return past.size();}
    static QByteArray encode(const QString &text);
    static QChar decode(unsigned char byte);
private:
    enum State { Plain, Esc, Csi, CsiDiscard, ControlString, StringEsc } state=Plain;
    int width=80,height=25,x=0,y=0,savedX=0,savedY=0;
    int scrollTop=0,scrollBottom=24;
    bool wrap=false,originMode=false,autoWrap=true;
    QByteArray parameters;
    TerminalCell pen;
    QList<QList<TerminalCell>> screen,past;
    QStringDecoder utf8{QStringDecoder::Utf8};
    void feedText(const QString &text);
    void newline();
    void reverseIndex();
    void shiftLines(int top,int bottom,int count,bool down);
    void escape(unsigned char byte);
    void csi(char verb);
};
