#include "mediaprobe.h"
#include <QProgressDialog>
#include "mediaworkspace.h"
#include "mediacontrols.h"
#include "feedworkspace.h"
#include <QCheckBox>
#include <QDialog>
#include <QHideEvent>
#include <QMouseEvent>
#include <functional>
#include <QPainter>
#include <QResizeEvent>
#include <QShowEvent>
#include <QShortcut>
#include <QSplitter>
#include <QComboBox>
#include <QDesktopServices>
#include <QDirIterator>
#include <QFileDialog>
#include <QFile>
#include <QSaveFile>
#include <QStringDecoder>
#include <QUrl>
#include <QFileInfo>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QRandomGenerator>
#include <QSettings>
#include <QSet>
#include <QSignalBlocker>
#include <QSlider>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QUuid>
#include <QVBoxLayout>

namespace {
class VideoSurface final : public QWidget {
public:
    VideoSurface() {
        setObjectName("embeddedMediaSurface");
        setAccessibleName("Video preview");
        setAccessibleDescription("Press F or double-click to toggle fullscreen.");
        setFocusPolicy(Qt::StrongFocus);
        setMinimumSize(120,90);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    }
    void setFrame(MediaPlayer::VideoFrame frame) {
        if (frame.pixels.isEmpty()) image={};
        else {
            auto *bytes=new QByteArray(std::move(frame.pixels));
            image=QImage(reinterpret_cast<const uchar *>(bytes->constData()),frame.width,frame.height,
                         frame.stride,QImage::Format_RGB32,[](void *data){delete static_cast<QByteArray *>(data);},bytes);
        }
        update();
    }
    bool hasFrame() const { return !image.isNull(); }
    std::function<void()> toggleFullscreen;
private:
    void mouseDoubleClickEvent(QMouseEvent *event) override {
        if (event->button()==Qt::LeftButton && toggleFullscreen) {
            toggleFullscreen();
            event->accept();
            return;
        }
        QWidget::mouseDoubleClickEvent(event);
    }
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.fillRect(rect(),QColor("#131519"));
        if (image.isNull()) {
            painter.setPen(QColor("#e8bf69"));
            painter.drawText(rect(),Qt::AlignCenter,"Testament");
            return;
        }
        const auto display=image.size().scaled(size(),Qt::KeepAspectRatio);
        const QRect target(QPoint((width()-display.width())/2,(height()-display.height())/2),display);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(target,image);
    }
    QImage image;
};

QJsonArray catalog()
{
    return QJsonDocument::fromJson(QSettings().value("media/catalog").toByteArray()).array();
}
void storeCatalog(const QJsonArray &rows)
{
    QSettings().setValue("media/catalog",QJsonDocument(rows).toJson(QJsonDocument::Compact));
}
QVariantMap playlists() { return QSettings().value("media/playlists").toMap(); }
bool isVideo(const QString &path)
{
    return QStringList{"mp4","mkv","webm","mov","avi","ogv","mpeg","mpg"}.contains(QFileInfo(path).suffix().toLower());
}
QString clockText(qint64 ms)
{
    const auto s=ms/1000;
    return QString("%1:%2").arg(s/60).arg(s%60,2,10,QChar('0'));
}
const QString bibleDigest("cd4d21801e90c680331146cdb91a944efdaaa5c852d4e210879c274dde3a86cc");
const QUrl bibleSource("https://ebible.org/engwebu/mp3/02_GEN_01.mp3");
}

