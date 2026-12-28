#pragma once
#include <QList>
#include <QString>

struct AtlasPlace {
    QString id, name, alternate, certainty, coordinates, note;
    double latitude = 0, longitude = 0;
    bool hasPoint = false;
};

struct AtlasReference {
    QString label, book;
    int chapter = 0;
    QString firstVerse;
};

struct GazetteerResult {
    QList<AtlasPlace> places;
    QString source, version, url, license, error;
};

GazetteerResult findPlaces(const QString &database, const QString &query = {},
                           const QString &book = {}, int chapter = 0);
QList<AtlasReference> placeReferences(const QString &database, const QString &place);

struct JourneyStop {
    AtlasPlace place;
    AtlasReference evidence;
    QString role;
};
QList<JourneyStop> journeyToRome(const QString &database);

QList<JourneyStop> atlasJourney(const QString &database, const QString &id);
