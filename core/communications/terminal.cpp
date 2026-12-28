#include "terminal.h"
#include <algorithm>

namespace {
constexpr ushort cp437[] = {
    0x00c7, 0x00fc, 0x00e9, 0x00e2, 0x00e4, 0x00e0, 0x00e5, 0x00e7,
    0x00ea, 0x00eb, 0x00e8, 0x00ef, 0x00ee, 0x00ec, 0x00c4, 0x00c5,
    0x00c9, 0x00e6, 0x00c6, 0x00f4, 0x00f6, 0x00f2, 0x00fb, 0x00f9,
    0x00ff, 0x00d6, 0x00dc, 0x00a2, 0x00a3, 0x00a5, 0x20a7, 0x0192,
    0x00e1, 0x00ed, 0x00f3, 0x00fa, 0x00f1, 0x00d1, 0x00aa, 0x00ba,
    0x00bf, 0x2310, 0x00ac, 0x00bd, 0x00bc, 0x00a1, 0x00ab, 0x00bb,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,
    0x2555, 0x2563, 0x2551, 0x2557, 0x255d, 0x255c, 0x255b, 0x2510,
    0x2514, 0x2534, 0x252c, 0x251c, 0x2500, 0x253c, 0x255e, 0x255f,
    0x255a, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256c, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256b,
    0x256a, 0x2518, 0x250c, 0x2588, 0x2584, 0x258c, 0x2590, 0x2580,
    0x03b1, 0x00df, 0x0393, 0x03c0, 0x03a3, 0x03c3, 0x00b5, 0x03c4,
    0x03a6, 0x0398, 0x03a9, 0x03b4, 0x221e, 0x03c6, 0x03b5, 0x2229,
    0x2261, 0x00b1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00f7, 0x2248,
    0x00b0, 0x2219, 0x00b7, 0x221a, 0x207f, 0x00b2, 0x25a0, 0x00a0,
};
}

