#include "modemtransfer.h"
#include <QFileDialog>
#include <QUuid>
#include <QTabWidget>
#include <QPlainTextEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QMenu>
#include <QToolButton>
#include <QJsonObject>
#include "communitydirectory.h"
#include "bbsworkspace.h"
#include "endpointdirectory.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QFontDatabase>
#include <QInputDialog>
#include <QDir>
#include <QFileInfo>
#include <QStackedWidget>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSpinBox>

TerminalView::TerminalView(Terminal &screen,QWidget *parent):QWidget(parent),terminal(screen){
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName("BBS character terminal");
}
void TerminalView::configure(int size,int palette){
    mode=palette;
    auto mono=QFontDatabase::systemFont(QFontDatabase::FixedFont);mono.setPointSize(size);setFont(mono);
    const QFontMetrics metrics(font());cellWidth=metrics.horizontalAdvance('M');cellHeight=metrics.height()+1;
    setFixedSize(terminal.columns()*cellWidth+8,terminal.rows()*cellHeight+8);update();
}
void TerminalView::displayFrom(int row){top=row;update();}
void TerminalView::paintEvent(QPaintEvent *event){
    Q_UNUSED(event);
    static const QColor ansi[]={"#170f0b","#b7463c","#66a76b","#c49a55","#5985b4","#ad6caa","#63aab1","#e8dabd",
                               "#655344","#f67b68","#90d58b","#ffd58a","#8db8ee","#e29fd6","#90dce0","#fff3d7"};
    QPainter painter(this);painter.fillRect(rect(),ansi[0]);
    const int base=QFontMetrics(font()).ascent()+4;
    for(int row=0;row<terminal.rows();++row){
        const auto line=terminal.line(top+row);
        for(int column=0;column<line.size();++column){
            const auto &cell=line.at(column);
            auto foreground=cell.reverse?cell.bg:cell.fg;
            auto background=cell.reverse?cell.fg:cell.bg;
            const QRect bounds(4+column*cellWidth,4+row*cellHeight,cellWidth,cellHeight);
            if(background)painter.fillRect(bounds,mode==1?QColor("#4f3316"):mode==2?QColor("#183820"):ansi[background]);
            if(cell.ch==u' ')continue;
            painter.setPen(mode==1?QColor("#ffba62"):mode==2?QColor("#88dc80"):ansi[foreground]);
            painter.drawText(bounds.x(),base+row*cellHeight,QString(cell.ch));
            if(cell.bold)painter.drawText(bounds.x()+1,base+row*cellHeight,QString(cell.ch));
        }
    }
    if(hasFocus()&&top==terminal.scrollback()){
        painter.setPen(QColor("#e8c67a"));
        painter.drawRect(4+terminal.cursorX()*cellWidth,4+terminal.cursorY()*cellHeight,cellWidth-1,cellHeight-1);
    }
}

void TerminalView::keyPressEvent(QKeyEvent *event){
    const auto modifiers = event->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier);
    const bool clipboardShortcut = modifiers == (Qt::ControlModifier | Qt::ShiftModifier);
    if (clipboardShortcut && event->key() == Qt::Key_C) {
        QApplication::clipboard()->setText(terminal.visibleText());
        return;
    }
    if (clipboardShortcut && event->key() == Qt::Key_V) {
        const auto text=QApplication::clipboard()->text();
        if(text.size()>4096)return;
        for(const auto ch:text)if(ch.unicode()<32||ch.unicode()==127){
            QMessageBox::information(this,"Terminal paste","Paste a single line without control characters.");return;}
        if(transmit&&!text.isEmpty())transmit(unicode ? text.toUtf8() : Terminal::encode(text));
        return;
    }
    QByteArray data;
    if (modifiers == Qt::ControlModifier && event->key() >= Qt::Key_A && event->key() <= Qt::Key_Z) {
        if (transmit) transmit(QByteArray(1, char(event->key() - Qt::Key_A + 1)));
        return;
    }
    switch(event->key()){
    case Qt::Key_Return:case Qt::Key_Enter:data=unicode ? "\r" : "\r\n";break;
    case Qt::Key_Backspace:data="\x08";break;
    case Qt::Key_Up:data="\x1b[A";break;
    case Qt::Key_Down:data="\x1b[B";break;
    case Qt::Key_Right:data="\x1b[C";break;
    case Qt::Key_Left:data="\x1b[D";break;
    case Qt::Key_Escape:data="\x1b";break;
    case Qt::Key_Home:data="\x1b[H";break;
    case Qt::Key_End:data="\x1b[F";break;
    case Qt::Key_Delete:data="\x1b[3~";break;
    case Qt::Key_PageUp:data="\x1b[5~";break;
    case Qt::Key_PageDown:data="\x1b[6~";break;
    default:data=unicode ? event->text().toUtf8() : Terminal::encode(event->text());break;
    }
    if(transmit&&!data.isEmpty())transmit(data);
}

