#include "courtyardscene.h"
#include "cathedralskin.h"
#include "applicationtheme.h"
#include "wordsofjesus.h"

#include <QGraphicsOpacityEffect>
#include <QHideEvent>
#include <QLabel>
#include <QLayout>
#include <QPainterPath>
#include <QRegion>
#include <QResizeEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QShowEvent>
#include <QtMath>
#include <array>
#include <cmath>

namespace {
// Feet follow this chain in 640×360 artwork coordinates. The final point
// approaches the foreground bench from the open path.
const std::array<QPointF, 8> path{{
    {392,286}, {492,284}, {405,308}, {320,324}, {246,338}, {190,344}, {151,344}, {134,328}
}};
constexpr int bench = int(path.size()) - 1;

void paintPixelWordmark(QPainter &p, const QRect &bounds, qreal glint) {
    static const auto artwork = [] {
        const QPixmap source(":/testament-artwork/welcome/courtyard-title.png");
        return source.size() == QSize(384,80) ? CathedralSkin::trimTransparent(source) : QPixmap{};
    }();
    if (!artwork.isNull()) {
        const auto fit = artwork.size().scaled(bounds.size().boundedTo(QSize(420,118)),Qt::KeepAspectRatio);
        const QRect target(QPoint(bounds.center().x()-fit.width()/2,bounds.center().y()-fit.height()/2),fit);
        if (glint < 0) p.drawPixmap(target,artwork);
        else {
            QPixmap lit = artwork;
            {
                QPainter highlight(&lit);
                highlight.setCompositionMode(QPainter::CompositionMode_SourceAtop);
                const auto center = qBound(0.0,glint,1.0)*lit.width();
                QLinearGradient beam(center-18,0,center+18,0);
                beam.setColorAt(0,QColor(255,237,181,0));
                beam.setColorAt(0.5,QColor(255,237,181,125));
                beam.setColorAt(1,QColor(255,237,181,0));
                highlight.fillRect(lit.rect(),beam);
            }
            p.drawPixmap(target,lit);
        }
        return;
    }
    // Native pixel lettering until the dedicated transparent title is supplied.
    constexpr int glyphs[9][7]{
        {31,4,4,4,4,4,4}, {31,16,16,30,16,16,31}, {15,16,16,14,1,1,30},
        {31,4,4,4,4,4,4}, {14,17,17,31,17,17,17}, {17,27,21,21,17,17,17},
        {31,16,16,30,16,16,31}, {17,25,21,19,17,17,17}, {31,4,4,4,4,4,4},
    };
    constexpr int columns = 53;
    const int pixel = qMin(bounds.width()/(columns+2),bounds.height()/10);
    if (pixel < 1) return;
    const QPoint origin(bounds.center().x()-columns*pixel/2,bounds.center().y()-7*pixel/2);
    QRegion ink;
    for (int i=0; i<9; ++i)
        for (int y=0; y<7; ++y)
            for (int x=0; x<5; ++x)
                if (glyphs[i][y] & (16 >> x)) ink += QRect(origin+QPoint((i*6+x)*pixel,y*pixel),QSize(pixel,pixel));
    p.save();
    const int outline = qMax(1,pixel/3);
    const auto dark = ink.translated(-outline,0) | ink.translated(outline,0) |
        ink.translated(0,-outline) | ink.translated(0,outline) | ink.translated(0,pixel/2);
    p.setClipRegion(dark);
    p.fillRect(bounds,QColor("#402316"));
    p.setClipRegion(ink);
    const QColor bands[]{QColor("#ffe5a1"),QColor("#f0bd58"),QColor("#ba7129")};
    for (int row=0; row<7; ++row)
        p.fillRect(QRect(origin+QPoint(0,row*pixel),QSize(columns*pixel,pixel)),bands[row < 2 ? 0 : row < 5 ? 1 : 2]);
    if (glint >= 0)
        p.fillRect(origin.x()+int(glint*columns*pixel),origin.y(),pixel*2,pixel*7,QColor(255,240,176,155));
    p.restore();
}

class CourtyardWordmark final : public QLabel {
public:
    explicit CourtyardWordmark(QWidget *parent) : QLabel(QStringLiteral("TESTAMENT"), parent) {}
    qreal glint = -1;

protected:
    void paintEvent(QPaintEvent *) override {
        const auto theme = applicationMenuTheme(selectedApplicationTheme());
        QPainter painter(this);
        if (selectedApplicationTheme() == ApplicationTheme::Illuminated) {
            paintPixelWordmark(painter,rect(),glint);
            return;
        }
        painter.setRenderHint(QPainter::Antialiasing);
        auto shade = theme.background;
        shade.setAlpha(210);
        auto clear = shade;
        clear.setAlpha(0);
        QLinearGradient plate(0, 0, 0, height());
        plate.setColorAt(0, clear);
        plate.setColorAt(0.23, shade);
        plate.setColorAt(0.77, shade);
        plate.setColorAt(1, clear);
        painter.fillRect(rect(), plate);

        QFont lettering("DejaVu Serif");
        lettering.setWeight(QFont::DemiBold);
        lettering.setLetterSpacing(QFont::PercentageSpacing, 108);
        lettering.setPixelSize(qBound(25, int(width() * 0.116), 78));
        QPainterPath letters;
        letters.addText(QPointF(), lettering, text());
        const auto box = letters.boundingRect();
        letters.translate(rect().center() - box.center());
        QBrush ink(theme.heading);
        if (glint >= 0) {
            const auto bounds = letters.boundingRect();
            QLinearGradient shine(bounds.topLeft(), bounds.topRight());
            const auto center = qBound(0.0, glint, 1.0);
            shine.setColorAt(0, theme.heading);
            shine.setColorAt(qMax(0.0, center - 0.18), theme.heading);
            shine.setColorAt(center, theme.heading.lighter(122));
            shine.setColorAt(qMin(1.0, center + 0.18), theme.heading);
            shine.setColorAt(1, theme.heading);
            ink = shine;
        }
        painter.fillPath(letters, ink);
    }
};

void makeFade(QVariantAnimation &animation, int milliseconds, QGraphicsOpacityEffect *effect, QObject *owner) {
    effect->setEnabled(false);
    animation.setDuration(milliseconds);
    animation.setStartValue(0.0);
    animation.setEndValue(1.0);
    animation.setEasingCurve(QEasingCurve::OutCubic);
    QObject::connect(&animation, &QVariantAnimation::valueChanged, owner, [effect](const QVariant &value) {
        effect->setOpacity(value.toReal());
    });
    QObject::connect(&animation, &QVariantAnimation::finished, owner, [effect] { effect->setEnabled(false); });
}

void beginFade(QVariantAnimation &animation, QGraphicsOpacityEffect *effect) {
    animation.stop();
    effect->setOpacity(0.0);
    effect->setEnabled(true);
    animation.start();
}

}

