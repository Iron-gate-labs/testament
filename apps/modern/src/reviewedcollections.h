#pragma once

#include <QString>
#include <functional>

class QWidget;

// Only packages with these embedded identities can be placed in the managed store.
QString managedCollectionPath(const QString &id);
QString managedScriptureDatabase(const QString &baseline, QString &error);
void manageReviewedCollections(QWidget *parent, const std::function<void(const QString &)> &open,
                               const std::function<void()> &scriptureChanged = {});
