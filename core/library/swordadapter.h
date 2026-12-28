#pragma once
#include <QString>
#include <functional>
#include <QStringList>

struct SwordResult {
    QString text, error;
    QStringList modules;
};
SwordResult inspectSword(const QString &root, const QString &module = {}, const QString &reference = {});
SwordResult searchSword(const QString &root, const QString &module, const QString &query,
                        const std::function<bool(int)> &progress = {});
