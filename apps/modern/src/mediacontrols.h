#pragma once

#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>

namespace MediaControls {
enum class Symbol {
    Previous, Rewind, Play, Pause, Stop, Forward, Next, Volume, Muted,
    Shuffle, Repeat, RepeatOne, Fullscreen, ExitFullscreen, Subtitles
};

inline QIcon icon(Symbol symbol)
{
    QIcon result;
    for (const auto mode : {QIcon::Normal,QIcon::Disabled}) {
        QPixmap pixels(36,36);
        pixels.setDevicePixelRatio(2);
        pixels.fill(Qt::transparent);
        QPainter p(&pixels);
        p.setRenderHint(QPainter::Antialiasing);
        const QColor gold(mode==QIcon::Disabled ? "#838078" : "#F2C66B");
        p.setPen(QPen(gold,1.35,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        auto line=[&](qreal x,qreal y,qreal toX,qreal toY) { p.drawLine(QPointF(x,y),QPointF(toX,toY)); };
        auto triangle=[&](qreal x,bool right) {
            const auto tip=x+(right?5:-5);
            QPolygonF points{QPointF(x,4),QPointF(x,14),QPointF(tip,9)};
            p.setBrush(gold);
            p.drawPolygon(points);
            p.setBrush(Qt::NoBrush);
        };
        switch (symbol) {
        case Symbol::Previous: line(3,4,3,14); triangle(12,false); break;
        case Symbol::Rewind: triangle(8,false); triangle(14,false); break;
        case Symbol::Play: triangle(6,true); break;
        case Symbol::Pause: line(6,4,6,14); line(12,4,12,14); break;
        case Symbol::Stop: p.fillRect(QRectF(4.5,4.5,9,9),gold); break;
        case Symbol::Forward: triangle(4,true); triangle(10,true); break;
        case Symbol::Next: triangle(6,true); line(15,4,15,14); break;
        case Symbol::Volume:
        case Symbol::Muted:
            p.drawPolyline(QPolygonF{QPointF(2,7),QPointF(5,7),QPointF(8,4),QPointF(8,14),
                                    QPointF(5,11),QPointF(2,11),QPointF(2,7)});
            if (symbol==Symbol::Muted) { line(11,7,15,11); line(15,7,11,11); }
            else { p.drawArc(QRectF(5,4,9,10),-55*16,110*16); p.drawArc(QRectF(5,2,13,14),-52*16,104*16); }
            break;
        case Symbol::Shuffle:
            line(2,5,5,5); line(5,5,12,13); line(12,13,16,13);
            line(2,13,5,13); line(5,13,12,5); line(12,5,16,5);
            line(14,3,16,5); line(14,15,16,13);
            break;
        case Symbol::Repeat:
        case Symbol::RepeatOne:
            p.drawPolyline(QPolygonF{QPointF(3,8),QPointF(3,5),QPointF(15,5)});
            p.drawPolyline(QPolygonF{QPointF(13,3),QPointF(15,5),QPointF(13,7)});
            p.drawPolyline(QPolygonF{QPointF(15,10),QPointF(15,13),QPointF(3,13)});
            p.drawPolyline(QPolygonF{QPointF(5,11),QPointF(3,13),QPointF(5,15)});
            if (symbol==Symbol::RepeatOne) line(9,7.5,9,10.5);
            break;
        case Symbol::Fullscreen:
        case Symbol::ExitFullscreen:
            for (int x : {-1,1}) for (int y : {-1,1}) {
                const int outer=symbol==Symbol::Fullscreen ? 6 : 3;
                const int inner=symbol==Symbol::Fullscreen ? 3 : 6;
                line(9+x*inner,9+y*outer,9+x*outer,9+y*outer);
                line(9+x*outer,9+y*outer,9+x*outer,9+y*inner);
            }
            break;
        case Symbol::Subtitles:
            p.drawRoundedRect(QRectF(2,4,14,10),1,1);
            line(4.5,8,8,8); line(10,8,13.5,8); line(4.5,11,13.5,11);
            break;
        }
        p.end();
        result.addPixmap(pixels,mode);
    }
    return result;
}

inline void describe(QToolButton *button,Symbol symbol,const QString &label)
{
    button->setIcon(icon(symbol));
    button->setAccessibleName(label);
    button->setToolTip(label);
}

inline QToolButton *button(const char *name,Symbol symbol,const QString &label)
{
    auto *control=new QToolButton;
    control->setObjectName(QString::fromLatin1(name));
    control->setFocusPolicy(Qt::StrongFocus);
    control->setIconSize({18,18});
    describe(control,symbol,label);
    return control;
}
}
