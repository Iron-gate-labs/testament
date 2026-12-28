#include "courtyardcompanions.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <cmath>

namespace {
constexpr auto prefix = ":/testament-artwork/welcome/";
}

CourtyardCompanions::CourtyardCompanions() {
    QFile manifest(QString(prefix) + "companions.json");
    if (!manifest.open(QIODevice::ReadOnly)) return;
    const auto data = QJsonDocument::fromJson(manifest.readAll()).object();
    cell = QSize(data.value("frameWidth").toInt(), data.value("frameHeight").toInt());
    const auto columns = data.value("columns").toInt();
    const auto rows = data.value("rows").toInt();
    const auto base = data.value("anchor").toArray();
    if (cell != QSize(32, 40) || columns != 4 || rows != 7 || base.size() != 2) return;
    anchor = QPoint(base[0].toInt(), base[1].toInt());
    const auto animations = data.value("clips").toObject();
    for (auto i = animations.begin(); i != animations.end(); ++i) {
        const auto clip = i.value().toArray();
        if (clip.size() != 2) continue;
        const int row = clip[0].toInt(-1), frames = clip[1].toInt();
        if (row >= 0 && row < rows && frames >= 1 && frames <= columns) clips.insert(i.key(), {row, frames});
    }

    QFile countsFile(QString(prefix) + "companions/frame-counts.json");
    const auto counts = countsFile.open(QIODevice::ReadOnly) ?
        QJsonDocument::fromJson(countsFile.readAll()).object() : QJsonObject{};
    for (const auto &value : data.value("companions").toArray()) {
        const auto entry = value.toObject();
        Actor actor;
        actor.id = entry.value("id").toString();
        actor.name = entry.value("name").toString();
        actor.activity = entry.value("activity").toString();
        actor.robe = QColor(entry.value("robe").toString());
        actor.sheet.load(QString(prefix) + "companions/" + entry.value("sheet").toString());
        if (actor.sheet.size() != QSize(columns * cell.width(), rows * cell.height())) actor.sheet = {};
        const auto authored = counts.value(actor.id).toObject();
        for (auto row = authored.begin(); row != authored.end(); ++row) {
            bool numeric = false;
            const int index = row.key().toInt(&numeric);
            const int frames = row.value().toInt();
            if (numeric && index >= 0 && index < rows && frames >= 1 && frames <= columns)
                actor.sheetFrames.insert(index,frames);
        }
        if (!actor.sheetFrames.contains(0)) actor.sheet = {};
        for (const auto &item : entry.value("passages").toArray()) {
            const auto ref = item.toArray();
            if (ref.size() == 4)
                actor.passages.append({ref[0].toString(), ref[1].toInt(), ref[2].toInt(), ref[3].toString()});
        }
        const auto index = actors.size();
        // Each pair shares a route and takes turns. Both routes stay east of the fountain and flowerbeds.
        const bool south = actor.id == "david" || actor.id == "paul";
        actor.entrance = south ? QPointF(555, 312) : QPointF(607, 269);
        actor.station = south ? QPointF(525, 316) : QPointF(526, 260);
        actor.feet = actor.entrance;
        actor.delay = index == 0 ? 0 : index == 1 ? 25 : 120 + int(index) * 15;
        actor.rng.seed(0x434f5552 + unsigned(index));
        actors.append(std::move(actor));
    }
    // One companion is already settled when the operator arrives, including in reduced-motion mode.
    if (!actors.isEmpty()) {
        auto &first = actors.front();
        first.phase = Phase::Activity;
        first.feet = first.station;
        first.delay = 135;
    }
}

void CourtyardCompanions::configure(const QStringList &excluded) {
    hidden = excluded;
    for (auto &actor : actors) {
        if (!hidden.contains(actor.id)) continue;
        actor.phase = Phase::Absent;
        actor.feet = actor.entrance;
        actor.delay = 0;
    }
    if (visibleIds().isEmpty()) {
        for (auto &actor : actors) {
            if (hidden.contains(actor.id)) continue;
            actor.phase = Phase::Activity;
            actor.feet = actor.station;
            actor.delay = 135;
            break;
        }
    }
}

void CourtyardCompanions::settleStatic() {
    QList<QPointF> occupied;
    for (auto &actor : actors) {
        if (hidden.contains(actor.id)) {
            actor.phase = Phase::Absent;
            actor.feet = actor.entrance;
            continue;
        }
        if (actor.phase != Phase::Absent) occupied.append(actor.entrance);
    }
    for (auto &actor : actors) {
        if (hidden.contains(actor.id) || actor.phase != Phase::Absent) continue;
        if (occupied.contains(actor.entrance)) continue;
        actor.phase = Phase::Activity;
        actor.feet = actor.station;
        actor.delay = 135;
        occupied.append(actor.entrance);
    }
}

void CourtyardCompanions::advanceActor(Actor &actor) {
    if (actor.phase == Phase::Activity) {
        if (--actor.delay <= 0) actor.phase = Phase::Departing;
        return;
    }
    const bool arriving = actor.phase == Phase::Arriving;
    const auto target = arriving ? actor.station : actor.entrance;
    const auto delta = target - actor.feet;
    const auto distance = std::hypot(delta.x(), delta.y());
    actor.left = delta.x() < 0;
    if (distance > 2.25) {
        actor.feet += delta * (2.25 / distance);
        return;
    }
    actor.feet = target;
    ++actor.visit;
    actor.phase = arriving ? Phase::Activity : Phase::Absent;
    actor.delay = arriving ? 100 + int(actor.rng() % 110) : 50 + int(actor.rng() % 70);
}

