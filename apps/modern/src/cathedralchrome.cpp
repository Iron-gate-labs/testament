#include "cathedralchrome.h"
#include "cathedralskin.h"

#include <QHash>
#include <QPainter>
#include <QPainterPath>

namespace {
constexpr auto art = ":/testament-cathedral/art/";

QPixmap artwork(const char *name) {
    return QPixmap(QString::fromLatin1(art) + name);
}

const QPixmap &connectedArt(const QString &name) {
    static QHash<QString,QPixmap> cache;
    auto entry = cache.constFind(name);
    if (entry == cache.cend())
        entry = cache.insert(name,QPixmap(":/testament-cathedral-connected/art/connected/" + name + ".png"));
    return *entry;
}

// Scale from the strip height. Keep both outer ends anchored and use only
// a quiet vertical sample when a wider window needs more backing.
void horizontalTrim(QPainter &p,const QRect &target,const QPixmap &art) {
    if (target.isEmpty() || art.isNull()) return;
    const qreal scale = target.height()/double(art.height());
    const int wing = qMin(target.width()/2,qRound(art.width()*scale/2));
    const qreal sampleWidth = wing/scale;
    const int x = target.x(), y = target.y(), w = target.width(), h = target.height();
    p.drawPixmap(QRectF(x,y,wing,h),art,QRectF(0,0,sampleWidth,art.height()));
    const int gap = w-2*wing;
    if (gap > 0)
        p.drawPixmap(QRect(x+wing,y,gap,h),art,QRect(art.width()/3,0,1,art.height()));
    p.drawPixmap(QRectF(x+w-wing,y,wing,h),art,QRectF(art.width()-sampleWidth,0,sampleWidth,art.height()));
}

void paintConnectedHeader(QPainter &p,const QRect &bounds,int columnWidth) {
    const auto &art = connectedArt("header-panorama");
    if (art.isNull() || bounds.isEmpty() || bounds.width() <= columnWidth) return;
    if (!columnWidth) {
        const auto factor = qMax(bounds.width()/1266.0,bounds.height()/243.0);
        const QSizeF sourceSize(bounds.width()/factor,bounds.height()/factor);
        const QRectF source(243+(1266-sourceSize.width())/2,(243-sourceSize.height())/2,sourceSize.width(),sourceSize.height());
        p.drawPixmap(QRectF(bounds),art,source);
        return;
    }
    p.drawPixmap(QRect(0,0,columnWidth,bounds.height()),art,QRect(0,0,243,243));
    const int available = bounds.width()-columnWidth;
    const qreal scale = qMax(available/1266.0,bounds.height()/243.0);
    const QSizeF sample(available/scale,bounds.height()/scale);
    // Anchor the horizontal sill at the mural join. A wide window crops
    // vertically above the sill instead of interpolating a band through the arches.
    p.drawPixmap(QRectF(columnWidth,0,available,bounds.height()),art,
                 QRectF(243+(1266-sample.width())/2,243-sample.height(),sample.width(),sample.height()));
    if (sample.height() < 242) {
        // Retain the master-scale edge where the banner crosses the mural
        // seam, then blend into the wider bottom-aligned panorama.
        const int width = qMin(available,qRound(bounds.height()*76.0/243.0));
        if (width < 2) return;
        QPixmap junction(width,bounds.height());
        junction.fill(Qt::transparent);
        {
            QPainter blend(&junction);
            blend.setRenderHint(QPainter::SmoothPixmapTransform);
            blend.drawPixmap(junction.rect(),art,QRect(243,0,76,243));
            blend.setCompositionMode(QPainter::CompositionMode_DestinationIn);
            QLinearGradient join(0,0,width,0);
            join.setColorAt(0,Qt::white);
            join.setColorAt(0.29,Qt::white);
            join.setColorAt(1,Qt::transparent);
            blend.fillRect(junction.rect(),join);
        }
        p.drawPixmap(columnWidth,0,junction);
    }
}

void drawGilt(QPainter &p, const QRect &r, const QPixmap &frame) {
    p.setPen(QColor("#765029"));
    p.drawRoundedRect(r.adjusted(2, 2, -3, -3), 5, 5);
    p.setPen(QColor("#c4934e"));
    p.drawRoundedRect(r.adjusted(4, 4, -5, -5), 4, 4);
    const int corner = 19;
    for (const auto &pair : {QPair<QPoint, QPoint>{r.topLeft(), QPoint(0,0)}, QPair<QPoint, QPoint>{r.topRight()-QPoint(corner-1,0), QPoint(64-corner,0)},
                            QPair<QPoint, QPoint>{r.bottomLeft()-QPoint(0,corner-1), QPoint(0,64-corner)},
                            QPair<QPoint, QPoint>{r.bottomRight()-QPoint(corner-1,corner-1), QPoint(64-corner,64-corner)}})
        p.drawPixmap(QRect(pair.first,QSize(corner,corner)), frame, QRect(pair.second,QSize(corner,corner)));
}

void cropCover(QPainter &p, const QRect &target, const QPixmap &source) {
    if (target.isEmpty() || source.isNull()) return;
    const auto scale = qMax(double(target.width()) / source.width(), double(target.height()) / source.height());
    const QSizeF size(target.width()/scale,target.height()/scale);
    const QRectF crop(QPointF((source.width()-size.width())/2,(source.height()-size.height())/2),size);
    p.drawPixmap(QRectF(target),source,crop);
}
}

