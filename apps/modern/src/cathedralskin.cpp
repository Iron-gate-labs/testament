#include "cathedralskin.h"

#include <QPainter>
#include <QRegion>
#include <QPaintEvent>
#include <QCursor>
#include <QHash>
#include <QImage>
#include <QStyleOptionButton>
#include <QStyleOptionTab>
#include <QTabBar>

namespace {
const QPixmap &leather() { static const QPixmap image(":/testament-library/art/leather.jpg"); return image; }
const QPixmap &vellum() { static const QPixmap image(":/testament-library/art/vellum.jpg"); return image; }
const QPixmap &frame() { static const QPixmap image(":/testament-library/art/frame.png"); return image; }
const QPixmap &cover() { static const QPixmap image(":/testament-library/art/cover.jpg"); return image; }

void frameSlices(QPainter &p, QRect target, int edge) {
    if (target.isEmpty()) return;
    const auto &skin = frame();
    const int inset = qMin(edge, qMin(target.width() / 2, target.height() / 2));
    if (skin.size() != QSize(96,96) || inset < 3) return;
    p.save();
    const int depth = CathedralSkin::ornamentDepth;
    p.setClipRegion(QRegion(target).subtracted(QRegion(target.adjusted(depth,depth,-depth,-depth))),Qt::IntersectClip);
    constexpr int source[]{0, 24, 72, 96};
    const int xs[]{target.x(), target.x()+inset, target.x()+target.width()-inset, target.x()+target.width()};
    const int ys[]{target.y(), target.y()+inset, target.y()+target.height()-inset, target.y()+target.height()};
    for (int y=0; y<3; ++y) for (int x=0; x<3; ++x) {
        if (x == 1 && y == 1) continue;
        QRect sample(source[x],source[y],source[x+1]-source[x],source[y+1]-source[y]);
        // Retain the carved corners. Extend a narrow section of the straight lip
        // so a wide panel never magnifies ornamental marks along its edge.
        if (x == 1) { sample.setX(34); sample.setWidth(3); }
        if (y == 1) { sample.setY(34); sample.setHeight(3); }
        p.drawPixmap(QRect(xs[x],ys[y],xs[x+1]-xs[x],ys[y+1]-ys[y]), skin, sample);
    }
    p.restore();
}

bool controlArtwork(QPainter &p, const QRect &rect, const QString &family, const QString &state) {
    static QHash<QString,QPixmap> cache;
    const QString key = family + '-' + state;
    auto art = cache.constFind(key);
    if (art == cache.cend()) art = cache.insert(key,QPixmap(":/testament-library/art/" + key + ".png"));
    const int sourceWidth = family == "tab" ? 112 : 96;
    const int sourceHeight = family == "tab" ? 42 : 40;
    if (art->size() != QSize(sourceWidth,sourceHeight) || rect.width() < 3 || rect.height() < 3) return false;
    const int hInset = qMin(16,(rect.width()-1)/2);
    const int vInset = qMin(12,(rect.height()-1)/2);
    const int sx[]{0,16,sourceWidth-16,sourceWidth}, sy[]{0,12,sourceHeight-12,sourceHeight};
    const int dx[]{rect.x(),rect.x()+hInset,rect.x()+rect.width()-hInset,rect.x()+rect.width()};
    const int dy[]{rect.y(),rect.y()+vInset,rect.y()+rect.height()-vInset,rect.y()+rect.height()};
    for (int row=0; row<3; ++row) for (int col=0; col<3; ++col)
        p.drawPixmap(QRect(dx[col],dy[row],dx[col+1]-dx[col],dy[row+1]-dy[row]),*art,
                     QRect(sx[col],sy[row],sx[col+1]-sx[col],sy[row+1]-sy[row]));
    return true;
}

void buttonSurface(QPainter &p, const QRect &rect, bool selected, bool hover, bool enabled, bool focus,
                   bool pressed = false, const QString &family = QStringLiteral("button")) {
    const QString state = !enabled ? QStringLiteral("disabled") : pressed ? QStringLiteral("pressed") :
                          selected ? QStringLiteral("selected") : hover ? QStringLiteral("hover") : QStringLiteral("normal");
    const bool supplied = controlArtwork(p,rect,family,state) ||
                          (state != "normal" && controlArtwork(p,rect,family,QStringLiteral("normal")));
    if (!supplied) p.fillRect(rect, QColor("#251c16"));
    if (!supplied && (selected || hover || pressed)) {
        QLinearGradient glaze(0,rect.top(),0,rect.bottom());
        glaze.setColorAt(0,QColor(205,125,36,selected ? 175 : 85));
        glaze.setColorAt(0.5,QColor(112,55,16,selected ? 140 : 65));
        glaze.setColorAt(1,QColor(200,109,28,selected ? 180 : 85));
        p.fillRect(rect,glaze);
    } else if (!supplied && !enabled) p.fillRect(rect,QColor(20,12,7,125));
    if (!supplied) {
        p.setPen(QColor("#8e6136"));
        p.drawRoundedRect(rect.adjusted(1,1,-2,-2),3,3);
    }
    if (focus && controlArtwork(p,rect,family,QStringLiteral("focus"))) return;
    if (focus || selected) {
        p.setPen(QPen(QColor(focus ? "#ffe09b" : "#cc9349"),focus ? 2 : 1));
        p.drawRoundedRect(rect.adjusted(2,2,-3,-3),4,4);
    }
}

class PaintedTabBar final : public QTabBar {
public:
    using QTabBar::QTabBar;
protected:
    void paintEvent(QPaintEvent *event) override {
        if (!CathedralSkin::active(this)) { QTabBar::paintEvent(event); return; }
        QPainter p(this);
        p.setClipRegion(event->region());
        for (int i=0; i<count(); ++i) {
            const auto r = tabRect(i).adjusted(0,0,-1,-1);
            const bool current = i == currentIndex();
            buttonSurface(p,r,current,r.contains(mapFromGlobal(QCursor::pos())),isTabEnabled(i),hasFocus() && current,false,QStringLiteral("tab"));
            p.setPen(isTabEnabled(i) ? QColor("#ffe9b6") : QColor("#b8a286"));
            const auto label = p.fontMetrics().elidedText(tabText(i),Qt::ElideRight,qMax(0,r.width()-13));
            p.drawText(r.adjusted(5,0,-5,0),Qt::AlignCenter | Qt::TextShowMnemonic,label);
        }
    }
};
}

