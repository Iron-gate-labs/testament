#pragma once
#include "personalstore.h"
#include <QWidget>
#include <QString>
#include <functional>

class LexiconWorkspace : public QWidget {
public:
    LexiconWorkspace(const QString &database, QWidget *parent);
    std::function<void(const ResearchReference &)> saveResearch;
    std::function<bool(const QString &)> openEntry;
    std::function<void(const QString &,const QString &)> searchEntries;
};
