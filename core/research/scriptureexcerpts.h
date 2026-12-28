#pragma once
#include "scriptureengine.h"

struct TextualLineage {
    QString parentId, parent, childId, child;
    ScriptureReference reference;
    QString evidence;
};

struct LineageAccount {
    QString id, title;
    QList<TextualLineage> edges;
};

struct NarrativeEvent {
    QString id, era, title;
    ScriptureReference reference;
    QString evidence;
};

struct ScriptureExcerpts {
    QList<LineageAccount> lineages;
    QList<NarrativeEvent> events;
    QString edition, error;
};

ScriptureExcerpts loadScriptureExcerpts(const QString &path, ScriptureEngine &engine);