bool CathedralSkin::active(const QWidget *widget) {
    for (; widget; widget=widget->parentWidget())
        if (widget->property("cathedralGraphics").toBool()) return true;
    return false;
}

const QPixmap &CathedralSkin::architecture() {
    static const QPixmap image(":/testament-library/art/architecture.jpg");
    return image;
}

QPixmap CathedralSkin::trimTransparent(const QPixmap &art) {
    if (art.isNull() || !art.hasAlphaChannel()) return art;
    const auto alpha = art.toImage().convertToFormat(QImage::Format_Alpha8);
    int left = alpha.width(), right = -1, top = alpha.height(), bottom = -1;
    for (int y = 0; y < alpha.height(); ++y) {
        const auto *row = alpha.constScanLine(y);
        for (int x = 0; x < alpha.width(); ++x) {
            if (!row[x]) continue;
            left = qMin(left,x);
            right = qMax(right,x);
            top = qMin(top,y);
            bottom = y;
        }
    }
    if (right < left) return {};
    return art.copy(QRect(QPoint(left,top),QPoint(right,bottom)));
}

void CathedralSkin::drawCover(QPainter &p, const QRect &target, const QPixmap &image, Qt::Alignment align) {
    if (target.isEmpty() || image.isNull()) return;
    const qreal scale = qMax(qreal(target.width())/image.width(),qreal(target.height())/image.height());
    const QSizeF visible(target.width()/scale,target.height()/scale);
    const qreal x = align.testFlag(Qt::AlignLeft) ? 0 : (image.width()-visible.width())/2;
    const qreal y = align.testFlag(Qt::AlignTop) ? 0 : (image.height()-visible.height())/2;
    p.drawPixmap(QRectF(target),image,QRectF(QPointF(x,y),visible));
}