void paintCathedralFrame(QPainter &painter, const QRect &bounds) {
    static const auto frame = artwork("gilt-frame.png");
    drawGilt(painter, bounds, frame);
}

CathedralHeader::CathedralHeader(QWidget *parent) : QLabel("Testament", parent),
    golgotha(artwork("header-golgotha.jpg")), city(artwork("header-city.jpg")), wood(artwork("wood.png")), frame(artwork("gilt-frame.png")) {
    setObjectName("cathedralHeader");
    setAttribute(Qt::WA_TransparentForMouseEvents);
}

void CathedralHeader::setArchitecture(bool enabled, int columnWidth) {
    if (connectedArchitecture == enabled && muralWidth == columnWidth) return;
    connectedArchitecture = enabled;
    muralWidth = columnWidth;
    update();
}

void CathedralHeader::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    p.drawTiledPixmap(rect(), wood);
    const int wing = width() * 33 / 100;
    const auto left = QRect(4, 4, wing, height() - 8);
    const auto right = QRect(width() - wing - 4, 4, wing, height() - 8);
    const bool sharedShell = CathedralSkin::active(this);
    static const QPixmap supplied(":/testament-library/art/panorama.png");
    const bool hasPanorama = sharedShell && supplied.size() == QSize(1331,200);
    if (connectedArchitecture) {
        paintConnectedHeader(p,rect(),muralWidth);
        static const auto wordmark = CathedralSkin::trimTransparent(
            QPixmap(":/testament-artwork/welcome/courtyard-title.png"));
        const int wordmarkHeight = qMin(height()-8,qBound(36,qRound(height()*0.58),126));
        if (!wordmark.isNull() && wordmarkHeight > 0) {
            const auto size = wordmark.size().scaled(QSize(width()-16,wordmarkHeight),Qt::KeepAspectRatio);
            const QRect target(QPoint((width()-size.width())/2,(height()-size.height())/2),size);
            p.setRenderHint(QPainter::SmoothPixmapTransform,false);
            p.drawPixmap(target,wordmark);
        }
        return;
    }
    if (sharedShell) {
        static const auto fallback = CathedralSkin::architecture().copy(205,0,1331,200);
        const auto &panorama = hasPanorama ? supplied : fallback;
        const int width = qMin(this->width() - 8,1331);
        cropCover(p,QRect((this->width()-width)/2,4,width,height()-8),panorama);
    } else {
        cropCover(p, left, golgotha);
        cropCover(p, right, city);
    }
    QLinearGradient fade(0,0,width(),0);
    fade.setColorAt(0,QColor(28,15,8,12));
    fade.setColorAt(0.32,QColor(28,15,8,hasPanorama ? 25 : sharedShell ? 165 : 250));
    fade.setColorAt(0.68,QColor(28,15,8,hasPanorama ? 25 : sharedShell ? 165 : 250));
    fade.setColorAt(1,QColor(28,15,8,12));
    p.fillRect(rect().adjusted(4,4,-4,-4),fade);
    QFont letter("DejaVu Serif");
    letter.setPixelSize(qBound(25,height()*6/10,47));
    letter.setLetterSpacing(QFont::PercentageSpacing, 115);
    letter.setWeight(QFont::DemiBold);
    const auto inscription = QStringLiteral("✝  TESTAMENT  ✝");
    QPainterPath outline;
    outline.addText(QPointF(),letter,inscription);
    outline.translate(QPointF(rect().center())-outline.boundingRect().center());
    QLinearGradient leaf(0,height()/4,0,height()*3/4);
    leaf.setColorAt(0,QColor("#fff1c2"));
    leaf.setColorAt(0.56,QColor("#d89d4c"));
    leaf.setColorAt(1,QColor("#ffe6a3"));
    p.strokePath(outline,QPen(QColor("#311a0a"),2));
    p.fillPath(outline,leaf);
    drawGilt(p,rect(),frame);
}

