#pragma once

#include "courtyardcompanions.h"
#include <QPixmap>
#include <QTimer>
#include <QWidget>
#include <QVariantAnimation>
#include <random>
#include <functional>

class QLabel;
class QGraphicsOpacityEffect;
class WordsOfJesus;

class CourtyardScene final : public QWidget {
    Q_OBJECT
public:
    static constexpr auto artwork = ":/testament-artwork/welcome/welcome_640x360.png";
    explicit CourtyardScene(QWidget *parent = nullptr);
    void configure(bool animated, bool reduced, bool buddyVisible, bool minimized,
                   const QStringList &hiddenCompanions = {});
    void greet(const QString &message);
    void setDevotional(WordsOfJesus *panel);
    void setArtworkVisible(bool visible);
    bool artworkVisible() const { return showArtwork; }
    void setTitleShimmer(bool enabled) { shimmerEnabled = enabled; }
    void refreshPresentation();
    bool running() const { return timer.isActive(); }
    quint32 animationTick() const { return tick; }
    QPointF buddyPosition() const { return feet; }

    QStringList visibleCompanions() const { return companions.visibleIds(); }
    QPointF companionPosition(const QString &id) const { return companions.position(id); }
    std::function<QString(const CompanionPassage &)> scriptureText;

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private slots:
    void advance();

private:
    enum class Pose { Idle, Walking, Pause, Reading, Sitting, Greeting };
    void updateClock();
    void positionOverlays();
    void startPresentation();
    void finishPresentation();
    void fadeExcerpt();
    QRectF artworkBounds() const;
    void paintScenery(QPainter &painter) const;
    void paintBuddy(QPainter &painter) const;
    void interact(const QString &id);
    void clearSpeech();
    void showSpeech(const QString &id, const QString &text);
    QStringList characters() const;

    QTimer timer;
    QLabel *title = nullptr, *credit = nullptr;
    WordsOfJesus *devotional = nullptr;
    QGraphicsOpacityEffect *titleOpacity = nullptr, *quoteOpacity = nullptr;
    QVariantAnimation titleFade, quoteFade;
    bool showArtwork = true, shimmerEnabled = false, firstPresentation = true, pendingExcerpt = true;
    QPixmap background, occlusion, idle, reading, resting, greeting;
    QPixmap scenery{640,360};
    int raster = 0;
    bool animate = true, reducedMotion = false, buddyShown = true, windowMinimized = false;
    bool facingLeft = false;
    quint32 tick = 0;
    int waypoint = 0, destination = 0, remaining = 16;
    QPointF feet{392, 286};
    Pose pose = Pose::Idle;
    CourtyardCompanions companions;
    QStringList hiddenCompanions;
    QString speech, speaker, focusedCharacter;
    int speechRemaining = 0;
    std::mt19937 random{0x54455354};
};
