#pragma once
#include <QByteArray>

class QWidget;

bool mailKeyringAvailable();
QByteArray readMailPassword(QWidget *parent, const QByteArray &identity);
bool saveMailPassword(QWidget *parent, const QByteArray &identity, const QByteArray &password);