CourtyardScene::CourtyardScene(QWidget *parent) : QWidget(parent),
    occlusion(":/testament-artwork/welcome/courtyard-foreground.png"),
    idle(":/testament-artwork/buddy/idle.png"),
    reading(":/testament-artwork/buddy/read.png"),
    resting(":/testament-artwork/buddy/rest.png"),
    greeting(":/testament-artwork/buddy/welcome.png")
{
    setObjectName("courtyardArtwork");
    setAccessibleName(tr("Monastery courtyard. Use the left and right arrows to select a companion, and Enter to read Scripture."));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setFocusPolicy(Qt::StrongFocus);
    timer.setInterval(125);
    timer.setTimerType(Qt::CoarseTimer);
    connect(&timer, &QTimer::timeout, this, &CourtyardScene::advance);
    auto *wordmark = new CourtyardWordmark(this);
    title = wordmark;
    title->setObjectName("courtyardTitle");
    title->setAttribute(Qt::WA_TransparentForMouseEvents);
    titleOpacity = new QGraphicsOpacityEffect(title);
    title->setGraphicsEffect(titleOpacity);
    makeFade(titleFade, 760, titleOpacity, this);
    connect(&titleFade, &QVariantAnimation::valueChanged, title, [this, wordmark] {
        wordmark->glint = shimmerEnabled ? titleFade.currentTime() / 760.0 : -1;
        wordmark->update();
    });
    connect(&titleFade, &QVariantAnimation::finished, title, [wordmark] {
        wordmark->glint = -1;
        wordmark->update();
    });
    credit = new QLabel(tr("Iron Gate Labs"), this);
    credit->setObjectName("courtyardAttribution");
    credit->setAlignment(Qt::AlignCenter);
    credit->setAttribute(Qt::WA_TransparentForMouseEvents);
    refreshPresentation();
}

