#pragma once

#include <QList>
#include <QHash>
#include <QColor>
#include <QPixmap>
#include <QPointF>
#include <QStringList>
#include <random>

struct CompanionPassage {
    QString book;
    int chapter = 0, verse = 0;
    QString citation;
};

class CourtyardCompanions {
public:
    CourtyardCompanions();
    void configure(const QStringList &hidden);
    void settleStatic();
    void advance(quint32 tick);
    void paint(QPainter &painter, quint32 tick) const;
    QStringList visibleIds() const;
    QPointF position(const QString &id) const;
    QString hit(const QPointF &point) const;
    QString name(const QString &id) const;
    CompanionPassage passage(const QString &id);

private:
    struct Clip { int row, frames; };
    enum class Phase { Absent, Arriving, Activity, Departing };
    struct Actor {
        QString id, name, activity;
        QColor robe;
        QPixmap sheet;
        QHash<int,int> sheetFrames;
        QList<CompanionPassage> passages;
        int nextPassage = 0;
        int delay = 0;
        int visit = 0;
        QPointF feet, entrance, station;
        bool left = false;
        Phase phase = Phase::Absent;
        std::mt19937 rng;
    };

    void advanceActor(Actor &actor);
    void paintTemporary(QPainter &painter, const Actor &actor, const QString &clip, int frame) const;
    QList<Actor> actors;
    QHash<QString, Clip> clips;
    QStringList hidden;
    QSize cell;
    QPoint anchor;
};
