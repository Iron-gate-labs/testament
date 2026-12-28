#pragma once
#include <QJsonArray>
#include <QJsonObject>

class QWidget;

void showCommunityDirectory(QWidget *parent);
QJsonArray communityEntries(const QString &protocol);
QByteArray exportCommunityDirectory();
bool importCommunityDirectory(const QByteArray &data);
QJsonObject communityEntry(const QString &id);
// Empty when the entry can be offered for an explicit connection; otherwise the reason it cannot.
QString communityConnectability(const QJsonObject &entry);
bool communityEntryConnectable(const QJsonObject &entry);
QString communityStatusLabel(const QString &status);
