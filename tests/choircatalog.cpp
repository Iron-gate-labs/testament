#include "mediaworkspace.h"
#include "scriptureengine.h"
#include <QApplication>
#include <QComboBox>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLineEdit>
#include <QListWidget>
#include <QSettings>
#include <QTemporaryDir>
#include <iostream>

int main(int argc,char **argv)
{
    QApplication app(argc,argv);
    QTemporaryDir root;
    if (!root.isValid()) return 1;
    app.setOrganizationName("Testament tests");
    app.setApplicationName("Choir catalog");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,root.path());
    ScriptureEngine engine;
    const auto audioPath=root.filePath("Offline fixture.wav");
    QFile file(audioPath);
    if (!file.open(QIODevice::WriteOnly) || file.write("synthetic catalog sample")<1) return 2;
    file.close();
    const auto id=inspectLocalMedia(audioPath).id;
    {
        MediaWorkspace media(engine,nullptr);
        if (!media.importFile(audioPath,"local fixture") ||
            !media.importFile(audioPath,"ignored duplicate") ||
            !media.openItem(id+"@9000") || media.playback().state()!=MediaPlayer::State::Stopped) return 3;
        QSettings().setValue("media/playlists",QVariantMap{{"Preserved",QStringList{id,"missing-entry"}}});
    }
    if (!QFile::remove(audioPath)) return 4;
    {
        MediaWorkspace media(engine,nullptr);
        if (!media.openItem(id+"@9000") || media.playback().state()!=MediaPlayer::State::Stopped) return 5;
        bool subscription=false,playlist=false;
        for (auto *box : media.findChildren<QComboBox *>()) {
            if (box->accessibleName()=="Podcast directory")
                subscription=box->count()>=2 && box->currentIndex()==-1;
            if (box->accessibleName()=="Personal playlist")
                playlist=box->findText("Preserved")>=0;
        }
        if (!subscription || !playlist) return 6;
    }
    QSettings().remove("media/playlists");
    for (int count : {100,1000,10000}) {
        QJsonArray entries;
        for (int i=0;i<count;++i)
            entries.append(QJsonObject{{"id",QString::number(i)},{"title","Synthetic track "+QString::number(i)},
                                       {"path",root.filePath(QString("%1.wav").arg(i))}});
        QSettings().setValue("media/catalog",QJsonDocument(entries).toJson(QJsonDocument::Compact));
        QElapsedTimer timer;
        timer.start();
        MediaWorkspace media(engine,nullptr);
        const auto openMs=timer.nsecsElapsed()/1000000.0;
        QListWidget *catalog=nullptr;
        QLineEdit *search=nullptr;
        for (auto *list : media.findChildren<QListWidget *>())
            if (list->accessibleName()=="Local media catalog") catalog=list;
        for (auto *input : media.findChildren<QLineEdit *>())
            if (input->placeholderText().startsWith("Search local files")) search=input;
        if (!catalog || catalog->count()!=count || !search) return 7;
        timer.restart();
        search->setText(QString("Synthetic track %1").arg(count-1));
        int visible=0;
        for (int i=0;i<count;++i) if (!catalog->item(i)->isHidden()) ++visible;
        if (visible!=1) return 8;
        std::cout<<count<<" catalog entries: open "<<openMs<<" ms, filter "<<timer.nsecsElapsed()/1000000.0<<" ms\n";
    }
    return 0;
}
