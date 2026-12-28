#pragma once
#include "personalstore.h"
#include "scriptureexcerpts.h"
#include <QWidget>
#include <functional>

class ExcerptsWorkspace : public QWidget {
public:
    ExcerptsWorkspace(ScriptureEngine &engine, const QString &path, bool genealogy, QWidget *parent);
    std::function<void(const QString &, const ScriptureReference &)> openScripture;
    std::function<void(const ResearchReference &)> saveResearch;
    std::function<void(const ScriptureReference &)> openPlaces;
    std::function<QString(const QString &, const QString &, int)> firstRecord = [](const QString &, const QString &, int) { return QString{}; };
    std::function<bool(const QString &)> openRecord = [](const QString &) { return false; };
};
