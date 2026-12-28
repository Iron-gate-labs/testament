#pragma once
#include <QString>
#include <functional>
class QWidget;
QWidget *createRecoveryWorkspace(const QString &root, QWidget *parent, std::function<QString()> selectedJob, std::function<QString(const QString &)> destination);