void CourtyardScene::configure(bool animated, bool reduced, bool buddyVisible, bool minimized,
                               const QStringList &excluded) {
    if (animate == animated && reducedMotion == reduced && buddyShown == buddyVisible &&
        windowMinimized == minimized && hiddenCompanions == excluded) return;
    animate = animated;
    reducedMotion = reduced;
    buddyShown = buddyVisible;
    windowMinimized = minimized;
    if (hiddenCompanions != excluded) {
        hiddenCompanions = excluded;
        companions.configure(excluded);
    }
    const auto visible = characters();
    if (!visible.contains(speaker)) clearSpeech();
    if (!visible.contains(focusedCharacter)) focusedCharacter.clear();
    setFocusPolicy(showArtwork ? Qt::StrongFocus : Qt::NoFocus);
    updateClock();
    if (!animate || reducedMotion) companions.settleStatic();
    if (!animate || reducedMotion || windowMinimized) finishPresentation();
    update();
}

void CourtyardScene::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    updateClock();
    positionOverlays();
    startPresentation();
}

void CourtyardScene::hideEvent(QHideEvent *event) {
    QWidget::hideEvent(event);
    timer.stop();
    finishPresentation();
}

void CourtyardScene::updateClock() {
    if (isVisible() && showArtwork && !windowMinimized && animate && !reducedMotion) {
        if (!timer.isActive()) timer.start();
    } else {
        timer.stop();
    }
}

void CourtyardScene::setDevotional(WordsOfJesus *panel) {
    devotional = panel;
    panel->setParent(this);
    panel->show();
    quoteOpacity = new QGraphicsOpacityEffect(panel->quotationLabel());
    panel->quotationLabel()->setGraphicsEffect(quoteOpacity);
    makeFade(quoteFade, 480, quoteOpacity, this);
    connect(panel, &WordsOfJesus::excerptChanged, this, &CourtyardScene::fadeExcerpt);
    connect(panel, &WordsOfJesus::quotationGeometryChanged, this, &CourtyardScene::positionOverlays);
    positionOverlays();
}

void CourtyardScene::setArtworkVisible(bool visible) {
    if (visible == showArtwork) return;
    showArtwork = visible;
    setFocusPolicy(visible ? Qt::StrongFocus : Qt::NoFocus);
    if (!visible) clearSpeech();
    positionOverlays();
    updateClock();
    update();
}

void CourtyardScene::refreshPresentation() {
    const auto colors = applicationMenuTheme(selectedApplicationTheme());
    const auto surface = colors.background;
    credit->setStyleSheet(QString("color: %1; background: rgba(%2,%3,%4,215);"
                                 "font: 13px 'DejaVu Serif'; padding: 3px 8px;")
                          .arg(colors.text.name()).arg(surface.red()).arg(surface.green()).arg(surface.blue()));
    if (devotional) devotional->update();
    title->update();
    positionOverlays();
}

void CourtyardScene::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    positionOverlays();
}

void CourtyardScene::positionOverlays() {
    if (!title || !credit || !devotional || width() < 1 || height() < 1) return;
    const QRect area = showArtwork ? artworkBounds().toAlignedRect() : rect();
    const int inset = qBound(10, area.width() / 45, 32);
    const bool cathedral = selectedApplicationTheme() == ApplicationTheme::Illuminated;
    const int panelWidth = showArtwork ? qMin(590,int(area.width() * (cathedral ? 0.49 : 0.54))) :
                                         qMin(580,area.width() - 2 * inset);
    devotional->setFixedWidth(panelWidth);
    devotional->layout()->activate();
    devotional->setFixedHeight(devotional->sizeHint().height());
    if (showArtwork) {
        const int x = area.left() + inset;
        devotional->move(x, area.top() + inset);
        const int titleX = x + panelWidth + inset;
        title->setGeometry(titleX, area.top() + inset, area.right() - titleX - inset + 1,
                           qBound(56, area.width() / 8, 170));
    } else {
        title->setGeometry(area.center().x() - qMin(300, area.width() / 2), area.top() + inset,
                           qMin(600, area.width()), 82);
        devotional->move(area.center().x() - panelWidth / 2,
                          qMax(title->geometry().bottom() + 8, area.center().y() - devotional->height() / 2));
    }
    credit->adjustSize();
    credit->move(area.right() - credit->width() - inset + 1, area.bottom() - credit->height() - inset / 2 + 1);
}