CathedralRail::CathedralRail(QWidget *parent) : QWidget(parent) {
    setObjectName("cathedralGlassRail");
    setAttribute(Qt::WA_TransparentForMouseEvents);
}
void CathedralRail::paintEvent(QPaintEvent *) {
    const auto &mural = connectedArt("stained-glass-column");
    if (mural.isNull()) return;
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const int muralHeight = qRound(width()*757.0/243.0);
    painter.drawPixmap(QRect(0,0,width(),muralHeight),mural,mural.rect());
    if (muralHeight < height())
        painter.drawPixmap(QRect(0,muralHeight,width(),height()-muralHeight),mural,QRect(0,756,243,1));
}

CathedralArchitecturePanel::CathedralArchitecturePanel(Part kind, QWidget *parent)
    : QWidget(parent), part(kind) {}

void CathedralArchitecturePanel::setArchitecture(bool enabled,qreal scale) {
    if (connectedArchitecture == enabled && artworkScale == scale) return;
    connectedArchitecture = enabled;
    artworkScale = scale;
    update();
}

void CathedralArchitecturePanel::paintEvent(QPaintEvent *event) {
    if (!connectedArchitecture) { QWidget::paintEvent(event); return; }
    QPainter p(this);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    if (part == Part::Navigation) {
        horizontalTrim(p,rect(),connectedArt("navigation-backing"));
        return;
    }
    const int top = qRound(21*artworkScale), bottom = qRound(23*artworkScale);
    const int left = qRound(5*artworkScale), right = qRound(19*artworkScale);
    const int middle = qMax(0,height()-top-bottom);
    p.fillRect(rect(),QColor("#27170f"));
    horizontalTrim(p,QRect(0,0,width(),top),connectedArt("workspace-top"));
    horizontalTrim(p,QRect(0,height()-bottom,width(),bottom),connectedArt("workspace-bottom"));
    p.drawPixmap(QRect(0,top,left,middle),connectedArt("workspace-left"));
    p.drawPixmap(QRect(width()-right,top,right,middle),connectedArt("workspace-right"));
}

void CathedralStatusBar::setArchitecture(bool enabled,int columnWidth,int footerHeight) {
    const bool changed = connectedArchitecture != enabled;
    connectedArchitecture = enabled;
    muralWidth = columnWidth;
    if (changed) setStyleSheet(enabled ? QStringLiteral(
        "QStatusBar { background: transparent; border: none; } QStatusBar::item { border: none; }") : QString{});
    if (enabled) setFixedHeight(footerHeight);
    else { setMinimumHeight(0); setMaximumHeight(QWIDGETSIZE_MAX); }
    update();
}

void CathedralStatusBar::paintEvent(QPaintEvent *event) {
    if (connectedArchitecture) {
        QPainter p(this);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        if (muralWidth > 0)
            p.drawPixmap(QRect(0,0,muralWidth,height()),connectedArt("footer-left"));
        horizontalTrim(p,QRect(muralWidth,0,width()-muralWidth,height()),connectedArt("footer-main"));
        if (!currentMessage().isEmpty()) {
            const auto textHeight = fontMetrics().height();
            const int textWidth = qMin(width()-4,fontMetrics().horizontalAdvance(currentMessage())+12);
            p.fillRect(QRect(2,(height()-textHeight)/2,textWidth,textHeight),QColor(31,18,11,187));
        }
    }
    QStatusBar::paintEvent(event);
}

CathedralHeading::CathedralHeading(QWidget *parent) : QLabel(parent),
    parchment(artwork("parchment.png")), frame(artwork("gilt-frame.png")), scripture(artwork("scripture-desk.jpg")),
    study(artwork("study-scriptorium.jpg")), research(artwork("research-scriptory.jpg")) {}
