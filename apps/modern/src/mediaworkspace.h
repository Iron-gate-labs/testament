#pragma once
#include "personalstore.h"
#include "mediaplayer.h"
#include <QWidget>
#include <QJsonObject>
#include <functional>

class ScriptureEngine;
class FeedWorkspace;
class QListWidget;
class QLabel;
class QPushButton;
class QComboBox;
class QLineEdit;
class QTabWidget;
class QSplitter;
class QTimer;
class QUrl;

class MediaWorkspace : public QWidget {
public:
    explicit MediaWorkspace(ScriptureEngine &engine,QWidget *parent);
    bool importFile(const QString &path,const QString &source,const QString &digest={});
    void stopPlayback();
    ~MediaWorkspace() override;
    bool openItem(const QString &id);
    bool playChapter(const StudyPassage &passage);
    std::function<void(const ResearchReference &)> saveResearch;
    std::function<void(const StudyPassage &)> openPassage;
    std::function<StudyPassage()> currentPassage;
    std::function<void(const QUrl &)> queueEnclosure;
    std::function<void(const QUrl &, const QString &, qint64)> queueReviewedMedia;
    MediaPlayer &playback() { return player; }
    QString nowPlaying() const { return activeTitle; }
    void togglePlayback();
protected:
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
private:
    QSplitter *splitter;
    QTimer *frameTimer;
    QListWidget *queueView;
    void updateQueueView();
    void updateVideoPresentation();
    QTabWidget *tabs;
    QListWidget *audio, *video, *tracks;
    QComboBox *playlist, *mode;
    QLineEdit *search;
    QLabel *detail;
    MediaPlayer player;
    QHash<QString,QJsonObject> items;
    QString activeId, activeTitle;
    QStringList activeQueue;
    int activeQueueRow = -1;
    bool autoAdvance=false;
    qint64 resumeAt=0;
    QString savedReferenceId;
    qint64 savedReferencePosition=0;
    QListWidget *currentList() const;
    QString selectedId() const;
    void refresh();
    void refreshTracks();
    void importPlaylist();
    void exportPlaylist();
    void addFiles(const QStringList &paths);
    void playSelection();
    void playId(const QString &id, int queueRow = -1);
    void step(int direction,bool automatic=false);
    void rememberPosition();
};