MediaWorkspace::MediaWorkspace(ScriptureEngine &engine,QWidget *parent) : QWidget(parent)
{
    auto *layout=new QVBoxLayout(this);
    layout->setContentsMargins(0,0,0,0);
    player.enableEmbeddedVideo();
    splitter=new QSplitter(Qt::Horizontal);
    splitter->setObjectName("mediaPlayerSplitter");
    splitter->setChildrenCollapsible(false);
    splitter->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    layout->addWidget(splitter);
    auto *library=new QWidget;
    library->setMinimumWidth(230);
    auto *libraryLayout=new QVBoxLayout(library);
    libraryLayout->setContentsMargins(0,0,0,0);
    auto *playerPane=new QWidget;
    playerPane->setMinimumWidth(290);
    auto *playerLayout=new QVBoxLayout(playerPane);
    playerLayout->setContentsMargins(0,0,0,0);
    splitter->addWidget(library);
    splitter->addWidget(playerPane);
    splitter->setStretchFactor(0,2);
    splitter->setStretchFactor(1,3);
    auto *surface=new VideoSurface;
    playerLayout->addWidget(surface,1);
    auto *toolbar=new QHBoxLayout;
    using namespace MediaControls;
    auto *previous=button("mediaPrevious",Symbol::Previous,"Previous track");
    auto *rewind=button("mediaRewind",Symbol::Rewind,"Rewind 10 seconds");
    auto *play=button("mediaPlay",Symbol::Play,"Play");
    auto *stop=button("mediaStop",Symbol::Stop,"Stop");
    auto *forward=button("mediaForward",Symbol::Forward,"Fast-forward 10 seconds");
    auto *next=button("mediaNext",Symbol::Next,"Next track");
    auto *shuffle=button("mediaShuffle",Symbol::Shuffle,"Shuffle");
    auto *repeat=button("mediaRepeat",Symbol::Repeat,"Repeat off");
    shuffle->setCheckable(true);
    repeat->setCheckable(true);
    auto *volume=new QSlider(Qt::Horizontal);
    volume->setAccessibleName("Volume");
    volume->setToolTip("Volume");
    volume->setRange(0,100);
    volume->setValue(qBound(0,QSettings().value("media/volume",85).toInt(),100));
    volume->setMaximumWidth(90);
    player.volume(volume->value());
    auto *mute=button("mediaMute",Symbol::Volume,"Mute");
    mute->setCheckable(true);
    mute->setChecked(QSettings().value("media/muted",false).toBool());
    player.mute(mute->isChecked());
    if (mute->isChecked()) describe(mute,Symbol::Muted,"Unmute");
    toolbar->setSpacing(3);
    for (auto *control : {previous,rewind,play,stop,forward,next,shuffle,repeat})
        toolbar->addWidget(control);
    toolbar->addStretch();
    playerLayout->addLayout(toolbar);
    auto *options=new QHBoxLayout;
    auto *speed=new QComboBox;
    speed->setAccessibleName("Playback speed");
    for (const auto rate : {0.5,0.75,1.0,1.25,1.5,2.0})
        speed->addItem(QString::number(rate)+"×",rate);
    speed->setCurrentIndex(2);
    auto *fullscreen=button("mediaFullscreen",Symbol::Fullscreen,"Full screen");
    auto *subtitles=button("mediaSubtitles",Symbol::Subtitles,"Select local subtitles");
    fullscreen->setEnabled(false);
    fullscreen->setToolTip("Enter full screen (F or double-click video)");
    options->addWidget(volume,1);
    options->addWidget(mute);
    options->addWidget(speed);
    options->addWidget(subtitles);
    playerLayout->addLayout(options);
    auto *timeline=new QHBoxLayout;
    auto *seek=new QSlider(Qt::Horizontal);
    seek->setAccessibleName("Playback position");
    seek->setToolTip("Seek through the recording");
    seek->setRange(0,1000);
    auto *time=new QLabel;
    timeline->addWidget(seek,1);
    timeline->addWidget(time);
    timeline->addWidget(fullscreen);
    playerLayout->addLayout(timeline);
    auto *status=new QLabel;
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    playerLayout->addWidget(status);
    auto *manage=new QToolButton;
    manage->setText("Media actions");
    manage->setPopupMode(QToolButton::InstantPopup);
    auto *menu=new QMenu(manage);
    manage->setMenu(menu);
    search=new QLineEdit;
    search->setPlaceholderText("Search local files and playlist titles");
    auto *catalogBar=new QHBoxLayout;
    catalogBar->addWidget(search,1);
    catalogBar->addWidget(manage);
    libraryLayout->addLayout(catalogBar);
    tabs=new QTabWidget;
    tabs->setMinimumHeight(116);
    audio=new QListWidget;
    audio->setAccessibleName("Local media catalog");
    video=new QListWidget;
    video->setAccessibleName("Local video catalog");
    tabs->addTab(audio,"Audio");
    tabs->addTab(video,"Video");
    auto *podcasts=new FeedWorkspace(engine,tabs,true);
    podcasts->queueEnclosure=[this](const QUrl &url) { if (queueEnclosure) queueEnclosure(url); };
    podcasts->openPassage=[this](const QString &edition,const ScriptureReference &ref) {
        if (openPassage) openPassage(studyPassage(edition,ref));
    };
    tabs->addTab(podcasts,"Podcasts");
    auto *lists=new QWidget;
    auto *listLayout=new QVBoxLayout(lists);
    listLayout->setContentsMargins(0,0,0,0);
    auto *playlistBar=new QHBoxLayout;
    playlist=new QComboBox;
    playlist->setAccessibleName("Personal playlist");
    mode=new QComboBox;
    mode->addItems({"Sequential","Shuffle","Repeat one","Repeat all"});
    mode->setAccessibleName("Playlist playback mode");
    connect(shuffle,&QToolButton::clicked,this,[this](bool checked){mode->setCurrentIndex(checked?1:0);});
    connect(repeat,&QToolButton::clicked,this,[this]{
        mode->setCurrentIndex(mode->currentIndex()==3 ? 2 : mode->currentIndex()==2 ? 0 : 3);
    });
    connect(mode,&QComboBox::currentIndexChanged,this,[=](int current){
        shuffle->setChecked(current==1);
        repeat->setChecked(current==2 || current==3);
        describe(repeat,current==2 ? Symbol::RepeatOne : Symbol::Repeat,
                 current==2 ? "Repeat one" : current==3 ? "Repeat all" : "Repeat off");
    });
    playlistBar->addWidget(playlist,1);
    playlistBar->addWidget(mode);
    listLayout->addLayout(playlistBar);
    tracks=new QListWidget;
    listLayout->addWidget(tracks,1);
    tabs->addTab(lists,"Playlists");
    libraryLayout->addWidget(tabs,1);
    auto *queueToggle=new QToolButton;
    queueToggle->setText("Playback queue");
    queueToggle->setCheckable(true);
    libraryLayout->addWidget(queueToggle);
    queueView=new QListWidget;
    queueView->setAccessibleName("Playback queue");
    queueView->setMaximumHeight(100);
    queueView->hide();
    libraryLayout->addWidget(queueView);
    connect(queueToggle,&QToolButton::toggled,queueView,&QWidget::setVisible);
    connect(queueView,&QListWidget::itemActivated,this,[this](QListWidgetItem *item) {
        playId(item->data(Qt::UserRole).toString(),queueView->row(item));
    });
    detail=new QLabel;
    detail->setTextFormat(Qt::PlainText);
    detail->setWordWrap(true);
    detail->setMaximumHeight(52);
    libraryLayout->addWidget(detail);

    auto *full=new QDialog(this);
    full->setWindowTitle("Testament Media");
    auto *fullLayout=new QVBoxLayout(full);
    fullLayout->setContentsMargins(0,0,0,0);
    auto *exitFull=button("mediaExitFullscreen",Symbol::ExitFullscreen,"Exit full screen");
    exitFull->setToolTip("Exit full screen (Esc, F or double-click video)");
    fullLayout->addWidget(exitFull,0,Qt::AlignRight);
    connect(exitFull,&QToolButton::clicked,full,&QDialog::reject);
    surface->toggleFullscreen=[=] {
        if (full->isVisible()) {
            full->reject();
            return;
        }
        if (!fullscreen->isEnabled()) return;
        fullLayout->insertWidget(0,surface,1);
        full->showFullScreen();
        surface->show();
        surface->setFocus();
    };
    connect(fullscreen,&QToolButton::clicked,this,surface->toggleFullscreen);
    auto *videoShortcut=new QShortcut(QKeySequence(Qt::Key_F),surface);
    videoShortcut->setContext(Qt::WidgetShortcut);
    videoShortcut->setAutoRepeat(false);
    connect(videoShortcut,&QShortcut::activated,this,surface->toggleFullscreen);
    connect(full,&QDialog::finished,this,[=] {
        playerLayout->insertWidget(0,surface,1);
        surface->show();
        surface->setFocus();
    });
    connect(speed,&QComboBox::currentIndexChanged,this,[=,this] {
        if (!player.setPlaybackRate(speed->currentData().toFloat()))
            detail->setText("Playback speed could not be changed for this recording.");
    });
    frameTimer=new QTimer(this);
    frameTimer->setInterval(33);
    connect(frameTimer,&QTimer::timeout,this,[=,this] {
        if (auto frame=player.takeVideoFrame(); !frame.pixels.isEmpty()) {
            surface->setFrame(std::move(frame));
            fullscreen->setEnabled(isVideo(items.value(activeId).value("path").toString()));
        }
    });

    const auto update=[=,this] {
        const auto state=player.state();
        const bool active=state==MediaPlayer::State::Playing || state==MediaPlayer::State::Paused ||
                          state==MediaPlayer::State::Opening;
        const bool playing=state==MediaPlayer::State::Playing;
        const QString playLabel=playing ? "Pause" : "Play";
        if (play->accessibleName()!=playLabel) describe(play,playing ? Symbol::Pause : Symbol::Play,playLabel);
        play->setEnabled(player.available() && (active || !items.value(selectedId()).value("path").toString().isEmpty()) && state!=MediaPlayer::State::Opening);
        stop->setEnabled(active);
        const auto index=activeQueueRow;
        const bool wraps=mode->currentIndex()==3 || (mode->currentIndex()==1 && activeQueue.size()>1);
        previous->setEnabled(index>=0 && (index>0 || wraps));
        next->setEnabled(index>=0 && (index+1<activeQueue.size() || wraps));
        const bool canSeek=active && player.seekable();
        rewind->setEnabled(canSeek && player.position()>0);
        forward->setEnabled(canSeek && player.position()<player.duration());
        shuffle->setEnabled(player.available());
        repeat->setEnabled(player.available());
        volume->setEnabled(player.available());
        mute->setEnabled(player.available());
        speed->setEnabled(player.available());
        const bool videoActive=active && isVideo(items.value(activeId).value("path").toString());
        const bool keepVideoFrame=videoActive || (state==MediaPlayer::State::Finished &&
                               isVideo(items.value(activeId).value("path").toString()));
        if (!keepVideoFrame) {
            if (full->isVisible()) full->reject();
            if (surface->hasFrame()) surface->setFrame({});
            fullscreen->setEnabled(false);
        }
        subtitles->setEnabled(videoActive && state!=MediaPlayer::State::Opening);
        updateVideoPresentation();
        seek->setEnabled(canSeek);
        if (!seek->isSliderDown()) seek->setValue(player.duration()>0 ?
            qBound(qint64(0),1000*player.position()/player.duration(),qint64(1000)) : 0);
        time->setText(clockText(player.position())+" / "+(player.duration() ? clockText(player.duration()) : QString("–")));
        const QStringList states{"Stopped","Opening","Playing","Paused","Finished","Playback error"};
        status->setText(!player.available() ? "Playback unavailable. libVLC runtime and decoder plugins are required." :
                        activeTitle.isEmpty() ? "Select a recording" :
                        activeTitle+" · "+states.at(int(state)));
    };
    connect(&player,&MediaPlayer::updated,this,[=,this] {
        if (resumeAt>0 && player.state()==MediaPlayer::State::Playing && player.seekable()) {
            if (resumeAt<player.duration()-1000) player.seek(resumeAt);
            resumeAt=0;
        }
        update();
        if (player.state()==MediaPlayer::State::Finished && !activeId.isEmpty()) {
            QSettings().remove("media/position/"+activeId);
            if (autoAdvance) QTimer::singleShot(0,this,[this] { if (player.state()==MediaPlayer::State::Finished) step(1,true); });
        }
    });
    connect(previous,&QToolButton::clicked,this,[this]{step(-1);});
    connect(next,&QToolButton::clicked,this,[this]{step(1);});
    connect(play,&QToolButton::clicked,this,&MediaWorkspace::togglePlayback);
    connect(stop,&QToolButton::clicked,this,&MediaWorkspace::stopPlayback);
    connect(volume,&QSlider::valueChanged,this,[this](int value) {
        player.volume(value);
        QSettings().setValue("media/volume",value);
    });
    connect(mute,&QToolButton::toggled,this,[=,this](bool muted){
        player.mute(muted);
        QSettings().setValue("media/muted",muted);
        describe(mute,muted ? Symbol::Muted : Symbol::Volume,muted ? "Unmute" : "Mute");
    });
    connect(rewind,&QToolButton::clicked,this,[this]{player.seek(player.position()-10000);});
    connect(forward,&QToolButton::clicked,this,[this]{player.seek(player.position()+10000);});
    const auto applySeek=[=,this]{player.seek(player.duration()*seek->sliderPosition()/1000);};
    connect(seek,&QSlider::sliderReleased,this,applySeek);
    connect(seek,&QSlider::actionTriggered,this,[=](int action) {
        if (action!=QAbstractSlider::SliderNoAction && !seek->isSliderDown()) applySeek();
    });
    auto *saveTimer=new QTimer(this);
    saveTimer->setInterval(5000);
    connect(saveTimer,&QTimer::timeout,this,&MediaWorkspace::rememberPosition);
    saveTimer->start();

    const auto action=[&](const QString &name,auto slot) { connect(menu->addAction(name),&QAction::triggered,this,slot); };
    action("Add local files…",[this] {
        addFiles(QFileDialog::getOpenFileNames(this,"Select local recordings",{},
            "Media (*.mp3 *.wav *.flac *.ogg *.opus *.m4a *.aac *.mp4 *.mkv *.webm *.mov *.avi *.ogv *.mpeg *.mpg)"));
    });
    action("Scan selected folder…",[this] {
        const auto root=QFileDialog::getExistingDirectory(this,"Select a media folder");
        if (root.isEmpty()) return;
        QDirIterator it(root,QDir::Files|QDir::NoSymLinks);
        QStringList paths;
        while (paths.size()<10000 && it.hasNext()) paths.append(it.next());
        addFiles(paths);
    });
    auto *probe = new MediaProbe(this);
    auto *inspection = new QProgressDialog("Reading local metadata…", "Cancel", 0, 0, this);
    inspection->setWindowModality(Qt::WindowModal);
    inspection->setMinimumDuration(0);
    inspection->reset();
    connect(inspection, &QProgressDialog::canceled, probe, &MediaProbe::cancel);
    connect(probe, &MediaProbe::finished, this, [this, inspection](const QString &description, const QString &error) {
        inspection->reset();
        auto *notice = new QMessageBox(QMessageBox::Information, "Media information",
            error.isEmpty() ? description : error, QMessageBox::Ok, this);
        notice->setTextFormat(Qt::PlainText);
        notice->setAttribute(Qt::WA_DeleteOnClose);
        notice->open();
    });
    action("Inspect media information…", [this, probe, inspection, status] {
        if (probe->start(items.value(selectedId()).value("path").toString())) inspection->show();
        else status->setText("Select an available local recording and make sure FFprobe is installed.");
    });
    const auto selectSubtitles=[this, status] {
        const auto path = QFileDialog::getOpenFileName(this, "Select a local SRT subtitle", {}, "SubRip (*.srt)");
        if (!path.isEmpty()) status->setText(player.addLocalSubtitle(path) ?
            "Subtitle added for this playback session." : "Open local media first and select a readable SRT file.");
    };
    connect(subtitles,&QToolButton::clicked,this,selectSubtitles);
    action("Add local subtitles…", selectSubtitles);
    action("Toggle favorite",[this] {
        const auto id=selectedId();
        auto rows=catalog();
        for (int i=0;i<rows.size();++i) {
            auto row=rows.at(i).toObject();
            if (row.value("id")!=id) continue;
            row.insert("favorite",!row.value("favorite").toBool());
            rows[i]=row;
            storeCatalog(rows);
            refresh();
            openItem(id);
            break;
        }
    });
    action("Add browser video bookmark…",[this] {
        bool ok=false;
        const QUrl url(QInputDialog::getText(this,"Add video bookmark","Public HTTPS video URL",QLineEdit::Normal,{},&ok),QUrl::StrictMode);
        if (!ok || !url.isValid() || url.scheme()!="https" || url.host().isEmpty() ||
            !url.userInfo().isEmpty() || url.toEncoded().size()>2048) return;
        const auto title=QInputDialog::getText(this,"Video bookmark","Title",QLineEdit::Normal,url.host(),&ok).trimmed().left(160);
        if (!ok || title.isEmpty()) return;
        auto rows=catalog();
        if (rows.size()>=10000) return;
        rows.append(QJsonObject{{"id",QUuid::createUuid().toString(QUuid::WithoutBraces)},{"title",title},{"url",url.toString()}});
        storeCatalog(rows);
        refresh();
        tabs->setCurrentIndex(1);
    });
    action("Open selected video in browser",[this] {
        const QUrl url(items.value(selectedId()).value("url").toString(),QUrl::StrictMode);
        if (url.isValid() && url.scheme()=="https" && !url.host().isEmpty() && url.userInfo().isEmpty())
            QDesktopServices::openUrl(url);
    });
    action("Associate audio with current Scripture chapter…",[this] {
        const auto id=selectedId();
        const auto p=currentPassage ? currentPassage() : StudyPassage{};
        const auto item=items.value(id);
        const auto path=item.value("path").toString();
        if (p.chapter<1 || path.isEmpty() || isVideo(path)) return;
        if (QMessageBox::question(this,"Chapter recording",
            "Confirm this audio is a recording of "+p.translation+" "+p.book+" "+QString::number(p.chapter)+"?",
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes) return;
        auto rows=catalog();
        for (int i=0;i<rows.size();++i) {
            auto row=rows.at(i).toObject();
            if (row.value("id")!=id) continue;
            row.insert("edition",p.translation);
            row.insert("book",p.book);
            row.insert("chapter",p.chapter);
            rows[i]=row;
            storeCatalog(rows);
            refresh();
            openItem(id);
            break;
        }
    });
    action("Open associated Scripture",[this] {
        const auto row=items.value(selectedId());
        if (openPassage && !row.value("edition").toString().isEmpty() && row.value("chapter").toInt()>0)
            openPassage({row.value("edition").toString(),row.value("book").toString(),row.value("chapter").toInt()});
    });
    action("Queue reviewed Genesis recording…",[this] {
        if (queueReviewedMedia && QMessageBox::question(this,"World English Bible Updated audio",
            "Queue Genesis 1, narrated by Basil Sands? eBible.org publishes this recording as public domain. "
            "Start in Downloads. This recording is from WEB Updated.",
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No)==QMessageBox::Yes)
            queueReviewedMedia(bibleSource,bibleDigest,5266900);
    });
    action("Save reference to Study",[this] {
        const auto id=selectedId();
        const auto row=items.value(id);
        if (saveResearch && !id.isEmpty()) {
            const qint64 at=id==activeId ? player.position() : 0;
            const auto provenance=row.value("source").toString(row.value("url").toString());
            saveResearch({"Media",at>0 ? id+"@"+QString::number(at) : id,row.value("title").toString(),provenance});
        }
    });
    action("New playlist…",[this] {
        bool ok=false;
        auto name=QInputDialog::getText(this,"New playlist","Name",QLineEdit::Normal,{},&ok).trimmed().left(80);
        auto all=playlists();
        if (!ok || name.isEmpty() || all.contains(name) || all.size()>=100) return;
        all.insert(name,QStringList{});
        QSettings().setValue("media/playlists",all);
        refresh();
        playlist->setCurrentText(name);
        tabs->setCurrentIndex(3);
    });
    action("Import local playlist…",[this] { importPlaylist(); });
    action("Export current playlist…",[this] { exportPlaylist(); });
    action("Rename playlist…",[this] {
        auto all=playlists();
        const auto current=playlist->currentText();
        bool ok=false;
        auto text=QInputDialog::getText(this,"Rename playlist","Name",QLineEdit::Normal,current,&ok).trimmed().left(80);
        if (!ok || !all.contains(current) || text.isEmpty() || all.contains(text)) return;
        all.insert(text,all.take(current));
        QSettings().setValue("media/playlists",all);
        refresh();
        playlist->setCurrentText(text);
    });
    action("Delete playlist…",[this] {
        auto all=playlists();
        if (!all.contains(playlist->currentText()) || QMessageBox::question(this,"Delete playlist",
            "Delete this playlist? Media files stay in place.",QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes) return;
        all.remove(playlist->currentText());
        QSettings().setValue("media/playlists",all);
        refresh();
    });
    action("Add selected file to playlist…",[this] {
        const auto id=selectedId();
        auto all=playlists();
        if (id.isEmpty() || all.isEmpty() || items.value(id).value("path").toString().isEmpty()) return;
        bool ok=false;
        const auto name=QInputDialog::getItem(this,"Add track","Playlist",all.keys(),0,false,&ok);
        if (!ok) return;
        auto ids=all.value(name).toStringList();
        if (ids.size()>=2000 || ids.contains(id)) return;
        ids.append(id);
        all.insert(name,ids);
        QSettings().setValue("media/playlists",all);
        refreshTracks();
    });
    const auto changeTrack=[this](int movement) {
        if (tabs->currentIndex()!=3) return;
        auto all=playlists();
        const auto name=playlist->currentText();
        auto ids=all.value(name).toStringList();
        const int row=tracks->currentRow();
        if (row<0 || row+movement<0 || row+movement>=ids.size()) return;
        if (movement) ids.move(row,row+movement); else ids.removeAt(row);
        all.insert(name,ids);
        QSettings().setValue("media/playlists",all);
        refreshTracks();
        tracks->setCurrentRow(qMin(int(ids.size())-1,row+movement));
    };
    action("Move track up",[changeTrack]{changeTrack(-1);});
    action("Move track down",[changeTrack]{changeTrack(1);});
    action("Remove track",[changeTrack]{changeTrack(0);});
    action("Catalog storage",[this] {
        qint64 bytes=0;
        int missing=0;
        for (const auto &row : items) {
            const auto path=row.value("path").toString();
            if (path.isEmpty()) continue;
            QFileInfo info(path);
            if (info.isFile()) bytes+=info.size(); else ++missing;
        }
        QMessageBox::information(this,"Catalog storage",
            QString("%1 entries · %2 MiB registered files · %3 missing")
                .arg(items.size()).arg(bytes/1048576.0,0,'f',1).arg(missing));
    });

    connect(playlist,&QComboBox::currentTextChanged,this,&MediaWorkspace::refreshTracks);
    const auto selection=[=,this] {
        const auto row=items.value(selectedId());
        const auto path=row.value("path").toString();
        detail->setText(row.isEmpty() ? QString{} : path.isEmpty() ? row.value("url").toString() :
            (QFileInfo(path).isFile() ? path+" · "+QString::number(QFileInfo(path).size())+" bytes" : "File unavailable · "+path)
            +"\n"+row.value("source").toString()+" "+row.value("license").toString());
        update();
    };
    for (auto *list : {audio,video,tracks}) {
        connect(list,&QListWidget::currentItemChanged,this,selection);
        connect(list,&QListWidget::itemActivated,this,[this]{playSelection();});
    }
    connect(tabs,&QTabWidget::currentChanged,this,[=] {
        search->setEnabled(tabs->currentIndex()!=2);
        selection();
    });
    connect(search,&QLineEdit::textChanged,this,[this](const QString &text) {
        for (auto *list : {audio,video,tracks}) {
            for (int row=0;row<list->count();++row)
                list->item(row)->setHidden(!list->item(row)->text().contains(text,Qt::CaseInsensitive));
            if (list->currentItem() && list->currentItem()->isHidden()) list->setCurrentRow(-1);
        }
    });
    splitter->setSizes({300,500});
    refresh();
    update();
}

QListWidget *MediaWorkspace::currentList() const
{
    return tabs->currentIndex()==0 ? audio : tabs->currentIndex()==1 ? video :
           tabs->currentIndex()==3 ? tracks : nullptr;
}
QString MediaWorkspace::selectedId() const
{
    auto *list=currentList();
    return list && list->currentItem() ? list->currentItem()->data(Qt::UserRole).toString() : QString{};
}
void MediaWorkspace::refresh()
{
    const auto prior=playlist->currentText();
    audio->clear();
    video->clear();
    items.clear();
    for (const auto &value : catalog()) {
        const auto row=value.toObject();
        const auto id=row.value("id").toString();
        if (id.isEmpty() || items.contains(id)) continue;
        items.insert(id,row);
        auto *list=(row.contains("url") || isVideo(row.value("path").toString())) ? video : audio;
        const auto title=row.value("title").toString();
        auto *entry=new QListWidgetItem((row.value("favorite").toBool() ? "★ " : "")+title,list);
        entry->setData(Qt::UserRole,id);
        entry->setHidden(!title.contains(search->text(),Qt::CaseInsensitive));
    }
    audio->sortItems();
    video->sortItems();
    {
        QSignalBlocker block(playlist);
        playlist->clear();
        playlist->addItems(playlists().keys());
        if (playlist->findText(prior)>=0) playlist->setCurrentText(prior);
    }
    refreshTracks();
}
void MediaWorkspace::refreshTracks()
{
    tracks->setAccessibleName("Playlist tracks");
    tracks->clear();
    for (const auto &id : playlists().value(playlist->currentText()).toStringList()) {
        const auto row=items.value(id);
        const auto title=row.value("title").toString("Unavailable recording");
        const auto path=row.value("path").toString();
        auto *item=new QListWidgetItem(QFileInfo(path).isFile() ? title : title+" · unavailable",tracks);
        item->setData(Qt::UserRole,id);
        item->setHidden(!item->text().contains(search->text(),Qt::CaseInsensitive));
    }
}
void MediaWorkspace::addFiles(const QStringList &paths)
{
    auto rows=catalog();
    QSet<QString> ids;
    for (const auto &value : rows) ids.insert(value.toObject().value("id").toString());
    for (const auto &path : paths) {
        if (rows.size()>=10000) break;
        const auto item=inspectLocalMedia(path);
        if (item.id.isEmpty() || ids.contains(item.id)) continue;
        ids.insert(item.id);
        rows.append(QJsonObject{{"id",item.id},{"path",item.path},{"title",item.title},{"favorite",false}});
    }
    if (!paths.isEmpty()) storeCatalog(rows);
    refresh();
}
void MediaWorkspace::importPlaylist()
{
    const auto path=QFileDialog::getOpenFileName(this,"Import local playlist",{},"M3U playlists (*.m3u *.m3u8)");
    if (path.isEmpty()) return;
    constexpr qint64 maxBytes=1024*1024;
    QFile file(path);
    if (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this,"Import local playlist","This playlist could not be read.");
        return;
    }
    const auto bytes=file.read(maxBytes+1);
    QStringDecoder utf8(QStringDecoder::Utf8);
    const QString text=utf8(bytes);
    if (bytes.size()>maxBytes || utf8.hasError() || text.contains(QChar::Null)) {
        QMessageBox::warning(this,"Import local playlist","Choose a UTF-8 M3U playlist under 1 MiB.");
        return;
    }
    auto all=playlists();
    if (all.size()>=100) {
        QMessageBox::information(this,"Import local playlist","Remove an unused playlist before importing another.");
        return;
    }
    QStringList paths, ids;
    const QDir base=QFileInfo(path).absoluteDir();
    int skipped=0;
    for (const auto &line:text.split('\n')) {
        const auto entry=line.trimmed();
        if (entry.isEmpty() || entry.startsWith('#')) continue;
        if (paths.size()>=2000 || entry.startsWith("//")) { ++skipped; continue; }
        const QUrl url(entry,QUrl::StrictMode);
        QString local;
        if (url.scheme().isEmpty()) local=base.absoluteFilePath(entry);
        else if (url.isValid() && url.isLocalFile() && url.host().isEmpty() &&
                 !url.hasQuery() && !url.hasFragment() && QDir::isAbsolutePath(url.toLocalFile()))
            local=url.toLocalFile();
        if (local.isEmpty()) { ++skipped; continue; }
        const auto item=inspectLocalMedia(local);
        if (item.id.isEmpty()) { ++skipped; continue; }
        paths.append(item.path);
        ids.append(item.id);
    }
    if (ids.isEmpty()) {
        QMessageBox::information(this,"Import local playlist","No supported local media files were found.");
        return;
    }
    addFiles(paths);
    skipped+=ids.removeIf([this](const auto &id) { return !items.contains(id); });
    if (ids.isEmpty()) {
        QMessageBox::information(this,"Import local playlist","No playlist entries fit in the Media library.");
        return;
    }
    const auto title=QFileInfo(path).completeBaseName().trimmed().left(68);
    const auto baseName=title.isEmpty() ? tr("Imported playlist") : title;
    auto name=baseName;
    for (int copy=2; all.contains(name); ++copy) name=QString("%1 (%2)").arg(baseName).arg(copy);
    all.insert(name,ids);
    QSettings settings;
    settings.setValue("media/playlists",all);
    settings.sync();
    if (settings.status()!=QSettings::NoError) {
        QMessageBox::warning(this,"Import local playlist","The playlist could not be saved.");
        return;
    }
    refresh();
    playlist->setCurrentText(name);
    tabs->setCurrentIndex(3);
    if (skipped) QMessageBox::information(this,"Import local playlist",
        tr("Imported %1 tracks. Skipped %2 unavailable or unsupported entries.").arg(ids.size()).arg(skipped));
}
void MediaWorkspace::exportPlaylist()
{
    QByteArray bytes("#EXTM3U\n");
    int skipped=0;
    int exported=0;
    for (const auto &id:playlists().value(playlist->currentText()).toStringList()) {
        const auto path=items.value(id).value("path").toString();
        if (path.isEmpty() || !QDir::isAbsolutePath(path)) { ++skipped; continue; }
        bytes+=QUrl::fromLocalFile(path).toEncoded()+'\n';
        ++exported;
    }
    if (!exported) {
        QMessageBox::information(this,"Export playlist","Select a playlist containing local tracks.");
        return;
    }
    const auto path=QFileDialog::getSaveFileName(this,"Export playlist","testament-playlist.m3u8","UTF-8 M3U (*.m3u8)");
    if (path.isEmpty()) return;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit())
        QMessageBox::warning(this,"Export playlist",file.errorString());
    else if (skipped) QMessageBox::information(this,"Export playlist",
        tr("Exported %1 local tracks. Skipped %2 entries without local paths.").arg(exported).arg(skipped));
}
bool MediaWorkspace::importFile(const QString &path,const QString &source,const QString &digest)
{
    const auto item=inspectLocalMedia(path);
    if (item.id.isEmpty()) return false;
    auto rows=catalog();
    for (const auto &entry : rows)
        if (entry.toObject().value("id")==item.id) return openItem(item.id);
    if (rows.size()>=10000) return false;
    const bool reviewed=digest==bibleDigest;
    QJsonObject row{{"id",item.id},{"path",item.path},{"title",reviewed ?
        QString("Genesis 1 · WEB Updated · Basil Sands") : item.title},{"source",source},{"favorite",false}};
    if (reviewed) {
        row.insert("source",bibleSource.toString());
        row.insert("book","GEN");
        row.insert("chapter",1);
        row.insert("language","English");
        row.insert("license","Public domain dedication · eBible.org");
        row.insert("narrator","Basil Sands");
        row.insert("recordingEdition","engwebu");
    }
    rows.append(row);
    storeCatalog(rows);
    refresh();
    return openItem(item.id);
}
bool MediaWorkspace::openItem(const QString &reference)
{
    const auto id=reference.section('@',0,0);
    for (auto *list : {audio,video})
        for (int i=0;i<list->count();++i) {
            if (list->item(i)->data(Qt::UserRole)!=id) continue;
            search->clear();
            tabs->setCurrentIndex(list==audio ? 0 : 1);
            list->setCurrentRow(i);
            savedReferenceId=reference.contains('@') ? id : QString{};
            savedReferencePosition=qMax<qint64>(0,reference.section('@',1).toLongLong());
            if (!savedReferenceId.isEmpty())
                detail->setText(detail->text()+" · Saved position "+clockText(savedReferencePosition));
            return true;
        }
    return false;
}
MediaWorkspace::~MediaWorkspace() { rememberPosition(); }