BbsWorkspace::BbsWorkspace(QWidget *parent):QWidget(parent),client(this),ssh(this){
    auto *outer=new QVBoxLayout(this);
    outer->setContentsMargins(0,0,0,0);
    auto *tabs=new QTabWidget;
    outer->addWidget(tabs);
    auto *terminalPage=new QWidget;
    tabs->addTab(terminalPage,"Terminal");
    auto *boards=new QPlainTextEdit;
    boards->setReadOnly(true);
    tabs->addTab(boards,"Directory");
    auto *history=new QPlainTextEdit;
    history->setReadOnly(true);
    history->setPlaceholderText("Connection activity for this session");
    history->setMaximumBlockCount(100);
    tabs->addTab(history,"History");
    connect(tabs,&QTabWidget::currentChanged,this,[boards](int index) {
        if (index!=1) return;
        QStringList lines;
        for (const auto &protocol : {"Telnet","SSH"})
            for (const auto &value : communityEntries(protocol)) {
                const auto board=value.toObject();
                QStringList detail{board.value("name").toString()+" · "+board.value("status").toString()+
                    (board.value("review").toString().isEmpty() ? QString{} : " ("+board.value("review").toString()+")")};
                for (const auto &field : {"limitations","notes","source"})
                    if (!board.value(field).toString().isEmpty()) detail.append(board.value(field).toString());
                lines.append(detail.join("\n"));
            }
        boards->setPlainText(lines.join("\n\n"));
    });
    auto *layout=new QGridLayout(terminalPage);
    layout->setContentsMargins(0,0,0,0);
    auto *directory=new EndpointDirectory("bbs/directory",false,this);
    auto *sshDirectory=new EndpointDirectory("bbs/ssh-directory",EndpointDirectory::Service::Ssh,this);
    auto *directories=new QStackedWidget;
    directories->addWidget(directory);
    directories->addWidget(sshDirectory);
    auto *transport=new QComboBox;
    transport->addItems({"Telnet", "SSH"});
    transport->setAccessibleName("Board transport");
    auto *directoryBar=new QHBoxLayout;
    directoryBar->addWidget(transport);
    directoryBar->addWidget(directories,1);
    layout->addLayout(directoryBar,0,0,1,3);
    connect(transport,&QComboBox::currentIndexChanged,directories,&QStackedWidget::setCurrentIndex);
    auto *start=new QPushButton("Connect");
    auto *stop=new QPushButton("Disconnect");
    auto *settingsButton=new QToolButton;
    settingsButton->setText("Terminal");
    settingsButton->setPopupMode(QToolButton::InstantPopup);
    auto *settingsMenu=new QMenu(settingsButton);
    settingsButton->setMenu(settingsMenu);
    auto *copy=settingsMenu->addAction("Copy screen");
    auto *modem = new ModemTransfer(this);
    auto *files = settingsMenu->addMenu("File transfer");
    auto *abort = files->addAction("Cancel transfer");
    abort->setEnabled(false);
    const auto offer = [this, modem, abort](bool receiving) {
        if (!online || modem->active()) {
            status->setText("File transfers require an active terminal.");
            return;
        }
        if (!sshActive && !client.binaryReady()) {
            status->setText(client.requestBinary(true) ?
                "Requested bidirectional Telnet BINARY. Choose the transfer again after negotiation." :
                "Could not request Telnet BINARY.");
            return;
        }
        bool accepted = false;
        const auto protocol = QInputDialog::getItem(this, "Modem transfer", "Protocol",
            {"XMODEM", "YMODEM", "ZMODEM"}, 2, false, &accepted);
        if (!accepted) return;
        QString path;
        if (receiving) {
            const auto parent = QFileDialog::getExistingDirectory(this, "Choose a receive staging parent");
            if (parent.isEmpty()) return;
            const auto stage = QDir(parent).filePath("testament-bbs-" + QUuid::createUuid().toString(QUuid::WithoutBraces));
            if (!QDir().mkdir(stage) || !QFile::setPermissions(stage, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)) {
                status->setText("Could not create private staging folder.");
                return;
            }
            path = QDir(stage).filePath(protocol == "XMODEM" ? "received.bin" : "");
        } else {
            path = QFileDialog::getOpenFileName(this, "Choose a file to send");
            if (path.isEmpty()) return;
        }
        if (!modem->start(protocol, receiving, path)) {
            status->setText("Cannot start transfer. Check the utility, filename and staging directory.");
            return;
        }
        abort->setEnabled(true);
        status->setText(protocol + (receiving ? " receiving into " + path : " sending"));
    };
    connect(files->addAction("Send file…"), &QAction::triggered, this, [offer] { offer(false); });
    connect(files->addAction("Receive file…"), &QAction::triggered, this, [offer] { offer(true); });
    connect(abort, &QAction::triggered, modem, &ModemTransfer::cancel);
    connect(modem, &ModemTransfer::transmit, this, [this,modem](const QByteArray &data) {
        if (!(sshActive ? ssh.send(data) : client.binaryReady() && client.send(data))) modem->cancel();
    });
    connect(modem, &ModemTransfer::progress, this, [this](qint64 in, qint64 out) {
        status->setText(QString("Modem stream • received %1 bytes • sent %2 bytes").arg(in).arg(out));
    });
    connect(modem, &ModemTransfer::finished, this, [this, abort](bool ok, const QString &result) {
        abort->setEnabled(false);
        if (!ok) { if (sshActive) ssh.stop(); else client.stop(); }
        else if (!sshActive) client.requestBinary(false);
        status->setText(result);
        view->setFocus();
    });

    auto *settingsAction=settingsMenu->addAction("Display settings…");
    auto *fullScreen=settingsMenu->addAction("Full screen");
    connect(fullScreen,&QAction::triggered,this,[this] {
        auto *top=window();
        top->isFullScreen() ? top->showNormal() : top->showFullScreen();
    });
    layout->addWidget(start,0,3);layout->addWidget(stop,0,4);layout->addWidget(settingsButton,0,5);
    status=new QLabel("Offline • Telnet is unencrypted");
    status->setWordWrap(true);status->setTextFormat(Qt::PlainText);
    layout->addWidget(status,1,0,1,6);
    auto *area=new QScrollArea;
    view=new TerminalView(terminal,area);
    area->setWidget(view);area->setWidgetResizable(false);
    area->setAlignment(Qt::AlignLeft|Qt::AlignTop);
    layout->addWidget(area,2,0,1,5);
    scrollback=new QScrollBar(Qt::Vertical);scrollback->setAccessibleName("Terminal scrollback");
    layout->addWidget(scrollback,2,5,Qt::AlignRight);
    auto *palette=new QComboBox;palette->addItems({"ANSI colors","Amber","Green"});
    palette->setAccessibleName("Terminal palette");
    palette->setCurrentIndex(qBound(0,QSettings().value("bbs/palette",0).toInt(),2));
    auto number=[](int low,int high,int value,const QString &prefix){
        auto *spin=new QSpinBox;spin->setRange(low,high);spin->setValue(value);spin->setPrefix(prefix);return spin;
    };
    auto *columns=number(40,160,QSettings().value("bbs/columns",80).toInt(),"Cols ");
    auto *rows=number(10,60,QSettings().value("bbs/rows",25).toInt(),"Rows ");
    auto *font=number(6,24,QSettings().value("bbs/font",12).toInt(),"Font ");
    auto *settingsDialog=new QDialog(this);
    settingsDialog->setWindowTitle("Terminal display settings");
    auto *fields=new QFormLayout(settingsDialog);
    auto *encoding = new QComboBox;
    encoding->addItems({"Transport default", "CP437", "UTF-8"});
    encoding->setCurrentIndex(qBound(0, QSettings().value("bbs/encoding", 0).toInt(), 2));
    fields->addRow("Character encoding", encoding);
    connect(encoding, &QComboBox::currentIndexChanged, this, [this](int index) {
        QSettings().setValue("bbs/encoding", index);
        view->unicode = index == 2 || (index == 0 && sshActive);
    });
    fields->addRow("Palette",palette);
    fields->addRow("Columns",columns);
    fields->addRow("Rows",rows);
    fields->addRow("Font size",font);
    auto *close=new QDialogButtonBox(QDialogButtonBox::Close);
    fields->addRow(close);
    connect(close,&QDialogButtonBox::rejected,settingsDialog,&QDialog::reject);
    connect(settingsAction,&QAction::triggered,settingsDialog,&QDialog::open);
    layout->setRowStretch(2,1);
    auto configure=[=]{
        QSettings settings;settings.setValue("bbs/palette",palette->currentIndex());settings.setValue("bbs/columns",columns->value());
        settings.setValue("bbs/rows",rows->value());settings.setValue("bbs/font",font->value());
        terminal.resize(columns->value(),rows->value());client.resize(columns->value(),rows->value());
        ssh.resize(columns->value(),rows->value());
        view->configure(font->value(),palette->currentIndex());refresh(true);
    };
    connect(palette,&QComboBox::currentIndexChanged,this,configure);
    for(auto *spin:{columns,rows,font})connect(spin,&QSpinBox::valueChanged,this,configure);
    connect(start,&QPushButton::clicked,this,[this,directory,sshDirectory,transport,encoding]{
        if (sshActive || telnetActive) return;
        if (transport->currentIndex()==1) {
            const auto entry=sshDirectory->selected();
            const QDir folder(QFileInfo(QSettings().fileName()).absolutePath());
            if (!usableEndpoint(entry) || !QDir().mkpath(folder.absolutePath()) ||
                !ssh.start(entry.host,entry.port,entry.username,folder.filePath("testament-bbs-known-hosts"))) {
                status->setText("Enter a valid SSH board and username.");
                return;
            }
            sshActive=true;
            view->unicode = encoding->currentIndex() != 1;
            terminal.reset(); refresh(true); view->setFocus();
            return;
        }
        const auto selected=directory->selected();
        if(!usableEndpoint(selected)){status->setText("Add and select a board first.");return;}
        if(QMessageBox::question(this,"Unencrypted Telnet",
            "Telnet sends everything you type without encryption. Connect anyway?",
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        if(client.start(selected.host,selected.port)){telnetActive=true;view->unicode = encoding->currentIndex() == 2;terminal.reset();refresh(true);view->setFocus();}
    });
    connect(stop,&QPushButton::clicked,this,[this] { if (sshActive) ssh.stop(); else client.stop(); });
    connect(&ssh,&SshClient::status,this,[this,modem](const QString &line,bool connected) {
        if (!connected && modem->active()) modem->cancel();
        online=connected; sshActive=ssh.busy(); status->setText(line);
    });
    connect(&ssh,&SshClient::fingerprint,this,[this](const QString &hash) {
        ssh.trust(QMessageBox::question(this,"Verify SSH host key",
            "Compare the host fingerprint with your board operator before trusting it.\n\n"+hash,
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No)==QMessageBox::Yes);
    });
    connect(&ssh,&SshClient::passwordRequired,this,[this] {
        bool accepted=false;
        auto password=QInputDialog::getText(this,"SSH authentication","Session password",QLineEdit::Password,{},&accepted);
        ssh.authenticate(accepted ? password.toUtf8() : QByteArray{});
        password.fill(QChar::Null);
    });
    connect(&ssh,&SshClient::data,this,[this,modem](const QByteArray &bytes) {
        if (modem->active()) { modem->receive(bytes); return; }
        const bool follow=scrollback->value()==scrollback->maximum();
        if (view->unicode) terminal.feedUtf8(bytes); else terminal.feed(bytes);
        refresh(follow);
    });
    connect(copy,&QAction::triggered,this,[this]{QApplication::clipboard()->setText(terminal.visibleText());});
    connect(&client,&TelnetClient::status,this,[this,modem](const QString &line,bool connected){if (!connected && modem->active()) modem->cancel(); online=connected;telnetActive=client.active();status->setText(line);});
    connect(&client,&TelnetClient::status,history,[history](const QString &line,bool) { history->appendPlainText(line); });
    connect(&ssh,&SshClient::status,history,[history](const QString &line,bool) { history->appendPlainText(line); });
    connect(&client,&TelnetClient::binaryChanged,this,[this,modem](bool enabled) {
        if (!enabled && modem->active()) modem->cancel();
        if (enabled && !modem->active()) status->setText("Telnet BINARY ready. Choose the transfer action.");
    });
    connect(&client,&TelnetClient::data,this,[this,modem](const QByteArray &data){
        if (modem->active()) { if (client.binaryReady()) modem->receive(data); return; }
        const bool follow=scrollback->value()==scrollback->maximum();
        if (view->unicode) terminal.feedUtf8(data); else terminal.feed(data);
        refresh(follow);
    });
    connect(scrollback,&QScrollBar::valueChanged,view,&TerminalView::displayFrom);
    view->transmit=[this,modem](const QByteArray &data){if (online && !modem->active()) { if (sshActive) ssh.send(data); else client.send(data); }};
    terminal.feed("\x1b[1;33mTESTAMENT BULLETIN BOARDS\x1b[0m\r\n\r\nOffline terminal. Add a board to connect.\r\n");
    configure();
}

void BbsWorkspace::refresh(bool follow){
    scrollback->setRange(0,terminal.scrollback());
    if(follow)scrollback->setValue(terminal.scrollback());
    view->displayFrom(scrollback->value());
}
