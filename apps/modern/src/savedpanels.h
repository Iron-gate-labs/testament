#pragma once
#include <QString>
#include <functional>
class QWidget;
QWidget *createSavedPanels(const QString &group, const QString &noun, QWidget *parent,
                          const std::function<QWidget *(const QString &, QWidget *)> &factory);