void CourtyardScene::startPresentation() {
    if (firstPresentation) {
        firstPresentation = false;
        if (animate && !reducedMotion && !windowMinimized) beginFade(titleFade, titleOpacity);
    }
    if (pendingExcerpt) fadeExcerpt();
}

void CourtyardScene::finishPresentation() {
    titleFade.stop();
    quoteFade.stop();
    titleOpacity->setEnabled(false);
    if (quoteOpacity) quoteOpacity->setEnabled(false);
    static_cast<CourtyardWordmark *>(title)->glint = -1;
}

void CourtyardScene::fadeExcerpt() {
    if (!isVisible() || !quoteOpacity) { pendingExcerpt = true; return; }
    pendingExcerpt = false;
    if (animate && !reducedMotion && !windowMinimized) beginFade(quoteFade, quoteOpacity);
}

void CourtyardScene::advance() {
    ++tick;
    companions.advance(tick);
    if (!speech.isEmpty() && (--speechRemaining <= 0 || !characters().contains(speaker))) clearSpeech();
    if (buddyShown && pose == Pose::Walking) {
        const auto next = waypoint + (waypoint < destination ? 1 : -1);
        const auto delta = path[next] - feet;
        const auto distance = std::hypot(delta.x(), delta.y());
        if (distance <= 3.5) {
            feet = path[next];
            waypoint = next;
            if (waypoint == destination) {
                pose = waypoint == bench ? Pose::Sitting : Pose::Pause;
                remaining = 12 + int(random() % 21);
            }
        } else {
            facingLeft = delta.x() < 0;
            feet += delta * (3.5 / distance);
        }
    } else if (buddyShown && --remaining <= 0) {
        const auto action = random() % 5;
        remaining = 16 + int(random() % 33);
        if (action <= 1 || waypoint == bench) {
            destination = action == 0 && waypoint != bench ? bench : int(random() % bench);
            pose = destination == waypoint ? Pose::Idle : Pose::Walking;
        } else {
            pose = action == 2 ? Pose::Reading : action == 3 ? Pose::Idle : Pose::Greeting;
            if (pose == Pose::Greeting && speech.isEmpty()) showSpeech("buddy", tr("Study Buddy\nPeace be with you."));
        }
    }
    update();
}

void CourtyardScene::greet(const QString &message) {
    if (!buddyShown) return;
    showSpeech("buddy", message);
    if (pose != Pose::Walking) {
        if (waypoint != bench) pose = Pose::Greeting;
        remaining = qMax(remaining, 44);
    }
    update();
}

QRectF CourtyardScene::artworkBounds() const {
    const auto scale = qMin(width() / 640.0, height() / 360.0);
    const QSizeF size(640 * scale, 360 * scale);
    return QRectF(QPointF((width() - size.width()) / 2, (height() - size.height()) / 2), size);
}