void CathedralHeading::setIlluminated(bool value) {
    illuminated = value;
    setMinimumHeight(value ? 46 : 0);
    update();
}
void CathedralHeading::paintEvent(QPaintEvent *event) {
    if (!illuminated) { QLabel::paintEvent(event); return; }
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    const bool shared = CathedralSkin::active(this);
    if (shared) CathedralSkin::panel(p,rect(),true);
    else p.drawTiledPixmap(rect(),parchment);
    const auto label = text();
    const auto &picture = label=="Study" ? study :
        (label=="Connections" || label=="Atlas" || label=="Lexicon" || label=="Dictionary" || label=="Commentary") ? research : scripture;
    if (width() >= 530) {
        const int x = width() * 62 / 100;
        const int margin = shared ? CathedralSkin::ornamentDepth + 1 : 3;
        cropCover(p, QRect(x,margin,width()-x-margin,height()-2*margin), picture);
        QLinearGradient wash(x,0,x+100,0);
        wash.setColorAt(0,QColor("#f7e3b8"));
        wash.setColorAt(1,QColor(247,227,184,0));
        p.fillRect(x,margin,100,height()-2*margin,wash);
    }
    if (!label.isEmpty()) {
        const int size = qMax(22, height() - 14);
        const QRect initial(8, (height() - size) / 2, size, size);
        p.fillRect(initial,QColor("#332552"));
        if (!shared) drawGilt(p,initial,frame);
        QFont capitals("DejaVu Serif", qMax(13, size * 6 / 10), QFont::Bold);
        p.setFont(capitals);
        p.setPen(QColor("#ffde8c"));
        p.drawText(initial,Qt::AlignCenter,label.left(1).toUpper());
        QFont caption("DejaVu Serif", qMax(15, height() * 38 / 100), QFont::DemiBold);
        p.setFont(caption);
        p.setPen(QColor("#592219"));
        const int start = initial.right() + 3;
        const auto rest = p.fontMetrics().elidedText(label.mid(1), Qt::ElideRight,
                                                    qMax(0, (width() >= 530 ? width() * 62 / 100 : width() - 8) - start));
        p.drawText(QRect(start, 0, width() - start, height()), Qt::AlignVCenter | Qt::AlignLeft, rest);
    }
    if (!shared) drawGilt(p,rect(),frame);
}

QIcon cathedralIcon(const QString &destination) {
    static QHash<QString,QIcon> icons;
    if (icons.contains(destination)) return icons.value(destination);
    QPixmap raster(76,64);
    raster.fill(Qt::transparent);
    QPainter painter(&raster);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(2,2);
    painter.translate(3,0);
    QLinearGradient gold(0,4,0,28);
    gold.setColorAt(0,QColor("#fff1bf"));
    gold.setColorAt(0.53,QColor("#dcad61"));
    gold.setColorAt(1,QColor("#9b5f27"));
    painter.setPen(QPen(gold,1.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    const auto outline = [&painter](std::initializer_list<QPointF> vertices) {
        QPolygonF polygon;
        for (const auto &v : vertices) polygon.append(v);
        painter.drawPolyline(polygon);
    };
    const auto line = [&painter](int a,int b,int c,int d) { painter.drawLine(a,b,c,d); };
    if (destination=="Welcome") {
        outline({{3,15},{16,4},{29,15}}); outline({{6,14},{6,27},{26,27},{26,14}});
        painter.drawRect(13,19,6,8); line(16,7,16,13); line(13,10,19,10);
    } else if (destination=="Scriptures" || destination=="Menu") {
        outline({{16,8},{11,5},{4,5},{3,24},{11,24},{16,27},{21,24},{29,24},{28,5},{21,5},{16,8},{16,27}});
        for (int y : {10,14,18}) { line(7,y,12,y+1); line(21,y+1,25,y); }
    } else if (destination=="Research") {
        painter.drawEllipse(4,4,17,17); line(19,19,28,28); painter.drawEllipse(8,8,9,9);
    } else if (destination=="Study") {
        painter.drawEllipse(QRectF(10,4,18,11));
        line(5,26,25,7); line(14,18,22,18); line(19,13,27,13); line(4,27,15,27);
    } else if (destination=="Library") {
        for (int x : {4,13,22}) { painter.drawRoundedRect(x,5,6,22,1,1); line(x+1,10,x+5,10); line(x+1,23,x+5,23); }
    } else if (destination=="Media") {
        painter.drawEllipse(5,5,22,22);
        for (const auto &point : {QPoint(16,10),QPoint(22,16),QPoint(16,22),QPoint(10,16)}) painter.drawEllipse(point,2,2);
    } else if (destination=="Fellowship") {
        for (const int x : {8,16,24}) painter.drawEllipse(QPoint(x,11),3,3);
        for (const int x : {8,16,24}) painter.drawArc(x-5,16,10,12,0,180*16);
        line(3,24,29,24);
    } else if (destination=="Browser") {
        painter.drawEllipse(4,4,24,24); painter.drawEllipse(10,4,12,24);
        line(5,16,27,16); line(8,10,24,10); line(8,22,24,22);
    } else if (destination=="Downloads") {
        line(16,4,16,21); outline({{9,14},{16,21},{23,14}}); outline({{5,20},{5,27},{27,27},{27,20}});
    } else if (destination=="Mail") {
        painter.drawRoundedRect(3,7,26,19,2,2);
        outline({{4,8},{16,18},{28,8}}); line(4,24,11,17); line(28,24,21,17);
    } else {
        painter.drawEllipse(8,8,16,16); painter.drawEllipse(12,12,8,8);
        for (const int x : {4,28}) line(x,16,x==4 ? 8 : 24,16);
        line(16,4,16,8); line(16,24,16,28);
    }
    painter.end();
    raster.setDevicePixelRatio(2);
    return icons.insert(destination,QIcon(raster)).value();
}
