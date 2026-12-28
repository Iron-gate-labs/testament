#pragma once

#include <QString>

struct AtlasSummary {
    int places = 0;
    QString error;
};

AtlasSummary inspectAtlas(const QString &path);