void CourtyardScene::paintScenery(QPainter &p) const {
    // Keep the existing fountain, lantern and glow effects in master coordinates.
    if (!animate || reducedMotion) return;
    constexpr std::array<int, 3> streams{149, 181, 212};
    for (int i = 0; i < int(streams.size()); ++i) {
        p.fillRect(streams[i], 210 + int((tick * 3 + i * 13) % 34), 1, 5, QColor(200,238,255,160));
    }
    const int glow = 18 + int((tick * 7) % 23);
    for (const QPoint &lamp : {QPoint(465,148), QPoint(358,170), QPoint(270,179)}) {
        p.fillRect(QRect(lamp - QPoint(2, 3), QSize(5, 7)), QColor(255,186,76,glow));
    }
    static const QPixmap leaves(":/testament-artwork/welcome/scenery/leaves.png");
    const int leaf = int(tick % 88);
    if (leaf < 70) {
        const int x = 55 + leaf / 2 + qRound(4 * std::sin(leaf / 6.0));
        const int y = 75 + leaf * 2;
        if (leaves.size() == QSize(32,8)) {
            const int frame = (leaf / 3) % 4;
            p.drawPixmap(QRect(x-4,y-4,8,8),leaves,QRect(frame*8,0,8,8));
        } else {
            p.fillRect(x,y,2,2,QColor("#c47330"));
            p.fillRect(x+1,y+2,2,1,QColor("#f2a23c"));
        }
    }
    static const QPixmap birds(":/testament-artwork/welcome/scenery/birds.png");
    const int bird = int(tick % 243);
    if (bird < 28) {
        if (birds.size() == QSize(64,12)) {
            const int x = 326 + bird * 2;
            const int y = 25 + qRound(2 * std::sin(bird / 5.0));
            const int frame = (bird / 2) % 4;
            p.save();
            p.setOpacity(qMin(1.0,qMin(bird+1,28-bird)/4.0));
            p.drawPixmap(QRect(x-8,y-6,16,12),birds,QRect(frame*16,0,16,12));
            p.restore();
        } else {
            const int x = 207 + bird * 2, y = 22 + bird / 5;
            p.setPen(QColor("#3a2930"));
            const int wing = (bird / 2 % 2) ? 2 : -2;
            p.drawLine(x - 3,y + wing,x,y);
            p.drawLine(x,y,x + 3,y + wing);
        }
    }
    QRadialGradient light(QPointF(403,266), 35);
    light.setColorAt(0.0, QColor(255,172,84,8 + int(tick / 4 % 10)));
    light.setColorAt(1.0, QColor(255,172,84,0));
    p.fillRect(368, 258, 70, 16, light);
}

void CourtyardScene::paintBuddy(QPainter &p) const {
    if (!buddyShown) return;
    p.save();
    p.translate(qRound(feet.x()), qRound(feet.y()));
    p.fillRect(-8, -1, 16, 2, QColor(26,17,27,100));
    if (facingLeft) p.scale(-1, 1);
    const bool seated = pose == Pose::Sitting;
    const int gait = pose == Pose::Walking && animate && !reducedMotion ? (tick % 2 ? 2 : -2) : 0;
    const int breath = pose == Pose::Idle && animate && !reducedMotion && tick % 8 < 2 ? 1 : 0;
    p.fillRect(-5 + gait, -7, 4, 7, QColor("#544032"));
    p.fillRect(1 - gait, -7, 4, 7, QColor("#6c5038"));
    p.fillRect(-6 + gait, -2, 5, 2, QColor("#2c2020"));
    p.fillRect(1 - gait, -2, 5, 2, QColor("#2c2020"));
    const auto &sprite = seated ? resting : pose == Pose::Reading ? reading : pose == Pose::Greeting ? greeting : idle;
    if (!sprite.isNull()) p.drawPixmap(QRect(-14, (seated ? -24 : -30) + breath, 28, 24), sprite);
    else p.fillRect(-7, -22, 14, 18, QColor("#8c6040"));
    p.restore();
}

void CourtyardScene::paintEvent(QPaintEvent *) {
    if (!showArtwork) return;
    const auto target = artworkBounds();
    if (target.isEmpty()) return;
    const int requested = qBound(1, qCeil(target.width() * devicePixelRatioF() / 640.0), 3);
    if (raster != requested) {
        raster = requested;
        background.load(QString(":/testament-artwork/welcome/welcome_%1x%2.png").arg(640 * raster).arg(360 * raster));
        if (background.isNull()) background.load(artwork);
    }
    QPainter p(this);
    p.drawPixmap(target, background, QRectF(background.rect()));
    p.save();
    p.setClipRect(target);
    p.translate(target.topLeft());
    p.scale(target.width() / 640.0, target.height() / 360.0);
    p.setRenderHint(QPainter::SmoothPixmapTransform,false);
    if (animate && !reducedMotion) {
        scenery.fill(Qt::transparent);
        QPainter layer(&scenery);
        paintScenery(layer);
        layer.end();
        p.drawPixmap(0, 0, scenery);
    }
    companions.paint(p, tick);
    paintBuddy(p);
    if (!occlusion.isNull()) p.drawPixmap(QRect(0,0,640,360), occlusion);
    p.restore();
    if (speech.isEmpty()) return;
    const auto feetPosition = speaker == "buddy" ? feet : companions.position(speaker);
    const auto anchor = target.topLeft() + feetPosition * (target.width() / 640.0);
    const int bubbleWidth = qMin(245, int(target.width()) - 8);
    if (bubbleWidth < 60) return;
    const auto textRect = p.fontMetrics().boundingRect(QRect(0,0,bubbleWidth - 18,200), Qt::TextWordWrap, speech);
    QRectF bubble(qBound(target.left() + 4, anchor.x() - bubbleWidth / 2, target.right() - bubbleWidth - 4),
                        qMax(target.top() + 4, anchor.y() - textRect.height() - 49), bubbleWidth, textRect.height() + 12);
    if (devotional && bubble.intersects(QRectF(devotional->geometry()))) {
        const auto rightOfPanel = devotional->geometry().right() + 8;
        if (rightOfPanel + bubble.width() < target.right()) bubble.moveLeft(rightOfPanel);
    }
    p.setPen(QColor("#6e5034"));
    p.setBrush(QColor("#f8ebcf"));
    p.drawRect(bubble);
    p.setPen(QColor("#292018"));
    p.drawText(bubble.adjusted(9,6,-9,-6), Qt::TextWordWrap, speech);
}