void CathedralSkin::surface(QPainter &p, const QRect &bounds, bool paper) {
    p.fillRect(bounds, paper ? QColor("#ebcf9c") : QColor("#24150c"));
    const auto &surface = paper ? vellum() : leather();
    if (!surface.isNull()) {
        p.drawTiledPixmap(bounds,surface);
        if (!paper) p.fillRect(bounds,QColor(31,23,18,140));
    }
}

void CathedralSkin::panel(QPainter &p, const QRect &bounds, bool paper) {
    surface(p,bounds,paper);
    frameSlices(p,bounds,14);
}

QIcon CathedralSkin::icon(const QString &name) {
    static const QStringList names{"Menu","Welcome","Scriptures","Research","Study","Library","Media","Fellowship",
                                   "Browser","Downloads","Mail","Settings"};
    static const QPixmap sheet(":/testament-library/art/icons.png");
    const int index=names.indexOf(name);
    if (index<0 || sheet.size()!=QSize(384,288)) return {};
    auto image=sheet.copy(index%4*96,index/4*96,96,96);
    return QIcon(image);
}

CathedralPanel::CathedralPanel(bool paper, QWidget *parent) : QFrame(parent), paper(paper) {}
void CathedralPanel::paintEvent(QPaintEvent *event) {
    if (!CathedralSkin::active(this)) { QFrame::paintEvent(event); return; }
    if (property("connectedBacking").toBool()) return;
    QPainter painter(this);
    if (property("cathedralFrameless").toBool()) CathedralSkin::surface(painter,rect(),paper);
    else CathedralSkin::panel(painter,rect(),paper);
}

QSize CathedralButton::minimumSizeHint() const {
    auto size = QPushButton::minimumSizeHint();
    if (CathedralSkin::active(this))
        size.setWidth(qMax(size.width(),fontMetrics().horizontalAdvance(text()) + (menu() ? 32 : 19)));
    return size;
}

void CathedralButton::paintEvent(QPaintEvent *event) {
    if (!CathedralSkin::active(this)) { QPushButton::paintEvent(event); return; }
    QPainter p(this);
    buttonSurface(p,rect().adjusted(0,0,-1,-1),isChecked(),underMouse(),isEnabled(),hasFocus(),isDown());
    const auto ink = isEnabled() ? QColor("#ffebbc") : QColor("#bba17c");
    p.setPen(ink);
    const auto labelRect = rect().adjusted(8,0,menu() ? -21 : -8,0);
    const auto label = p.fontMetrics().elidedText(text(),Qt::ElideRight,qMax(0,labelRect.width()));
    p.drawText(labelRect,Qt::AlignCenter|Qt::TextShowMnemonic,label);
    if (menu()) {
        const auto x=width()-12, y=height()/2;
        p.drawLine(x-3,y-1,x,y+2);
        p.drawLine(x,y+2,x+3,y-1);
    }
}

void CathedralNavButton::paintEvent(QPaintEvent *event) {
    if (!CathedralSkin::active(this)) { QToolButton::paintEvent(event); return; }
    QPainter p(this);
    buttonSurface(p,rect().adjusted(0,0,-1,-1),isChecked(),underMouse(),isEnabled(),hasFocus(),isDown());
    const auto image = icon().pixmap(QSize(35,35),devicePixelRatioF(),
                                    isEnabled() ? QIcon::Normal : QIcon::Disabled);
    const auto logical = image.deviceIndependentSize();
    p.drawPixmap(QPointF((width()-logical.width())/2,2),image);
    QFont labelFont("DejaVu Serif");
    labelFont.setPixelSize(width() < 72 ? 11 : 12);
    p.setFont(labelFont);
    p.setPen(isEnabled() ? QColor("#ffe4a2") : QColor("#bba17c"));
    const auto label = p.fontMetrics().elidedText(menu() ? accessibleName() : text(),Qt::ElideRight,width()-6);
    p.drawText(rect().adjusted(3,32,-3,-3),Qt::AlignHCenter|Qt::AlignVCenter,label);
    if (menu()) {
        const int x = width() - 9, y = height() - 11;
        p.drawLine(x-2,y-1,x,y+1);
        p.drawLine(x,y+1,x+2,y-1);
    }
}