void MediaWorkspace::stopPlayback()
{
    rememberPosition();
    player.stop();
}

void MediaWorkspace::rememberPosition()
{
    if (!activeId.isEmpty() && (player.state()==MediaPlayer::State::Playing || player.state()==MediaPlayer::State::Paused))
        QSettings().setValue("media/position/"+activeId,player.position());
}
void MediaWorkspace::playId(const QString &id,int queueRow)
{
    const auto row=items.value(id);
    if (row.isEmpty()) return;
    const auto item=inspectLocalMedia(row.value("path").toString());
    if (item.id!=id) {
        detail->setText("This recording is unavailable. The catalog entry is retained.");
        return;
    }
    if (!player.available()) return;
    rememberPosition();
    activeId=id;
    activeQueueRow=queueRow;
    activeTitle=row.value("title").toString();
    updateQueueView();
    resumeAt=savedReferenceId==id ? savedReferencePosition : QSettings().value("media/position/"+id).toLongLong();
    savedReferenceId.clear();
    if (!player.open(item)) detail->setText("The selected recording could not be opened.");
}
void MediaWorkspace::togglePlayback()
{
    if (player.state()==MediaPlayer::State::Playing) {player.pause(true); return;}
    if (player.state()==MediaPlayer::State::Paused) {player.pause(false); return;}
    playSelection();
}
void MediaWorkspace::playSelection()
{
    activeQueue.clear();
    activeQueueRow=-1;
    int selectedRow=-1;
    autoAdvance=tabs->currentIndex()==3;
    if (auto *list=currentList())
        for (int i=0;i<list->count();++i)
            if (!list->item(i)->isHidden()) {
                const auto id=list->item(i)->data(Qt::UserRole).toString();
                if (!QFileInfo(items.value(id).value("path").toString()).isFile()) continue;
                if (i==list->currentRow()) selectedRow=activeQueue.size();
                activeQueue.append(id);
            }
    playId(selectedId(),selectedRow);
    updateQueueView();
}
void MediaWorkspace::step(int direction,bool automatic)
{
    if (activeQueue.isEmpty()) return;
    const int current=activeQueueRow;
    int index=current+direction;
    if (automatic && mode->currentIndex()==2) index=current;
    else if (mode->currentIndex()==1 && activeQueue.size()>1)
        index=(qMax(0,current)+1+QRandomGenerator::global()->bounded(int(activeQueue.size())-1))%activeQueue.size();
    else if (mode->currentIndex()==3)
        index=(index+activeQueue.size())%activeQueue.size();
    if (index>=0 && index<activeQueue.size()) playId(activeQueue.at(index),index);
}
void MediaWorkspace::updateQueueView()
{
    queueView->clear();
    for (int index=0; index<activeQueue.size(); ++index) {
        const auto &id=activeQueue.at(index);
        auto *row=new QListWidgetItem(items.value(id).value("title").toString(),queueView);
        row->setData(Qt::UserRole,id);
        if (index==activeQueueRow) queueView->setCurrentItem(row);
    }
}

void MediaWorkspace::updateVideoPresentation()
{
    const bool active=player.state()==MediaPlayer::State::Opening || player.state()==MediaPlayer::State::Playing;
    const bool present=isVisible() && active && isVideo(items.value(activeId).value("path").toString());
    player.setVideoPresentation(present);
    if (present && !frameTimer->isActive()) frameTimer->start();
    else if (!present) frameTimer->stop();
}

void MediaWorkspace::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    splitter->setOrientation(event->size().width()<660 ? Qt::Vertical : Qt::Horizontal);
}

void MediaWorkspace::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    updateVideoPresentation();
}

void MediaWorkspace::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    updateVideoPresentation();
}

bool MediaWorkspace::playChapter(const StudyPassage &p)
{
    for (const auto &row : items) {
        if (row.value("edition")!=p.translation || row.value("book")!=p.book || row.value("chapter").toInt()!=p.chapter)
            continue;
        const auto id=row.value("id").toString();
        if (!player.available() || inspectLocalMedia(row.value("path").toString()).id!=id) continue;
        activeQueue.clear();
        autoAdvance=false;
        playId(id);
        return true;
    }
    return false;
}
