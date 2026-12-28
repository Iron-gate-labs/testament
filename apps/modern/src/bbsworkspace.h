#pragma once
#include "telnetclient.h"
#include "sshclient.h"
#include "terminal.h"
#include <QWidget>
#include <functional>

class QScrollBar;
class QLabel;
class QPushButton;

class TerminalView : public QWidget {
public:
    TerminalView(Terminal &terminal,QWidget *parent);
    void configure(int size,int palette);
    void displayFrom(int row);
    std::function<void(const QByteArray &)> transmit;
    bool unicode = false;
protected:
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
private:
    Terminal &terminal;
    int mode=0,top=0,cellWidth=10,cellHeight=18;
};

class BbsWorkspace : public QWidget {
public:
    explicit BbsWorkspace(QWidget *parent);
private:
    TelnetClient client;
    SshClient ssh;
    Terminal terminal;
    TerminalView *view;
    QScrollBar *scrollback;
    QLabel *status;
    bool online=false, sshActive=false, telnetActive=false;
    void refresh(bool follow);
};