void CourtyardScene::clearSpeech() {
    speech.clear();
    speaker.clear();
    setAccessibleDescription({});
}

void CourtyardScene::showSpeech(const QString &id, const QString &text) {
    speaker = id;
    speech = text;
    speechRemaining = 80;
    setAccessibleDescription(speech);
    update();
}

QStringList CourtyardScene::characters() const {
    auto ids = companions.visibleIds();
    if (buddyShown) ids.prepend("buddy");
    return ids;
}

void CourtyardScene::interact(const QString &id) {
    if (id.isEmpty()) return;
    focusedCharacter = id;
    if (speaker == id && !speech.isEmpty() && (!animate || reducedMotion)) {
        clearSpeech();
        update();
        return;
    }
    const auto passage = id == "buddy" ? CompanionPassage{"JAS", 1, 5, "James 1:5"} : companions.passage(id);
    const auto name = id == "buddy" ? tr("Study Buddy") : companions.name(id);
    const auto text = scriptureText && passage.chapter > 0 ? scriptureText(passage) : QString{};
    if (text.isEmpty())
        showSpeech(id, tr("%1\n%2 · World English Bible (WEB)\nPassage unavailable in this profile.").arg(name, passage.citation));
    else
        showSpeech(id, tr("%1\n%2\n%3 · World English Bible (WEB)").arg(name, text, passage.citation));
}

void CourtyardScene::mouseReleaseEvent(QMouseEvent *event) {
    const auto target = artworkBounds();
    if (showArtwork && event->button() == Qt::LeftButton && !target.isEmpty()) {
        const auto point = (event->position() - target.topLeft()) * (640.0 / target.width());
        auto id = companions.hit(point);
        if (id.isEmpty() && buddyShown && QRectF(feet.x()-18, feet.y()-34,36,39).contains(point)) id = "buddy";
        if (!id.isEmpty()) { interact(id); return; }
    }
    QWidget::mouseReleaseEvent(event);
}

void CourtyardScene::keyPressEvent(QKeyEvent *event) {
    const auto ids = characters();
    if (!showArtwork || ids.isEmpty()) { QWidget::keyPressEvent(event); return; }
    const auto index = ids.indexOf(focusedCharacter);
    if (event->key() == Qt::Key_Left || event->key() == Qt::Key_Right) {
        const int step = event->key() == Qt::Key_Left ? -1 : 1;
        focusedCharacter = ids.at(index < 0 ? (step < 0 ? ids.size() - 1 : 0) : (index + step + ids.size()) % ids.size());
        const auto name = focusedCharacter == "buddy" ? tr("Study Buddy") : companions.name(focusedCharacter);
        setAccessibleDescription(tr("%1 selected. Press Enter to read Scripture.").arg(name));
        event->accept();
    } else if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Space) {
        interact(index < 0 ? ids.constFirst() : focusedCharacter);
        event->accept();
    } else if (event->key() == Qt::Key_Escape) {
        clearSpeech();
        update();
        event->accept();
    } else QWidget::keyPressEvent(event);
}