void CourtyardCompanions::advance(quint32) {
    for (auto &actor : actors) {
        if (hidden.contains(actor.id)) continue;
        if (actor.phase != Phase::Absent) {
            advanceActor(actor);
            continue;
        }
        if (actor.delay > 0) { --actor.delay; continue; }
        bool laneOccupied = false;
        for (const auto &other : actors)
            if (other.entrance == actor.entrance && other.phase != Phase::Absent) laneOccupied = true;
        if (!laneOccupied) actor.phase = Phase::Arriving;
    }
}

QStringList CourtyardCompanions::visibleIds() const {
    QStringList result;
    for (const auto &actor : actors)
        if (actor.phase != Phase::Absent) result.append(actor.id);
    return result;
}

QPointF CourtyardCompanions::position(const QString &id) const {
    for (const auto &actor : actors) if (actor.id == id) return actor.feet;
    return {};
}

QString CourtyardCompanions::hit(const QPointF &point) const {
    for (const auto &actor : actors) {
        if (actor.phase == Phase::Absent) continue;
        if (QRectF(actor.feet - QPointF(15, 35), QSizeF(30, 38)).contains(point)) return actor.id;
    }
    return {};
}

QString CourtyardCompanions::name(const QString &id) const {
    for (const auto &actor : actors) if (actor.id == id) return actor.name;
    return {};
}

CompanionPassage CourtyardCompanions::passage(const QString &id) {
    for (auto &actor : actors) {
        if (actor.id != id || actor.passages.isEmpty()) continue;
        const auto result = actor.passages.at(actor.nextPassage);
        actor.nextPassage = (actor.nextPassage + 1) % actor.passages.size();
        return result;
    }
    return {};
}

void CourtyardCompanions::paintTemporary(QPainter &p, const Actor &actor, const QString &clip, int frame) const {
    const bool seated = clip == "sit" || clip == "playLyre" || clip == "read" || clip == "write";
    const bool walk = clip.startsWith("walk");
    const int stride = walk ? (frame % 2 ? 2 : -2) : 0;
    const int drop = seated ? 5 : 0;
    const QColor skin("#cf9b71"), shade("#33231c"), hair(actor.id == "moses" ? "#d3c6b0" : "#594337");
    if (actor.left) p.scale(-1, 1);
    p.fillRect(-8,-1,16,2,QColor(33,22,32,90));
    p.fillRect(-6 + stride,-5,5,5,shade);
    p.fillRect(2 - stride,-5,5,5,shade);
    p.fillRect(-8,-20 + drop,16,15-drop,actor.robe);
    p.fillRect(-7,-19 + drop,6,12-drop,actor.robe.lighter(125));
    p.fillRect(-6,-29 + drop,13,11,skin);
    p.fillRect(-7,-30 + drop,14,4,hair);
    p.fillRect(-7,-26 + drop,3,8,hair);
    p.fillRect(4,-22 + drop,3,5,hair);
    p.fillRect(3,-25 + drop,2,1,shade);
    if (actor.id == "moses") {
        p.fillRect(10,-27,2,27,QColor("#70492b"));
        p.fillRect(9,-29,4,2,QColor("#ba8750"));
    } else if (clip == "playLyre") {
        p.fillRect(3,-17,9,2,QColor("#e8b769"));
        p.fillRect(4,-16,2,7,QColor("#a76d33"));
        p.fillRect(10,-16,2,7,QColor("#a76d33"));
        p.fillRect(6 + frame % 3,-15,1,5,QColor("#e8b769"));
        p.fillRect(5,-10,6,2,QColor("#cb8640"));
    } else if (clip == "write" || clip == "read") {
        p.fillRect(0,-13,12,5,QColor("#e5c48b"));
        p.fillRect(5,-13,1,5,QColor("#a47c4a"));
        if (clip == "write") p.fillRect(5 + frame % 3,-16,1,5,shade);
    }
}

void CourtyardCompanions::paint(QPainter &p, quint32 tick) const {
    for (const auto &actor : actors) {
        if (actor.phase == Phase::Absent) continue;
        const bool moving = actor.phase == Phase::Arriving || actor.phase == Phase::Departing;
        QString clip = actor.activity;
        if (moving) clip = actor.left ? "walkLeft" : "walkRight";
        else if (actor.visit != 0 && actor.delay > 130) clip = "idle";
        else if (actor.id == "paul" && actor.visit % 4 == 1) clip = "read";
        auto definition = clips.value(clip,{0,1});
        if (!actor.sheet.isNull()) {
            if (!actor.sheetFrames.contains(definition.row)) {
                clip = "idle";
                definition = clips.value(clip,{0,1});
            }
            definition.frames = actor.sheetFrames.value(definition.row,1);
        }
        const int frame = int((tick / (moving ? 2 : 5)) % unsigned(definition.frames));
        p.save();
        p.translate(qRound(actor.feet.x()), qRound(actor.feet.y()));
        const auto separation = std::hypot(actor.feet.x() - actor.entrance.x(), actor.feet.y() - actor.entrance.y());
        if (moving) p.setOpacity(qBound(0.23, separation / 17.0, 1.0));
        if (actor.sheet.isNull()) paintTemporary(p,actor,clip,frame);
        else {
            p.fillRect(-7,-1,14,2,QColor(33,22,32,70));
            if (clip == "idle" && actor.left) p.scale(-1,1);
            p.drawPixmap(QRect(-anchor,cell),actor.sheet,
                         QRect(QPoint(frame * cell.width(),definition.row * cell.height()),cell));
        }
        p.restore();
    }
}
