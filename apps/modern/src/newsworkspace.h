#pragma once

#include "nntpclient.h"
#include "newsattachment.h"
#include "scriptureengine.h"
#include <QWidget>
#include <functional>

class NewsWorkspace : public QWidget {
public:
    NewsWorkspace(ScriptureEngine &engine, QWidget *parent);
    std::function<void(const QString &,const ScriptureReference &)> openPassage;
    std::function<void(const ScriptureReference &)> openConnections;
    std::function<void(const ScriptureReference &,const QString &,const QString &)> saveQuotation;
    std::function<bool(const QString &,int,const QString &,const QString &,const QString &,int)> queueNewsArticle;
    std::function<bool(const QString &,const NewsAttachment &)> queueAttachment;
private:
    NntpClient client;
};
