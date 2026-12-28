#pragma once
#include "resourcecatalog.h"
#include <functional>
#include <QHash>
class QWidget;

void showResourceCatalogs(QWidget *parent, const QString &reviewedPath,const QHash<QString,QString> &installed,
    const std::function<void(const QUrl &,const QString &,qint64)> &queue);


QWidget *createResourceCatalog(QWidget *parent, const QString &reviewedPath,
    const std::function<QHash<QString,QString>()> &installed,
    const std::function<void(const QUrl &,const QString &,qint64)> &queue,
    bool updatesOnly = false, const std::function<void()> &close = {});
