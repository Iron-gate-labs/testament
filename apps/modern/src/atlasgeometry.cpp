#include "atlasgeometry.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cmath>

QPainterPath readAtlasGeometry(const QString &path, bool polygons) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size()>1500000) return {};
    const auto root=QJsonDocument::fromJson(file.read(1500001)).object();
    if (root.value("type")!="FeatureCollection") return {};
    QPainterPath result;
    result.setFillRule(Qt::OddEvenFill);
    qsizetype vertices=0;
    for (const auto &feature : root.value("features").toArray()) {
        const auto geometry=feature.toObject().value("geometry").toObject();
        if (geometry.value("type")!=(polygons ? "Polygon" : "LineString")) return {};
        const auto coordinates=geometry.value("coordinates").toArray();
        const QJsonArray lines=polygons ? coordinates : QJsonArray{coordinates};
        if (lines.isEmpty()) return {};
        for (const auto &part : lines) {
            const auto points=part.toArray();
            if (points.size()<(polygons ? 4 : 2) || (vertices+=points.size())>40000 ||
                (polygons && points.first()!=points.last())) return {};
            for (int i=0;i<points.size();++i) {
                const auto point=points.at(i).toArray();
                if (point.size()!=2 || !point.at(0).isDouble() || !point.at(1).isDouble()) return {};
                const auto x=point.at(0).toDouble(), y=point.at(1).toDouble();
                if (!std::isfinite(x) || !std::isfinite(y) || std::abs(x)>180 || std::abs(y)>90) return {};
                if (!i) result.moveTo(x,-y); else result.lineTo(x,-y);
            }
            if (polygons) result.closeSubpath();
        }
    }
    return result;
}