Terminal::Terminal(){reset();}
void Terminal::reset(){
    utf8.resetState();
    originMode=false;autoWrap=true;
    scrollTop=0;scrollBottom=height-1;
    pen={};state=Plain;x=y=savedX=savedY=0;wrap=false;past.clear();
    screen=QList<QList<TerminalCell>>(height,QList<TerminalCell>(width));
}
void Terminal::resize(int w,int h){
    width=qBound(40,w,160);height=qBound(10,h,60);
    for(auto &row:screen)row.resize(width);
    while(screen.size()<height)screen.append(QList<TerminalCell>(width));
    screen.resize(height);
    scrollTop=0;scrollBottom=height-1;
    x=qBound(0,x,width-1);y=qBound(0,y,height-1);wrap=false;
}
QChar Terminal::decode(unsigned char byte){return QChar(byte<128?ushort(byte):cp437[byte-128]);}
QByteArray Terminal::encode(const QString &text){
    QByteArray output;
    for(const auto ch:text){
        if(ch.unicode()<128)output.append(char(ch.unicode()));
        else{
            const auto *found=std::find(std::begin(cp437),std::end(cp437),ch.unicode());
            output.append(found==std::end(cp437)?'?':char(128+found-cp437));
        }
    }
    return output;
}
QList<TerminalCell> Terminal::line(int row)const{
    if(row<0)return {};
    auto value=row<past.size()?past.value(row):screen.value(row-past.size());
    value.resize(width);
    return value;
}
QString Terminal::visibleText()const{
    QStringList lines;
    for(const auto &row:screen){
        QString value;
        for(const auto &cell:row)value+=cell.ch;
        while(value.endsWith(' '))value.chop(1);
        lines.append(value);
    }
    return lines.join('\n');
}
void Terminal::shiftLines(int top,int bottom,int count,bool down){
    const auto blank=QList<TerminalCell>(width,pen);
    count=qMin(count,bottom-top+1);
    for(int i=0;i<count;++i){
        if(down){screen.removeAt(bottom);screen.insert(top,blank);}
        else {screen.removeAt(top);screen.insert(bottom,blank);}
    }
}
void Terminal::newline(){
    wrap=false;
    if(y!=scrollBottom){y=qMin(height-1,y+1);return;}
    if(scrollTop==0 && scrollBottom==height-1){
        past.append(screen.first());
        if(past.size()>600)past.removeFirst();
    }
    shiftLines(scrollTop,scrollBottom,1,false);
}
void Terminal::reverseIndex(){
    wrap=false;
    if(y==scrollTop)shiftLines(scrollTop,scrollBottom,1,true);
    else y=qMax(0,y-1);
}
void Terminal::feed(const QByteArray &data){
    QString text;
    text.reserve(data.size());
    for (unsigned char byte : data) text += byte < 32 || byte == 127 ? QChar(byte) : decode(byte);
    feedText(text);
}
void Terminal::feedUtf8(const QByteArray &data) { feedText(utf8(data)); }
void Terminal::feedText(const QString &text) {
    for (const auto ch : text) {
        const auto byte=ch.unicode();
        if(state!=Plain){escape(byte < 128 ? byte : 0);continue;}
        if(byte==27){state=Esc;continue;}
        if(byte=='\r'){x=0;wrap=false;continue;}
        if(byte=='\n'){newline();continue;}
        if(byte=='\b'){x=qMax(0,x-1);wrap=false;continue;}
        if(byte=='\t'){x=qMin(width-1,(x/8+1)*8);wrap=false;continue;}
        if(byte<32||byte==127)continue;
        if(wrap){newline();x=0;}
        auto cell=pen;cell.ch=ch;screen[y][x]=cell;
        if(x==width-1)wrap=autoWrap;else ++x;
    }
}
void Terminal::escape(unsigned char byte){
    if(state==ControlString){if(byte==7)state=Plain;else if(byte==27)state=StringEsc;return;}
    if(state==StringEsc){state=byte=='\\'?Plain:ControlString;return;}
    if(byte==27){state=Esc;return;}
    if(state==Esc){
        state=Plain;
        if(byte=='['){parameters.clear();state=Csi;}
        else if(byte==']'||byte=='P'||byte=='_'||byte=='^'||byte=='X')state=ControlString;
        else if(byte=='7'){savedX=x;savedY=y;}
        else if(byte=='8'){x=qBound(0,savedX,width-1);y=qBound(originMode?scrollTop:0,savedY,originMode?scrollBottom:height-1);wrap=false;}
        else if(byte=='D')newline();
        else if(byte=='E'){x=0;newline();}
        else if(byte=='M')reverseIndex();
        else if(byte=='c')reset();
        return;
    }
    if(byte>=0x40&&byte<=0x7e){if(state==Csi)csi(char(byte));state=Plain;return;}
    if(state==Csi&&(byte<0x20||byte>0x3f||parameters.size()>=48))state=CsiDiscard;
    else if(state==Csi)parameters.append(char(byte));
}
void Terminal::csi(char verb){
    if (parameters.startsWith('?')) {
        if (verb != 'h' && verb != 'l') return;
        const bool enabled = verb == 'h';
        for (const auto &mode : parameters.mid(1).split(';')) {
            if (mode == "6") {
                originMode = enabled;
                x = 0;
                y = originMode ? scrollTop : 0;
                wrap = false;
            } else if (mode == "7") {
                autoWrap = enabled;
                wrap = false;
            }
        }
        return;
    }
    const int topBound = originMode ? scrollTop : 0;
    const int bottomBound = originMode ? scrollBottom : height-1;
    for(char byte:parameters)if((byte<'0'||byte>'9')&&byte!=';')return;
    const auto args=parameters.split(';');
    auto number=[&](int index,int fallback=1){bool ok=false;const auto value=args.value(index).toInt(&ok);
        return !ok||value==0?fallback:qBound(0,value,999);};
    switch(verb){
    case 'A':y=qMax(topBound,y-number(0));break;
    case 'B':y=qMin(bottomBound,y+number(0));break;
    case 'C':x=qMin(width-1,x+number(0));break;
    case 'D':x=qMax(0,x-number(0));break;
    case 'G':x=qBound(0,number(0)-1,width-1);break;
    case 'H':case 'f':y=qBound(topBound,topBound+number(0)-1,bottomBound);x=qBound(0,number(1)-1,width-1);break;
    case 'd':y=qBound(topBound,topBound+number(0)-1,bottomBound);break;
    case 'r':{
        const int top=number(0)-1,bottom=number(1,height)-1;
        if(top>=0 && top<bottom && bottom<height){scrollTop=top;scrollBottom=bottom;x=0;y=originMode?scrollTop:0;}
        break;
    }
    case 'L':case 'M':
        if(y>=scrollTop && y<=scrollBottom)shiftLines(y,scrollBottom,number(0),verb=='L');
        break;
    case 'S':case 'T':shiftLines(scrollTop,scrollBottom,number(0),verb=='T');break;
    case '@':case 'P':case 'X':{
        auto &row=screen[y];
        const int count=qMin(number(0),width-x);
        if(verb=='@')std::move_backward(row.begin()+x,row.end()-count,row.end());
        if(verb=='P')std::move(row.begin()+x+count,row.end(),row.begin()+x);
        const auto blank=verb=='P'?row.end()-count:row.begin()+x;
        std::fill(blank,blank+count,pen);
        break;
    }
    case 's':savedX=x;savedY=y;break;
    case 'u':x=qBound(0,savedX,width-1);y=qBound(topBound,savedY,bottomBound);break;
    case 'J':{
        const int mode=number(0,0);
        if(mode==2||mode==3){for(auto &row:screen)row.fill(TerminalCell{});if(mode==3)past.clear();}
        else if(mode==0||mode==1)for(int row=0;row<height;++row)for(int col=0;col<width;++col){
            const int cell=row*width+col,cursor=y*width+x;
            if((mode==0&&cell>=cursor)||(mode==1&&cell<=cursor))screen[row][col]={};
        }
        break;
    }
    case 'K':{
        const int mode=number(0,0);
        for(int col=0;col<width;++col)
            if(mode==2||(mode==0&&col>=x)||(mode==1&&col<=x))screen[y][col]={};
        break;
    }
    case 'm':
        for(int i=0;i<args.size();++i){
            const int v=number(i,0);
            if(v==38||v==48){if(args.value(i+1)=="5")i+=2;else if(args.value(i+1)=="2")i+=4;continue;}
            if(v==0)pen={};
            else if(v==1)pen.bold=true;else if(v==22)pen.bold=false;
            else if(v==7)pen.reverse=true;else if(v==27)pen.reverse=false;
            else if(v>=30&&v<=37)pen.fg=v-30;
            else if(v>=40&&v<=47)pen.bg=v-40;
            else if(v>=90&&v<=97)pen.fg=v-90+8;
            else if(v>=100&&v<=107)pen.bg=v-100+8;
            else if(v==39)pen.fg=7;else if(v==49)pen.bg=0;
        }
        return;
    default:return;
    }
    wrap=false;
}
