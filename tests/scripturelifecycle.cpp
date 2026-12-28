#include "mainwindow.h"
#include "downloadsworkspace.h"
#include "libraryworkspace.h"
#include <QMessageBox>
#include <QTimer>
#include <QAbstractButton>
#include "personalstore.h"
#include "scriptureinstall.h"
#include "studyworkspace.h"
#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QFileInfo>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTextBrowser>

int main(int argc,char **argv)
{
    QApplication app(argc,argv);
    if (argc!=3) return 1;
    QTemporaryDir profile;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,profile.path());
    app.setOrganizationName("Testament tests");
    app.setApplicationName("Scripture lifecycle");
    const auto baseline=QString::fromLocal8Bit(argv[1]);
    const auto snapshot=QFileInfo(QSettings().fileName()).absolutePath()+"/scripture/"+scriptureSnapshotName(baseline);
    const auto personal=profile.filePath("personal.sqlite");
    qputenv("TESTAMENT_SCRIPTURE_DB",baseline.toUtf8());
    qputenv("TESTAMENT_PERSONAL_DB",personal.toUtf8());
    qputenv("TESTAMENT_MODULE_DIR",profile.filePath("modules").toUtf8());
    qputenv("TESTAMENT_CONNECTIONS_DB",profile.filePath("connections.sqlite").toUtf8());
    qputenv("TESTAMENT_ATLAS_DB",profile.filePath("atlas.sqlite").toUtf8());
    const auto accept=[](QWidget &window) {
        QTimer::singleShot(0,&window,[] {
            if (auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                if (auto *yes=box->button(QMessageBox::Yes)) yes->click();
        });
    };
    {
        MainWindow window;
        window.show();
        auto *downloads=dynamic_cast<DownloadsWorkspace *>(window.findChild<QWidget *>("downloadsWorkspace"));
        QComboBox *primary=nullptr,*search=nullptr;
        for (auto *box : window.findChildren<QComboBox *>()) {
            if (box->accessibleName()=="Primary translation") primary=box;
            if (box->accessibleName()=="Translation filter") search=box;
        }
        if (!downloads || !primary || !search || primary->findData("spaRV1909")>=0) return 2;
        const auto previous=primary->currentData();
        TransferJob job;
        job.digest=reviewedScriptureDigest();
        accept(window);
        if (!downloads->importResource(QString::fromLocal8Bit(argv[2]),"ZIP",job) ||
            primary->findData("spaRV1909")<0 || search->findData("spaRV1909")<0 ||
            primary->currentData()!=previous) return 12;
    }
    const StudyPassage passage{"spaRV1909","GEN",1,"1"};
    {
        PersonalStore store;
        if (!store.open(personal) || !store.save({0,"bookmark",passage,{}})) return 3;
    }
    for (int step : {0,1,2}) {
        const bool available=step!=1;
        MainWindow window;
        window.show();
        app.processEvents();
        StudyWorkspace *study=nullptr;
        LibraryWorkspace *library=nullptr;
        for (auto *widget : window.findChildren<QWidget *>()) {
            if (auto *page=dynamic_cast<StudyWorkspace *>(widget)) study=page;
            if (auto *page=dynamic_cast<LibraryWorkspace *>(widget)) library=page;
        }
        QComboBox *primary=nullptr,*secondary=nullptr;
        for (auto *box : window.findChildren<QComboBox *>()) {
            if (box->accessibleName()=="Primary translation") primary=box;
            if (box->accessibleName()=="Right translation") secondary=box;
        }
        if (!study || !library || !primary || !secondary || (primary->findData("spaRV1909")>=0)!=available) return 4;
        PersonalStore store;
        if (!store.open(personal)) return 5;
        const auto entries=store.entries("bookmark");
        if (entries.size()!=1 || entries.first().passage.translation!="spaRV1909") return 6;
        study->openPassage(entries.first().passage);
        if (!available) {
            if (!window.statusBar()->currentMessage().contains("edition is unavailable") ||
                primary->currentData()=="spaRV1909") return 7;
            accept(window);
            library->manageScripture();
            if (!QFileInfo::exists(snapshot) || primary->findData("spaRV1909")<0) return 13;
            continue;
        }
        if (primary->currentData()!="spaRV1909" || secondary->findData("engwebp")<0) return 8;
        auto *toggle=window.findChild<QPushButton *>("parallelReadingToggle");
        if (!toggle) return 9;
        if (!toggle->isChecked()) toggle->click();
        secondary->setCurrentIndex(secondary->findData("engwebp"));
        app.processEvents();
        bool spanish=false,english=false;
        for (auto *browser : window.findChildren<QTextBrowser *>()) if (browser->isVisible()) {
            spanish|=browser->toPlainText().contains("crió Dios");
            english|=browser->toPlainText().contains("In the beginning");
        }
        if (!spanish || !english) return 10;
        if (step==0) {
            accept(window);
            library->manageScripture();
            if (!QFileInfo::exists(snapshot+".archived") || primary->findData("spaRV1909")>=0) return 11;
            study->openPassage(entries.first().passage);
            if (!window.statusBar()->currentMessage().contains("edition is unavailable")) return 14;
        }
    }
    return 0;
}
