#pragma once
#include <functional>
class QWidget;
class QString;
class QByteArray;
using QueueXmppAttachment = std::function<bool(const QString &,const QByteArray &)>;
QWidget *createXmppWorkspace(QWidget *parent, std::function<void()> incoming, QueueXmppAttachment queue = {});