LibraryTabs::LibraryTabs(QWidget *parent) : QTabWidget(parent) {
    setTabBar(new PaintedTabBar(this));
}

LibraryRows::LibraryRows(bool resources, QObject *parent) : QStyledItemDelegate(parent), resources(resources) {}
QSize LibraryRows::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const {
    auto size = QStyledItemDelegate::sizeHint(option,index);
    if (CathedralSkin::active(option.widget)) size.setHeight(qMax(size.height(),resources ? 41 : 30));
    return size;
}
void LibraryRows::paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const {
    if (!CathedralSkin::active(option.widget)) { QStyledItemDelegate::paint(p,option,index); return; }
    const auto row = option.rect.adjusted(1,0,-1,-1);
    const bool selected = option.state.testFlag(QStyle::State_Selected);
    const bool focused = option.state.testFlag(QStyle::State_HasFocus);
    p->save();
    p->setClipRect(row);
    if (resources) {
        if (selected) p->fillRect(row,QColor(205,146,61,153));
        if (selected || focused) {
            p->setPen(QColor(focused ? "#865619" : "#a47336"));
            p->drawRect(row.adjusted(2,1,-3,-2));
        }
    } else if (selected || focused || option.state.testFlag(QStyle::State_MouseOver)) {
        buttonSurface(*p,row,selected,!selected,true,focused);
    }
    const int margin=resources ? 42 : 9;
    if (resources && !cover().isNull()) {
        const QRect patch(row.x()+7,row.y()+5,26,row.height()-10);
        CathedralSkin::drawCover(*p,patch,cover());
    }
    p->setFont(option.font);
    p->setPen(resources ? QColor("#342014") : QColor("#ffe8b7"));
    const auto text = p->fontMetrics().elidedText(index.data().toString(),Qt::ElideRight,qMax(0,row.width()-margin-8));
    p->drawText(row.adjusted(margin,0,-7,0),Qt::AlignVCenter|Qt::AlignLeft,text);
    p->setPen(resources ? QColor(109,66,29,80) : QColor(190,125,58,74));
    p->drawLine(row.bottomLeft()+QPoint(6,0),row.bottomRight()-QPoint(6,0));
    p->restore();
}

LibraryTitle::LibraryTitle(QWidget *parent) : QWidget(parent) {
    setObjectName("libraryFlagshipTitle");
    setAccessibleName(tr("The Library"));
}
void LibraryTitle::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    CathedralSkin::surface(p,rect(),true);
    if (width() >= 615) {
        static const auto city = [] {
            const QPixmap panorama(":/testament-library/art/panorama.png");
            return panorama.size() == QSize(1331,200) ? panorama.copy(770,0,561,200)
                                                     : CathedralSkin::architecture().copy(695,3,790,192);
        }();
        p.save();
        p.setOpacity(0.38);
        const int illustrationWidth = qMin(width()*46/100,420);
        CathedralSkin::drawCover(p,QRect(width()-illustrationWidth-8,8,illustrationWidth,height()-16),city);
        p.restore();
        const int illustrationStart = width()-qMin(width()*46/100,420)-8;
        QLinearGradient paperEdge(illustrationStart,0,illustrationStart+80,0);
        paperEdge.setColorAt(0,QColor("#dfba82"));
        paperEdge.setColorAt(1,QColor(226,187,129,0));
        p.fillRect(QRect(illustrationStart,8,80,height()-16),paperEdge);
    }
    frameSlices(p,rect(),14);
    const QRect initial(14,11,height()-22,height()-22);
    if (!cover().isNull()) CathedralSkin::drawCover(p,initial,cover());

    p.setPen(QColor("#ffe4a2"));
    QFont initials("DejaVu Serif",qMax(12,height()/4),QFont::Bold);
    p.setFont(initials);
    p.drawText(initial,Qt::AlignCenter,QStringLiteral("L"));
    QFont title("DejaVu Serif",height()>68 ? 30 : 24,QFont::DemiBold);
    p.setFont(title);
    p.setPen(QColor("#4d2418"));
    p.drawText(rect().adjusted(initial.right()+14,0,-8,0),Qt::AlignVCenter|Qt::AlignLeft,tr("Library"));
}
