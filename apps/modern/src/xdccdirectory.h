#pragma once

#include <QString>

class QWidget;

struct XdccPack {
    int number = 0;
    QString filename;
};

void editXdccBots(QWidget *parent, const QString &network);
QString chooseXdccBot(QWidget *parent, const QString &network);
XdccPack chooseXdccPack(QWidget *parent);
