#include "runtimepaths.h"
#ifdef TESTAMENT_WEBENGINE
#include "browserworkspace.h"
#include "browserdownloads.h"
#endif
#include "downloadsworkspace.h"
#include <QMessageBox>
#include "mainwindow.h"
#include <QRegularExpression>
#include <QSet>
#include <QSaveFile>
#include <QFileDialog>
#include <QDir>
#include "applicationtheme.h"
#include "localai.h"
#include "userbackup.h"
#include "cathedralchrome.h"
#include "cathedralskin.h"
#include "courtyardscene.h"
#include "wordsofjesus.h"
#include "reviewedresource.h"
#include "scriptureinstall.h"
#include <algorithm>
#include <tuple>
#include <QtMath>
#include <QScopedValueRollback>
#include "searchworkspace.h"
#include "studyworkspace.h"
#include "libraryworkspace.h"
#include "parallelworkspace.h"
#include "connectionsworkspace.h"
#include "sourcedconnectionsworkspace.h"
#include <QTabBar>
#include <QTabWidget>
#include "atlasworkspace.h"
#include "lexiconworkspace.h"
#include "referenceworkspace.h"
#include "reviewedcollections.h"
#include "mailworkspace.h"
#include "hebrewworkspace.h"
#include "mediaworkspace.h"
#include "mediacontrols.h"
#include "galleryworkspace.h"
#include "fellowshipworkspace.h"
#include "bbsworkspace.h"
#include "lexicon.h"
#include "scriptureexcerptsworkspace.h"
#include <QShortcut>
#include <QKeyEvent>
#include <QActionGroup>
#include <QStyle>
#include <QApplication>
#include <QClipboard>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QFontDialog>
#include <QFile>
#include <QDate>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenu>
#include "testamenticon.h"
#include "workspacemenu.h"
#include <QDialog>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QTimer>
#include <QScrollBar>
#include <QScrollArea>

#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QPainter>
#include <QLabel>
#include <QPushButton>
#include <QButtonGroup>
#include <QListWidget>
#include <QTextBrowser>
#include <QSplitter>
#include <QFrame>
#include <QStatusBar>
#include <QSettings>
#include <QCloseEvent>
#include <QResizeEvent>
#include <QScrollArea>
#include <QToolButton>
#include <QIcon>
#include <QPixmap>
#include <QPalette>
#include <QBrush>
#include <QTextDocument>
#include <QCheckBox>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QTextCursor>
#include <QTextBlock>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSignalBlocker>

namespace {
struct WorkspaceGroup {
    QString title;
    QString icon;
    QString modernIcon;
    QStringList destinations;
    int shortcutNumber;
};

const QList<WorkspaceGroup> &workspaceGroups() {
    static const QList<WorkspaceGroup> groups{
        {"Scriptures", "scriptures", "nav.scriptures", {"Scriptures", "Search", "Hebrew Scripture"}, 1},
        {"Research", "connections", "nav.research", {"Connections", "Atlas", "Genealogies", "Chronicles", "Lexicon", "Commentary", "Dictionary"}, 2},
        {"Study", "study", "nav.study", {"Study"}, 3},
        {"Library", "library", "nav.library", {"Library"}, 4},
        {"Media", "media", "nav.media", {"Media", "Gallery"}, 5},
        {"Fellowship", "fellowship", "nav.fellowship", {"Fellowship", "Bulletin Boards"}, 6},
#ifdef TESTAMENT_WEBENGINE
        {"Browser", {}, "nav.browser", {"Browser"}, 7},
#endif
        {"Downloads", "library", "nav.downloads", {"Downloads"}, 8},
        {"Mail", "library", "nav.mail", {"Mail"}, 9},
    };
    return groups;
}

void showBuddyPortrait(QLabel &label, BuddyPose pose) {
    static const QHash<BuddyPose, QString> poses{
        {BuddyPose::Idle, "idle"}, {BuddyPose::Welcome, "welcome"}, {BuddyPose::Read, "read"},
        {BuddyPose::Write, "write"}, {BuddyPose::Think, "think"}, {BuddyPose::Explain, "explain"}
    };
    const auto name = poses.value(pose);
    const QPixmap portrait(":/testament-artwork/buddy/" + name + ".png");
    label.setProperty("buddyPose", portrait.isNull() ? QStringLiteral("fallback") : name);
    if (!portrait.isNull()) {
        const auto density = label.devicePixelRatioF();
        auto scaled = portrait.scaled(portrait.size() * density, Qt::IgnoreAspectRatio, Qt::FastTransformation);
        scaled.setDevicePixelRatio(density);
        label.setPixmap(scaled);
        return;
    }
    const QPixmap cross(":/cathedral/assets/buddy-art.png");
    if (cross.isNull()) label.setText(QStringLiteral("✝"));
    else label.setPixmap(cross.scaled(QSize(148, 105),
                                      Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

QIcon workspaceIcon(const QString &key) {
    return key.isEmpty() ? QIcon() : QIcon(":/cathedral/assets/" + key + ".png");
}

QIcon primaryWorkspaceIcon(const WorkspaceGroup &workspace) {
    const auto prefix = ":/testament-artwork/modern/icons/" + workspace.modernIcon + '/';
    QPixmap normal(prefix + "38x32.png");
    QPixmap highDensity(prefix + "76x64.png");
    if (normal.size() == QSize(38, 32) && highDensity.size() == QSize(76, 64)) {
        highDensity.setDevicePixelRatio(2);
        QIcon icon(normal);
        icon.addPixmap(highDensity);
        return icon;
    }
    return workspaceIcon(workspace.icon);
}
}

MainWindow::MainWindow(QWidget *parent, const StartupStage &startup)
    : QMainWindow(parent)
{
    setWindowTitle("Testament | Iron Gate Labs");
    setWindowIcon(testamentIcon());
    setMinimumSize(800, 600);
    resize(1440, 900);

    const QSettings settings;
    const auto previousWorkspace = settings.value("theme/lastWorkspace").toString();
    lastModernWorkspace = previousWorkspace;
    buildInterface(startup);
    restoreGeometry(settings.value("window/geometry").toByteArray());
    applyModernAppearance();
    wordsOfJesus->restoreSelection();
    if (settings.value("theme/resumeWorkspace", false).toBool() &&
        std::any_of(workspaceGroups().cbegin(), workspaceGroups().cend(), [&](const auto &group) {
            return group.destinations.contains(previousWorkspace);
        })) {
        openWorkspace(previousWorkspace);
    } else {
        showWelcome();
    }
}

void MainWindow::buildInterface(const StartupStage &startup)
{
    if (startup) startup(tr("Building workspaces…"));
    cathedralFooter = new CathedralStatusBar;
    setStatusBar(cathedralFooter);
    auto *root = new QWidget;
    auto *layout = new QVBoxLayout(root);

    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(6);
    cathedralHeader = new CathedralHeader;
    cathedralHeader->hide();


    auto *navStrip = new CathedralPanel;
    navStrip->setProperty("cathedralFrameless", true);
    navStrip->setObjectName("primaryNavigation");
    auto *navLayout = new QHBoxLayout(navStrip);
    navLayout->setContentsMargins(2, 2, 2, 2);
    navLayout->setSpacing(3);
    auto *group = new QButtonGroup(this);
    group->setExclusive(true);

    auto makeNavButton = [navStrip](const QString &title, const QIcon &icon) {
        auto *button = new CathedralNavButton(navStrip);
        button->setObjectName("navButton");
        button->setText(title);
        button->setIcon(icon);
        button->setProperty("modernNavIcon", icon);
        button->setIconSize(QSize(38, 32));
        button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        button->setAccessibleName(title);
        button->setToolTip(title);
        button->setFocusPolicy(Qt::StrongFocus);
        return button;
    };
    auto *modernMenu = makeNavButton(tr("Menu ⌄"), windowIcon());
    modernMenu->setAccessibleName(tr("Menu"));
    modernMenu->setToolTip(tr("Menu"));
    modernMenu->setStyleSheet("QToolButton::menu-indicator { width: 0; }");
    navLayout->addWidget(modernMenu);

    auto *welcome = makeNavButton(tr("Welcome"), workspaceIcon("buddy-art"));
    welcome->setToolTip(tr("Open the Testament welcome screen"));
    group->addButton(welcome);
    primaryButtons.insert("Home",welcome);
    connect(welcome, &QToolButton::clicked, this, &MainWindow::showWelcome);
    navLayout->addWidget(welcome);

    auto *jumpMenu = new WorkspaceMenu(this);
    const auto addDestination = [this,jumpMenu](const QString &label,const QString &route,const QIcon &icon={}) {
        auto *action=jumpMenu->addAction(icon,label);
        action->setProperty("workspaceRoute",route);
        connect(action,&QAction::triggered,this,[this,route]{openWorkspace(route);});
        return action;
    };
    for (const auto &workspace : workspaceGroups()) {
        auto *button = makeNavButton(workspace.title, primaryWorkspaceIcon(workspace));
        button->setCheckable(true);
        group->addButton(button);
        primaryButtons.insert(workspace.title, button);
        button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        navLayout->addWidget(button);
        const auto landing = workspace.destinations.first();
        connect(button, &QToolButton::clicked, this, [this, title = workspace.title, landing] {
            openWorkspace(workspaceLastRoutes.value(title, landing));
        });
        const bool hasChildren=workspace.destinations.size()>1;
        auto *parentAction=addDestination(workspace.title,landing,button->icon());
        parentAction->setProperty("workspaceGroup",workspace.title);
        parentAction->setProperty("workspaceHasChildren",hasChildren);
        parentAction->setCheckable(!hasChildren);
        if (hasChildren) {
            for (const auto &route:workspace.destinations) {
                const auto label=route=="Scriptures" ? "Reader" : route=="Media" ? "Media Player" :
                                 route=="Fellowship" ? "Channels" : route;
                auto *child=addDestination(label,route);
                child->setProperty("workspaceGroup",workspace.title);
                child->setProperty("workspaceChild",true);
                child->setProperty("workspaceLastChild",route==workspace.destinations.last());
                child->setCheckable(true);
            }
        }
        if (workspace.title == "Scriptures") {
            scriptureButton = button;
            button->setChecked(true);
        }
    }
    jumpMenu->addSeparator();
    addDestination("Settings","Settings",workspaceIcon("settings"));
    addDestination("Help","Help",workspaceIcon("library"));
    buddyToggle=jumpMenu->addAction(workspaceIcon("buddy"),"Study Buddy",this,&MainWindow::showStudyBuddy);
    buddyToggle->setToolTip("Restore Study Buddy");
    jumpMenu->addSeparator();
    auto *quit=jumpMenu->addAction("Quit Testament",this,&QWidget::close);
    quit->setShortcut(QKeySequence("Ctrl+Q"));
    quit->setShortcutContext(Qt::WindowShortcut);
    addAction(quit);
    connect(jumpMenu,&QMenu::aboutToShow,this,[this,jumpMenu] {
        QString section;
        for (const auto &workspace:workspaceGroups()) {
            if (!workspace.destinations.contains(activeWorkspace)) continue;
            section=workspace.title;
            break;
        }
        jumpMenu->setCurrentWorkspace(activeWorkspace,section);
    });

    modernMenu->setMenu(jumpMenu);
    modernMenu->setPopupMode(QToolButton::InstantPopup);

    auto *navScroll = new QScrollArea;
    navScroll->setWidget(navStrip);
    navScroll->setWidgetResizable(true);
    navScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    navScroll->setObjectName("primaryNavigationScroll");
    navScroll->setFixedHeight(58);

    cathedralNavigation = new CathedralArchitecturePanel(CathedralArchitecturePanel::Part::Navigation);
    cathedralNavigation->setObjectName("cathedralNavigationBacking");
    auto *navigationLayout = new QVBoxLayout(cathedralNavigation);
    navigationLayout->setContentsMargins(0,0,0,0);
    navigationLayout->addWidget(navScroll);
    layout->addWidget(cathedralNavigation);

    cathedralWorkspace = new CathedralArchitecturePanel(CathedralArchitecturePanel::Part::Workspace);
    cathedralWorkspace->setObjectName("cathedralWorkspaceArchitecture");
    auto *workspaceLayout = new QVBoxLayout(cathedralWorkspace);
    workspaceLayout->setContentsMargins(0,0,0,0);
    workspaceLayout->setSpacing(6);
    layout->addWidget(cathedralWorkspace,1);

    workspaceTabs = new QTabBar;
    workspaceTabs->setObjectName("workspaceRouteTabs");
    workspaceTabs->setAccessibleName(tr("Current workspace sections"));
    workspaceTabs->setExpanding(false);
    workspaceTabs->setDrawBase(false);
    workspaceTabs->setElideMode(Qt::ElideNone);
    workspaceTabs->setUsesScrollButtons(true);
    workspaceTabs->setFocusPolicy(Qt::StrongFocus);
    workspaceTabs->hide();
    workspaceLayout->addWidget(workspaceTabs);
    connect(workspaceTabs, &QTabBar::currentChanged, this, [this](int index) {
        const auto route = workspaceTabs->tabData(index).toString();
        if (route.isEmpty() || route == activeWorkspace) return;
        const bool hadFocus = workspaceTabs->hasFocus();
        openWorkspace(route);
        if (hadFocus && workspaceTabs->isVisible()) workspaceTabs->setFocus(Qt::OtherFocusReason);
    });

    // Three-panel workspace

    auto *splitter = new QSplitter(Qt::Horizontal);

    QFrame *leftPanel = new CathedralPanel;
    scriptureTreePanel = leftPanel;
    leftPanel->setObjectName("woodPanel");

    auto *leftLayout = new QVBoxLayout(leftPanel);

    auto *libraryTitle = new QLabel("THE LIBRARY");
    libraryTitle->setObjectName("panelTitle");

    tree = new QTreeWidget;
    tree->setIndentation(14);
    tree->setObjectName("scriptureLibraryTree");
    tree->setAccessibleName("Scripture library");
    tree->setHeaderHidden(true);
    tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    tree->setUniformRowHeights(true);
    leftLayout->addWidget(libraryTitle);
    leftLayout->addWidget(tree);
    auto openTreeChapter = [this](QTreeWidgetItem *item, int) {
        if (!item->data(0, Qt::UserRole).isValid()) return;
        navigateChapter(item->data(0, Qt::UserRole).toInt());
    };
    connect(tree, &QTreeWidget::itemClicked, this, openTreeChapter);
    connect(tree, &QTreeWidget::itemActivated, this, openTreeChapter);

    splitter->addWidget(leftPanel);

    // Central parchment

    auto *centrePanel = new QFrame;
    centrePanel->setObjectName("parchmentFrame");

    auto *centreLayout = new QVBoxLayout(centrePanel);

    for (auto *panel : {leftPanel, centrePanel})
        panel->layout()->setProperty("workspacePanelLayout", true);

    workspaceTitle = new CathedralHeading;
    workspaceTitle->setText("Scriptures");
    workspaceTitle->setObjectName("workspaceTitle");
    workspaceTitle->setTextFormat(Qt::PlainText);
    workspaceTitle->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    workspaceContent = new ScriptureReader;
    styleScriptureBrowser(*workspaceContent);
    workspaceContent->setAccessibleName("Scripture reader");

    centreLayout->addWidget(workspaceTitle);
    auto *researchControls = new QHBoxLayout;
    researchControls->setContentsMargins(0, 0, 0, 0);
    researchControls->setSpacing(4);
    researchBack = new QPushButton("Back");
    researchForward = new QPushButton("Forward");
    researchRecent = new QPushButton("Recent");
    auto *returnTo = new QPushButton("Scripture");
    returnTo->setObjectName("returnToScripture");
    returnTo->setAccessibleName("Return to Scripture");
    returnTo->setToolTip("Return to Scripture");
    for (auto *button : {researchBack, researchForward, researchRecent, returnTo})
        researchControls->addWidget(button);
    auto *researchBar = new QWidget;
    researchBar->setObjectName("researchControls");
    researchBar->setLayout(researchControls);
    statusBar()->addPermanentWidget(researchBar);
    scriptureStatus = new QLabel;
    scriptureStatus->setObjectName("scriptureStatus");
    scriptureStatus->setAccessibleName("Current Scripture reference");
    statusBar()->insertPermanentWidget(0, scriptureStatus);
    scriptureStatus->hide();
    auto step = [this](int direction) {
        captureResearchStop();
        const auto *stop = direction < 0 ? navigation.back() : navigation.forward();
        if (stop && displayTarget(*stop)) navigation.move(direction);
        updateResearchControls();
    };
    connect(researchBack, &QPushButton::clicked, this, [=] { step(-1); });
    connect(researchForward, &QPushButton::clicked, this, [=] { step(1); });
    connect(returnTo, &QPushButton::clicked, this, [this] {
        if (activeWorkspace != "Scriptures" && lastScripture.target.valid()) navigate(lastScripture);
    });
    connect(researchRecent, &QPushButton::clicked, this, [this] {
        QMenu menu;
        for (const auto &stop : navigation.recent()) {
            auto *action = menu.addAction(stop.label);
            connect(action, &QAction::triggered, this, [this, stop] { navigate(stop); });
        }
        menu.exec(researchRecent->mapToGlobal(QPoint(0, researchRecent->height())));
    });
    readerBar = new QWidget;
    auto *readerRows = new QVBoxLayout(readerBar);
    readerRows->setContentsMargins(0, 0, 0, 0);
    auto *controls = new QHBoxLayout;
    readerRows->addLayout(controls);
    controls->setObjectName("chapterControls");
    controls->setContentsMargins(0,0,0,0);
    previous = new QPushButton("Previous");
    next = new QPushButton("Next");
    translations = new QComboBox;
    translations->setAccessibleName("Primary translation");
    translations->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    controls->addWidget(previous);
    auto *reference = new QPushButton("Go to reference");
    connect(reference, &QPushButton::clicked, this, &MainWindow::gotoReference);
    controls->addWidget(reference, 1);
    controls->addWidget(next);
    configureReader(*controls);
    centreLayout->addWidget(readerBar);
    parallelWorkspace = new ParallelWorkspace(engine, workspaceContent, centrePanel);
    auto *comparisonControls = new QHBoxLayout;
    readerRows->addLayout(comparisonControls);
    comparisonControls->setObjectName("editionControls");
    parallelToggle = new QPushButton("Parallel Reading");
    parallelToggle->setObjectName("parallelReadingToggle");
    parallelToggle->setCheckable(true);
    parallelToggle->setChecked(QSettings().value("reader/parallel", false).toBool());
    controls->addWidget(parallelToggle);
    comparisonControls->addWidget(translations, 1);
    comparisonControls->addWidget(parallelWorkspace->comparisonSelector(), 1);
    for (auto *selector : {translations, parallelWorkspace->comparisonSelector()}) {
        connect(selector, &QComboBox::currentTextChanged, selector, &QComboBox::setToolTip);
        selector->setToolTip(selector->currentText());
    }
    centreLayout->addWidget(parallelWorkspace, 1);
    auto atlasData = qEnvironmentVariable("TESTAMENT_ATLAS_DATASET");
    if (atlasData.isEmpty()) atlasData = runtimeResourceRoot() + "/data/datasets/openbible-atlas.sqlite";
    atlasWorkspace = new AtlasWorkspace(atlasData, runtimeResourceRoot() +
                                        "/resources/research/natural-earth-coastline.json", centrePanel);
    atlasWorkspace->openChapter = [this](const QString &book, int chapter) { openReference({book, chapter, {}, {}}); };
    atlasWorkspace->openEvidence=[this](const AtlasReference &ref) {
        openStudyPassage({"engwebp",ref.book,ref.chapter,ref.firstVerse});
    };
    centreLayout->addWidget(atlasWorkspace, 1);
    auto lexiconData = qEnvironmentVariable("TESTAMENT_LEXICON_DATASET");
    if (lexiconData.isEmpty()) lexiconData = runtimeResourceRoot() + "/data/datasets/strongs-lexicon.sqlite";
    lexiconWorkspace = new LexiconWorkspace(lexiconData, centrePanel);
    centreLayout->addWidget(lexiconWorkspace, 1);
    referenceDatabase = runtimeResourceRoot() + "/data/datasets/ccel-reference.sqlite";
    const auto fullReference = runtimeResourceRoot() + "/data/datasets/ccel-reference-full.sqlite";
    if (QFileInfo(fullReference).isFile()) referenceDatabase = fullReference;
    const auto expandedReference=runtimeResourceRoot()+"/data/datasets/ccel-reference-06b.sqlite";
    if (QFileInfo(expandedReference).isFile()) referenceDatabase=expandedReference;
    const auto optionalReference = qEnvironmentVariable("TESTAMENT_REFERENCE_DATASET");
    if (!optionalReference.isEmpty()) referenceDatabase = optionalReference;
    referenceWorkspace = new ReferenceWorkspace(referenceDatabase, centrePanel);
    referenceWorkspace->openChapter = [this](const QString &book, int chapter) {
        openReference({book, chapter, {}, {}});
    };
    referenceWorkspace->openCitation = [this](const QString &citation) {
        const auto ref = engine.reference(citation);
        if (ref.chapter <= 0) {
            statusBar()->showMessage(ref.problem.isEmpty() ? tr("This publisher citation could not be resolved.")
                                                           : ref.problem,5000);
            return;
        }
        openStudyPassage(studyPassage(translations->currentData().toString(),ref));
    };
    centreLayout->addWidget(referenceWorkspace, 1);
    hebrewWorkspace = new HebrewWorkspace(runtimeResourceRoot() + "/resources/sources/oshb/Ruth.xml", centrePanel);
    hebrewWorkspace->openLexical = [this](const QString &id) {
        navigate({savedResearchTarget("Lexicon",id), id});
    };
    centreLayout->addWidget(hebrewWorkspace,1);
    galleryWorkspace = new GalleryWorkspace(centrePanel);
    centreLayout->addWidget(galleryWorkspace,1);
    mediaWorkspace = new MediaWorkspace(engine,centrePanel);
    centreLayout->addWidget(mediaWorkspace,1);
    auto *mediaControls=new QWidget;
    mediaControls->setObjectName("nowPlayingBar");
    auto *mediaBar=new QHBoxLayout(mediaControls);
    mediaBar->setContentsMargins(0,0,0,0);
    auto *nowPlaying=new QLabel;
    nowPlaying->setTextFormat(Qt::PlainText);
    nowPlaying->setAccessibleName("Now Playing");
    nowPlaying->setMaximumWidth(160);
    using namespace MediaControls;
    auto *mediaPause=button("nowPlayingPause",Symbol::Play,"Resume media");
    auto *mediaStop=button("nowPlayingStop",Symbol::Stop,"Stop media");
    mediaBar->addWidget(nowPlaying);
    mediaBar->addWidget(mediaPause);
    mediaBar->addWidget(mediaStop);
    statusBar()->addPermanentWidget(mediaControls);
    mediaControls->hide();
    connect(mediaPause,&QToolButton::clicked,mediaWorkspace,&MediaWorkspace::togglePlayback);
    connect(mediaStop,&QToolButton::clicked,mediaWorkspace,&MediaWorkspace::stopPlayback);
    connect(&mediaWorkspace->playback(),&MediaPlayer::updated,this,[=,this] {
        const auto state=mediaWorkspace->playback().state();
        const bool playing=state==MediaPlayer::State::Playing;
        const bool active=playing || state==MediaPlayer::State::Paused;
        mediaControls->setVisible(active && !mediaWorkspace->isVisible());
        if (!active) return;
        const auto title=mediaWorkspace->nowPlaying();
        nowPlaying->setText(nowPlaying->fontMetrics().elidedText(title,Qt::ElideRight,160));
        nowPlaying->setToolTip(title);
        const QString label=playing ? "Pause media" : "Resume media";
        if (mediaPause->accessibleName()!=label) describe(mediaPause,playing ? Symbol::Pause : Symbol::Play,label);
    });
    mailWorkspace = new MailWorkspace(centrePanel);
    mailWorkspace->openScripture = [this](const QString &text) {
        const auto reference = engine.reference(detectScriptureReference(engine, text));
        if (!reference.chapter) return false;
        openReference(reference);
        return true;
    };
    centreLayout->addWidget(mailWorkspace, 1);
    fellowshipWorkspace = new FellowshipWorkspace(engine,centrePanel);
    fellowshipWorkspace->openPassage = [this](const QString &id,const ScriptureReference &ref) {
        openStudyPassage(studyPassage(id,ref));
    };
    fellowshipWorkspace->savePassage = [this](const QString &id,const ScriptureReference &ref) {
        studyWorkspace->addToCollection(studyPassage(id,ref));
    };
    fellowshipWorkspace->openConnections = [this](const QString &id,const ScriptureReference &ref) {
        connectionPassage=studyPassage(id,ref);
        openWorkspace("Connections");
    };
    centreLayout->addWidget(fellowshipWorkspace,1);
    bbsWorkspace = new BbsWorkspace(centrePanel);
    centreLayout->addWidget(bbsWorkspace,1);
    downloadsWorkspace=new DownloadsWorkspace(centrePanel);
#ifdef TESTAMENT_WEBENGINE
    browserHost = new QWidget(centrePanel);
    auto *browserLayout = new QVBoxLayout(browserHost);
    browserLayout->setContentsMargins(0, 0, 0, 0);
    centreLayout->addWidget(browserHost, 1);
    browserHost->hide();
#endif

    downloadsWorkspace->setObjectName("downloadsWorkspace");
    centreLayout->addWidget(downloadsWorkspace,1);
    fellowshipWorkspace->saveNewsQuotation=[this](const ScriptureReference &ref,const QString &text,const QString &key) {
        studyWorkspace->addToCollection(studyPassage("engwebp",ref),text,key);
    };
    fellowshipWorkspace->queueNewsArticle=[this](const QString &host,int port,const QString &group,const QString &articleId,const QString &subject,int selection) {
        const auto id=downloadsWorkspace->queue.addNewsArticle(host,port,group,articleId,subject,selection);
        if (id.isEmpty()) return false;
        openWorkspace("Downloads");
        downloadsWorkspace->openJob(id);
        return true;
    };
    mailWorkspace->acceptAttachment = [this](const NewsAttachment &attachment) {
        const auto id = downloadsWorkspace->queue.addMailAttachment(attachment.filename, attachment.bytes);
        if (id.isEmpty() || !downloadsWorkspace->queue.start(id)) return false;
        openWorkspace("Downloads");
        downloadsWorkspace->openJob(id);
        return true;
    };
    fellowshipWorkspace->queueXmppAttachment=[this](const QString &name,const QByteArray &bytes) {
        const auto id=downloadsWorkspace->queue.addXmppAttachment(name,bytes);
        if (id.isEmpty() || !downloadsWorkspace->queue.start(id)) return false;
        openWorkspace("Downloads");
        downloadsWorkspace->openJob(id);
        return true;
    };
    fellowshipWorkspace->queueNewsAttachment=[this](const QString &source,const NewsAttachment &attachment) {
        const auto id=downloadsWorkspace->queue.addNewsAttachment(
            attachment.filename,source,attachment.encoding+" • "+attachment.integrity,attachment.bytes);
        if (id.isEmpty()) return false;
        openWorkspace("Downloads");
        downloadsWorkspace->openJob(id);
        return true;
    };
    fellowshipWorkspace->acceptTransfer=[this](const DccOffer &offer) {
        const auto id=downloadsWorkspace->queue.addDcc(offer);
        if (id.isEmpty() || !downloadsWorkspace->queue.start(id)) return false;
        openWorkspace("Downloads");
        return true;
    };
    fellowshipWorkspace->trackXdcc=[this](const QString &bot,const QString &network,int pack,const QString &name) {
        if (pack<0) downloadsWorkspace->queue.cancelXdcc(bot,network);
        else downloadsWorkspace->queue.requestXdcc(bot,network,pack,name);
    };
    fellowshipWorkspace->noteXdccQueue=[this](const QString &bot,const QString &network,const QString &notice) {
        downloadsWorkspace->queue.noteXdccQueue(bot,network,notice);
    };
    fellowshipWorkspace->queueEnclosure=[this](const QUrl &url) {
        if (!TransferQueue::validUrl(url)) return;
        if (url.scheme()=="http" && QMessageBox::question(this,"Unencrypted podcast source",
            "Queue this unencrypted HTTP source?",QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes) return;
        const auto id=downloadsWorkspace->queue.addUrl(url);
        if (id.isEmpty()) return;
        openWorkspace("Downloads");
        downloadsWorkspace->openJob(id);
    };
    mediaWorkspace->queueEnclosure=fellowshipWorkspace->queueEnclosure;
    mediaWorkspace->queueReviewedMedia=[this](const QUrl &url,const QString &digest,qint64 size) {
        const auto id=downloadsWorkspace->queue.addUrl(url,digest,false,size);
        if (!id.isEmpty()) { openWorkspace("Downloads"); downloadsWorkspace->openJob(id); }
    };
    mediaWorkspace->openPassage=[this](const StudyPassage &p) { openStudyPassage(p); };
    mediaWorkspace->currentPassage=[this] {
        const auto chapter=chapters.value(current);
        return StudyPassage{translations->currentData().toString(),chapter.book,chapter.chapter};
    };
    downloadsWorkspace->saveResource=[this](const TransferJob &job) {
        studyWorkspace->addResearch({"Download",job.id,job.name,job.source+" • SHA-256 "+job.digest+" • authenticity unverified"});
    };
    auto *transferIndicator=new QToolButton;
    transferIndicator->setText("Downloads");
    transferIndicator->setObjectName("transferStatus");
    transferIndicator->setAccessibleName("Open Downloads");
    transferIndicator->setToolTip("Open Downloads");
    transferIndicator->setFixedHeight(20);
    statusBar()->addPermanentWidget(transferIndicator);
    connect(transferIndicator,&QToolButton::clicked,this,[this] { openWorkspace("Downloads"); });
    connect(&downloadsWorkspace->queue,&TransferQueue::changed,this,[this,transferIndicator] {
        const int active=downloadsWorkspace->queue.activeCount();
        const auto text = active ? QString("Transfers (%1)").arg(active) : QString("Downloads");
        transferIndicator->setText(text);
        transferIndicator->setToolTip(text);
    });
    parallelWorkspace->chapterHighlights = [this](const QString &id, const ScriptureChapter &chapter) {
        return chapterHighlights(id, chapter);
    };
    parallelWorkspace->verseActions = [this](QMenu &menu, const QString &id,
                                             const ScriptureChapter &chapter,
                                             const QPair<QString, QString> &verse) {
        appendVerseActions(menu, id, chapter, verse);
    };
    connect(parallelToggle, &QPushButton::toggled, this, &MainWindow::setParallelReading);
    connect(previous, &QPushButton::clicked, this, [this]{ navigateChapter(current-1); });
    connect(next, &QPushButton::clicked, this, [this]{ navigateChapter(current+1); });
    connect(translations, &QComboBox::currentIndexChanged, this, [this](int) {
        captureResearchStop();
        loadTranslation(parallelToggle->isChecked() ? chapters.value(current) : ScriptureChapter{});
        if (current >= 0) {
            const auto &chapter = chapters.at(current);
            const StudyPassage p{translations->currentData().toString(), chapter.book, chapter.chapter};
            navigation.visit({{ResearchKind::Chapter, p.translation, {}, p.book, {}, {}, p.chapter},
                              passageCitation(p)});
            updateResearchControls();
        }
    });

    splitter->addWidget(centrePanel);

    // Study Buddy panel

    auto *rightPanel = new QFrame;
    buddyPanel = rightPanel;
    rightPanel->setObjectName("woodPanel");
    rightPanel->setAccessibleName(tr("Study Buddy"));

    auto *rightLayout = new QVBoxLayout(rightPanel);
    rightLayout->setProperty("workspacePanelLayout", true);

    auto *buddyTitle = new QLabel("STUDY BUDDY");
    buddyTitle->setObjectName("panelTitle");

    auto *buddyIcon = new QLabel(
        QString::fromUtf8("✝")
    );

    buddyIcon->setObjectName("buddyIcon");
    showBuddyPortrait(*buddyIcon, buddyPose);
    buddyIcon->setAlignment(Qt::AlignCenter);

    buddyMessage = new QLabel(StudyBuddy::welcome());
    buddyMessage->setObjectName("buddyMessage");
    buddyMessage->setTextFormat(Qt::PlainText);
    buddyMessage->setWordWrap(true);
    auto *dismissBuddy = new QPushButton("Dismiss tip");
    dismissBuddy->setObjectName("dismissStudyBuddyTip");
    connect(dismissBuddy, &QPushButton::clicked, this, [this] {
        setBuddyTip(QString{}, BuddyPose::Idle);
    });
    auto *hideBuddy = new QPushButton("Hide Study Buddy");
    connect(hideBuddy, &QPushButton::clicked, this, [this] { setBuddyVisible(false); });

    rightLayout->addWidget(buddyTitle);
    rightLayout->addWidget(buddyIcon);
    rightLayout->addWidget(buddyMessage);
    rightLayout->addStretch();
    rightLayout->addWidget(dismissBuddy);
    rightLayout->addWidget(hideBuddy);

    splitter->addWidget(rightPanel);

    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setStretchFactor(2, 0);

    splitter->setSizes({220, 940, 260});

    workspaceBody = new QWidget;
    auto *body = new QHBoxLayout(workspaceBody);
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(4);
    body->addWidget(splitter, 1);
    compactBuddy = makeEmbeddedBuddy();
    compactBuddy->setObjectName("compactStudyBuddy");
    compactBuddy->setProperty("cathedralFrameless",true);
    compactBuddy->hide();
    workspaceLayout->addWidget(compactBuddy);
    workspaceLayout->addWidget(workspaceBody, 1);
    welcomePage = new CathedralPanel;
    welcomePage->setObjectName("monasteryWelcome");
    auto *welcomeScene = new QVBoxLayout(welcomePage);
    welcomeScene->setContentsMargins(0, 0, 0, 0);
    welcomeScene->setSpacing(12);
    courtyardArtwork = new CourtyardScene;
    courtyardArtwork->scriptureText = [this](const CompanionPassage &passage) {
        const auto readVerse = [&passage](ScriptureEngine &source) {
            for (const auto &[label, text] : source.readChapter("engwebp", {passage.book, {}, {}, 0, passage.chapter}))
                if (label == QString::number(passage.verse)) return text.simplified();
            return QString{};
        };
        auto text = readVerse(engine);
        if (!text.isEmpty()) return text;
        ScriptureEngine bundled;
        if (bundled.open((runtimeResourceRoot() + "/data/scripture/scripture.sqlite"))) return readVerse(bundled);
        return QString{};
    };
    welcomeScene->addWidget(courtyardArtwork, 1);
    wordsOfJesus = new WordsOfJesus(engine);
    courtyardArtwork->setDevotional(wordsOfJesus);
    connect(wordsOfJesus->refreshButton(), &QToolButton::clicked, wordsOfJesus, &WordsOfJesus::selectNext);
    connect(wordsOfJesus->referenceButton(), &QPushButton::clicked, this, [this] {
        const auto &excerpt = wordsOfJesus->excerpt();
        if (excerpt.wordingFrom(engine).isEmpty()) {
            const QString bundled = (runtimeResourceRoot() + "/data/scripture/scripture.sqlite");
            if (!activateScriptureDatabase(bundled) || excerpt.wordingFrom(engine).isEmpty()) {
                statusBar()->showMessage(tr("The World English Bible reader is unavailable."), 5000);
                return;
            }
            for (const auto &book : engine.books()) bookNames.insert(book.book, book.name);
        }
        openStudyPassage({JesusExcerpt::translation(), excerpt.book, excerpt.chapter,
                          QString::number(excerpt.first),
                          excerpt.first == excerpt.last ? QString{} : QString::number(excerpt.last)});
    });
    for (const auto &workspace : workspaceGroups()) {
        const auto key = QKeySequence(QString("Alt+%1").arg(workspace.shortcutNumber));
        auto *shortcut = new QShortcut(key, this);
        shortcut->setAutoRepeat(false);
        connect(shortcut, &QShortcut::activated, primaryButtons.value(workspace.title), &QToolButton::click);
    }
    homeBuddy = makeEmbeddedBuddy();
    homeBuddy->setObjectName("homeStudyBuddy");
    homeBuddy->setMaximumWidth(500);
    welcomeScene->addWidget(homeBuddy, 0, Qt::AlignHCenter);

    welcomePage->hide();
    layout->addWidget(welcomePage, 1);
    auto *shell = new QWidget;
    auto *shellLayout = new QVBoxLayout(shell);
    shellLayout->setContentsMargins(0,0,0,0);
    shellLayout->setSpacing(0);
    shellLayout->addWidget(cathedralHeader);
    auto *shellRow = new QWidget;
    auto *rowLayout = new QHBoxLayout(shellRow);
    rowLayout->setContentsMargins(0,0,0,0);
    rowLayout->setSpacing(0);
    cathedralRail = new CathedralRail;
    cathedralRail->hide();
    rowLayout->addWidget(cathedralRail);
    rowLayout->addWidget(root,1);
    shellLayout->addWidget(shellRow,1);
    setCentralWidget(shell);

    connect(statusBar(), &QStatusBar::messageChanged, statusBar(), &QStatusBar::setToolTip);
    statusBar()->showMessage("Local workspace");

    QFile mappingFile(runtimeResourceRoot() + "/resources/research/versification/joel-v1.json");
    if (mappingFile.open(QIODevice::ReadOnly)) verseMappings.load(mappingFile.read(2 * 1024 * 1024 + 1));
    QString path = qEnvironmentVariable("TESTAMENT_SCRIPTURE_DB");
    if (path.isEmpty()) {
        const auto directory = runtimeResourceRoot() + "/data/scripture/";
        for (const auto &name : {"scripture-sprint05-segond.sqlite", "scripture-sprint05-oshb.sqlite", "scripture-sprint05.sqlite", "scripture-web-asv-ylt-darby-webster.sqlite", "scripture-web-asv-ylt-darby.sqlite", "scripture-web-asv-ylt.sqlite", "scripture-web-asv.sqlite", "scripture.sqlite"}) {
            path = directory + name;
            if (QFileInfo(path).isFile()) break;
        }
    }
    const auto baselinePath = path;
    const auto profile = QFileInfo(QSettings().fileName()).absolutePath();
    const auto snapshotName = scriptureSnapshotName(baselinePath);
    const auto installedPath = snapshotName.isEmpty() ? QString{} : profile + "/scripture/" + snapshotName;
    if (!installedPath.isEmpty() && QFileInfo(installedPath).isFile() && !QFileInfo(installedPath).isSymLink())
        path = installedPath;
    activeScriptureSource = path;
    QString collectionError;
    const auto managedScripture = managedScriptureDatabase(path, collectionError);
    if (!managedScripture.isEmpty()) path = managedScripture;
    else if (!collectionError.isEmpty()) qWarning().noquote() << collectionError;
    downloadsWorkspace->importResource=[this, baselinePath, installedPath](const QString &path,const QString &format,const TransferJob &job) {
        if (job.digest == reviewedScriptureDigest()) {
            if (QMessageBox::question(this, "Install Reina Valera 1909",
                "Install the 66-book eBible.org edition (public domain) in this profile? "
                "It will appear in Scriptures and Search when installation finishes.",
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                return false;
            QString error;
            if (!installReviewedScripture(path, baselinePath, installedPath, error)) {
                QMessageBox::warning(this, "Scripture installation", error);
                return false;
            }
            statusBar()->showMessage(activateScriptureDatabase(installedPath) ?
                "Reina Valera 1909 installed and available." :
                "Reina Valera 1909 installed. Restart Testament to activate it.",6000);
            return true;
        }
        if (isReviewedGlossaryDigest(job.digest)) {
            if (!libraryWorkspace->importReviewedGlossary(path)) return false;
            openWorkspace("Library");
            return true;
        }
        if (format=="Testament text pack") {
            if (!libraryWorkspace->importPack(path)) return false;
            openWorkspace("Library");
            return true;
        }
        if (format=="Gallery image") {
            if (!galleryWorkspace->importFile(path,job.source)) return false;
            openWorkspace("Gallery");
            return true;
        }
        if (format=="Media recording") {
            QMessageBox box(QMessageBox::Question,"Import staged recording",
                job.name+"\n"+job.source+"\nRights and authenticity unverified. Add a reference in Media?",
                QMessageBox::Yes|QMessageBox::No,this);
            box.setTextFormat(Qt::PlainText);
            box.setDefaultButton(QMessageBox::No);
            if (box.exec()!=QMessageBox::Yes || !mediaWorkspace->importFile(path,job.source,job.digest)) return false;
            openWorkspace("Media");
            return true;
        }
        return false;
    };
    searchWorkspace = new SearchWorkspace(path, centrePanel);
    searchWorkspace->setObjectName("searchWorkspace");
    centreLayout->addWidget(searchWorkspace, 1);
    QString personalPath = qEnvironmentVariable("TESTAMENT_PERSONAL_DB");
    if (personalPath.isEmpty()) personalPath = runtimeUserPath("data/personal/personal.sqlite");
    if (startup) startup(tr("Opening personal Study storage…"));
    personal.open(personalPath);
    studyWorkspace = new StudyWorkspace(personal, centrePanel);
    studyWorkspace->citation = [this](const StudyPassage &passage) { return passageCitation(passage); };
    studyWorkspace->currentPassage = [this]() -> StudyPassage {
        if (current < 0 || !translations) return {"journal", "GEN", 1, {}, {}};
        const auto chapter = chapters.value(current);
        const auto translation = translations->currentData().toString();
        if (translation.isEmpty() || chapter.book.isEmpty() || chapter.chapter <= 0)
            return {"journal", "GEN", 1, {}, {}};
        return {translation, chapter.book, chapter.chapter, {}, {}};
    };
    studyWorkspace->openStudyItem = [this](qint64 id, bool note) {
        navigate({{note ? ResearchKind::Note : ResearchKind::Collection, "testament:personal",
                   QString::number(id)}, note ? "Study note" : "Study collection"});
    };
    studyWorkspace->openResearch = [this](const ResearchReference &p) { openSavedResearch(p); };
    studyWorkspace->openPassage = [this](const StudyPassage &passage) { openStudyPassage(passage); };
    studyWorkspace->passageText = [this](const StudyPassage &passage) -> QString {
        if (passage.chapter <= 0 || passage.book.isEmpty()) return {};
        if (translations->findData(passage.translation) < 0)
            return "Scripture text unavailable: this edition is not installed. The saved reference is preserved.";
        const auto text = engine.passage(passage.translation, scriptureReference(passage));
        return text.error.isEmpty() ? text.plainText() : "Scripture text unavailable: " + text.error;
    };
    centreLayout->addWidget(studyWorkspace, 1);
    QString modulePath = qEnvironmentVariable("TESTAMENT_MODULE_DIR");
    if (modulePath.isEmpty()) modulePath = runtimeUserPath("modules/installed");
    auto connectionsData = qEnvironmentVariable("TESTAMENT_CONNECTIONS_DATASET");
    if (connectionsData.isEmpty())
        connectionsData = runtimeResourceRoot() + "/data/datasets/openbible-connections.sqlite";
    libraryWorkspace = new LibraryWorkspace(path, modulePath, centrePanel);
    libraryWorkspace->manageScripture = [this, baselinePath, installedPath] {
        const auto archive = installedPath + ".archived";
        const QFileInfo active(installedPath), inactive(archive);
        const bool restoring = !active.exists() && inactive.isFile() && !inactive.isSymLink();
        if (installedPath.isEmpty() || active.isSymLink() || inactive.isSymLink() ||
            (!restoring && (!active.isFile() || inactive.exists()))) {
            QMessageBox::information(this,"Reina Valera 1909","No managed snapshot is available to archive or restore.");
            return;
        }
        if (searchWorkspace->busy()) {
            QMessageBox::information(this,"Reina Valera 1909","Wait for the Scripture search to finish before changing editions.");
            return;
        }
        if (QMessageBox::question(this,"Reina Valera 1909",
            restoring ? "Restore this translation?" :
                        "Archive this translation? Its Study references and edition file will be retained.",
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)
            return;
        if (searchWorkspace->busy()) return;
        if (!restoring && !activateScriptureDatabase(baselinePath)) {
            QMessageBox::warning(this,"Reina Valera 1909","Could not reopen the baseline database.");
            return;
        }
        if (!QFile::rename(restoring ? archive : installedPath,restoring ? installedPath : archive)) {
            if (!restoring) activateScriptureDatabase(installedPath);
            QMessageBox::warning(this,"Reina Valera 1909","Could not change the snapshot state.");
            return;
        }
        if (restoring && !activateScriptureDatabase(installedPath)) {
            const bool rolledBack=QFile::rename(installedPath,archive);
            QMessageBox::warning(this,"Reina Valera 1909",rolledBack ?
                "Could not activate this translation. The archive was retained." :
                "Could not activate this translation or restore its archived state.");
            return;
        }
        statusBar()->showMessage(restoring ? "Reina Valera 1909 restored." : "Reina Valera 1909 archived.",5000);
    };

    libraryWorkspace->saveTextReference=[this](const LocalModule &module) {
        studyWorkspace->addResearch({"Library text",module.id,module.name,module.source+" • "+module.license});
    };
    libraryWorkspace->openTextReference=[this](const QString &text) {
        const auto ref=engine.reference(detectScriptureReference(engine,text));
        if (ref.chapter) openStudyPassage(studyPassage("engwebp",ref));
    };
    libraryWorkspace->queueCatalogResource=[this](const QUrl &url,const QString &digest,qint64 bytes) {
        if (url.scheme()!="https") return;
        const auto id=downloadsWorkspace->queue.addUrl(url,digest,false,bytes);
        if (id.isEmpty()) {
            QMessageBox::warning(this,"Library","Could not queue the catalog source.");
            return;
        }
        openWorkspace("Downloads");
        downloadsWorkspace->openJob(id);
    };
    libraryWorkspace->manageReviewedCollections = [this] {
        ::manageReviewedCollections(this, [this](const QString &id) {
            if (id == "step-greek") openWorkspace("Lexicon");
            else {
                openWorkspace(id == "smith" ? "Dictionary" : "Commentary");
                referenceWorkspace->setModule(id);
            }
        }, [this] {
            if (!activateScriptureDatabase(activeScriptureSource))
                statusBar()->showMessage(tr("Scripture collection saved. Restart Testament to refresh the reader."), 6500);
            else statusBar()->showMessage(tr("Scripture collections refreshed."), 5000);
        });
    };
    libraryWorkspace->queueResource=[this] { if (downloadsWorkspace->queueUrl()) openWorkspace("Downloads"); };
    const auto excerptPath=runtimeResourceRoot()+"/resources/research/scripture-excerpts-06i.json";
    libraryWorkspace->loadCatalog(runtimeResourceRoot() + "/resources/catalog/research.json",
        {{"openbible-connections", connectionsData}, {"openbible-atlas", atlasData}, {"strongs-lexicon", lexiconData},
         {"web-lineages-06i",excerptPath},{"web-chronicles-06i",excerptPath}});
    libraryWorkspace->openResource = [this](const QString &workspace) {
        openWorkspace(workspace);
        if (workspace == "Connections") connectionTabs->setCurrentWidget(sourcedConnections);
    };
    centreLayout->addWidget(libraryWorkspace, 1);

    auto researchPath = qEnvironmentVariable("TESTAMENT_CONNECTIONS_DB");
    if (researchPath.isEmpty())
        researchPath = runtimeUserPath("data/research/connections.sqlite");
    connectionsWorkspace = new ConnectionsWorkspace(engine, researchPath, centrePanel);
    connectionsWorkspace->citation = [this](const StudyPassage &p) { return passageCitation(p); };
    connectionsWorkspace->openPassage = [this](const StudyPassage &p) { openStudyPassage(p); };
    connectionsWorkspace->saveConnection = [this](const PassageConnection &entry) {
        auto fields = [](const StudyPassage &p) {
            return QJsonArray{p.translation, p.book, p.chapter, p.firstVerse, p.lastVerse, p.endChapter};
        };
        const QJsonArray identity{fields(entry.source), fields(entry.target), entry.category, entry.attribution,
                                  entry.verification, entry.datasetVersion, entry.license,
                                  entry.evidence, entry.editorialNotes};
        const auto payload = QJsonDocument(identity).toJson(QJsonDocument::Compact);
        const auto key = QString::fromLatin1(QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex());
        QString content = passageCitation(entry.source) + " → " + passageCitation(entry.target) +
                          "\n" + entry.category + " • " + entry.attribution + " • " + entry.verification +
                          "\n" + entry.license;
        if (!entry.datasetVersion.isEmpty()) content += "\nDataset • " + entry.datasetVersion;
        if (!entry.evidence.isEmpty()) content += "\nEvidence • " + entry.evidence;
        if (!entry.editorialNotes.isEmpty()) content += "\nNotes • " + entry.editorialNotes;
        studyWorkspace->addToCollection(entry.target, content, key);
    };
    connectionTabs = new QTabWidget;
    connectionTabs->addTab(connectionsWorkspace, "Personal connections");
    centreLayout->addWidget(connectionTabs, 1);
    configureBuddySettings();
    centreLayout->addWidget(settingsWorkspace, 1);
    searchWorkspace->searchLibrary = [this](const QString &query) { return libraryWorkspace->findInstalledText(query); };
    searchWorkspace->openLibraryText = [this](const QString &id) {
        navigate({savedResearchTarget("Library text",id),"Library text"});
    };
    searchWorkspace->searched = [this](const QString &query) { sendStudyEvent(StudyEvent::Search, query); };
    libraryWorkspace->installedModule = [this](const QString &module) { sendStudyEvent(StudyEvent::Module, module); };
    studyWorkspace->noteSaved = [this](const StudyPassage &p) { sendStudyEvent(StudyEvent::Note, passageCitation(p)); };
    searchWorkspace->openHit = [this](const SearchHit &hit) {
        openStudyPassage({hit.translation, hit.book, hit.chapter.toInt(), hit.verse});
    };
    auto *find = new QShortcut(QKeySequence::Find, this);
    connect(find, &QShortcut::activated, this, [this] { openWorkspace("Search"); });
    if (startup) startup(tr("Loading the Scripture index…"));
    if (engine.open(path)) {
        for (const auto &book : engine.books()) bookNames.insert(book.book, book.name);
        QSignalBlocker blocker(translations);
        for (const auto &t : engine.translations()) translations->addItem(t.second, t.first);
        int saved = translations->findData(QSettings().value("reader/translation", "engwebp"));
        translations->setCurrentIndex(saved < 0 ? 0 : saved);
        loadTranslation();
    }
    sourcedConnections = new SourcedConnectionsWorkspace(engine, connectionsData, connectionTabs);
    sourcedConnections->openChapter = [this](const QString &book, int chapter, const QString &verse) {
        openReference({book, chapter, verse, {}});
    };
    connectionTabs->addTab(sourcedConnections, "Sourced cross-references");
    genealogies = new ExcerptsWorkspace(engine, excerptPath, true, centrePanel);
    chronicles = new ExcerptsWorkspace(engine, excerptPath, false, centrePanel);
    for (auto *workspace : {genealogies, chronicles}) {
        workspace->openScripture = [this](const QString &edition, const ScriptureReference &ref) {
            openStudyPassage(studyPassage(edition,ref));
        };
        workspace->openPlaces=[this](const ScriptureReference &ref) {
            navigate({{ResearchKind::Workspace,"engwebp","Atlas",ref.book,{},{},ref.chapter},
                      "Atlas • "+passageCitation({"engwebp",ref.book,ref.chapter})});
        };
        centreLayout->addWidget(workspace, 1);
    }
    auto saveResearch = [this](const ResearchReference &reference) { studyWorkspace->addResearch(reference); };
    sourcedConnections->saveResearch = saveResearch;
    atlasWorkspace->saveResearch = saveResearch;
    lexiconWorkspace->saveResearch = saveResearch;
    referenceWorkspace->saveResearch = saveResearch;
    mediaWorkspace->saveResearch = saveResearch;
    galleryWorkspace->saveResearch = saveResearch;
    genealogies->saveResearch = saveResearch;
    chronicles->saveResearch = saveResearch;
    openWorkspace("Scriptures");
}

void MainWindow::updateWorkspaceNavigation(const QString &name, bool recordVisit)
{
    if (locationShortcut) locationShortcut->setEnabled(name == "Scriptures" || name == "Browser");
    if (scriptureFindShortcut) scriptureFindShortcut->setEnabled(name == "Scriptures" || name == "Search");
    for (const auto &workspace : workspaceGroups()) {
        const int currentSection = workspace.destinations.indexOf(name);
        if (currentSection < 0) continue;
        workspaceLastRoutes.insert(workspace.title, name);
        if (recordVisit && lastModernWorkspace != name) {
            lastModernWorkspace = name;
            QSettings().setValue("theme/lastWorkspace", name);
        }
        primaryButtons.value(workspace.title)->setChecked(true);
        const bool hasSections = workspace.destinations.size() > 1;
        workspaceTabs->setVisible(hasSections);
        if (!hasSections) return;

        const QSignalBlocker sync(workspaceTabs);
        if (workspaceTabs->tabData(0).toString() != workspace.destinations.first()) {
            while (workspaceTabs->count()) workspaceTabs->removeTab(workspaceTabs->count() - 1);
            for (const auto &destination : workspace.destinations) {
                const auto label = destination == "Scriptures" ? QStringLiteral("Reader") : destination;
                const int index = workspaceTabs->addTab(label);
                workspaceTabs->setTabData(index, destination);
                workspaceTabs->setAccessibleTabName(index, label);
            }
            workspaceTabs->setAccessibleDescription(workspace.title);
        }
        workspaceTabs->setCurrentIndex(currentSection);
        return;
    }
    workspaceTabs->hide();
    if (name == "Home" && illuminatedChrome) {
        primaryButtons.value("Home")->setChecked(true);
        return;
    }
    if (auto *button = qobject_cast<QToolButton *>(scriptureButton)) {
        auto *group = button->group();
        group->setExclusive(false);
        if (auto *checked = group->checkedButton()) checked->setChecked(false);
        group->setExclusive(true);
    }
}

void MainWindow::showWelcome() {
    if (activeWorkspace == "Home") return;
    captureResearchStop();
    activeWorkspace = "Home";
    setBuddyWorkspace(activeWorkspace);
    updateWorkspaceNavigation(activeWorkspace);
    statusBar()->clearMessage();
    updateWorkspaceLayout();
}

void MainWindow::displayWorkspace(const QString &name)
{
    if (activeWorkspace != name) setBuddyWorkspace(name);
    activeWorkspace = name;
    updateWorkspaceNavigation(name);
    workspaceTitle->setText(name);
    updateWorkspaceLayout();

    readerBar->setVisible(name == "Scriptures");
    readerProgress->setVisible(name == "Scriptures");
    searchWorkspace->setVisible(name == "Search");
    studyWorkspace->setVisible(name == "Study");
    libraryWorkspace->setVisible(name == "Library");
    connectionTabs->setVisible(name == "Connections");
    settingsWorkspace->setVisible(name == "Settings");
    atlasWorkspace->setVisible(name == "Atlas");
    lexiconWorkspace->setVisible(name == "Lexicon");
    referenceWorkspace->setVisible(name == "Dictionary" || name == "Commentary");
    hebrewWorkspace->setVisible(name == "Hebrew Scripture");
    galleryWorkspace->setVisible(name == "Gallery");
    mediaWorkspace->setVisible(name == "Media");
    fellowshipWorkspace->setVisible(name == "Fellowship");
    mailWorkspace->setVisible(name == "Mail");
    bbsWorkspace->setVisible(name == "Bulletin Boards");
    downloadsWorkspace->setVisible(name == "Downloads");
#ifdef TESTAMENT_WEBENGINE
    if (name == "Browser" && !browserWorkspace) {
        downloadsWorkspace->browserDownloads()->queueRecoverableLink = [this](const QUrl &url) {
            if (url.scheme() != "https" || !TransferQueue::mayRememberUrl(url)) return false;
            const auto id = downloadsWorkspace->queue.addUrl(url, {}, true);
            if (id.isEmpty()) return false;
            openWorkspace("Downloads");
            return downloadsWorkspace->openJob(id);
        };
        browserWorkspace = createBrowserWorkspace(downloadsWorkspace->browserDownloads(),
            runtimeResourceRoot() + "/resources/directory/christian.json", [this] {
                delete browserWorkspace;
                browserWorkspace = nullptr;
                openWorkspace("Scriptures");
            }, browserHost);
        browserHost->layout()->addWidget(browserWorkspace);
    }
    browserHost->setVisible(name == "Browser");
#endif

    genealogies->setVisible(name == "Genealogies");
    chronicles->setVisible(name == "Chronicles");
    parallelWorkspace->setVisible(name != "Browser" && name != "Downloads" && name != "Settings" && name != "Search" && name != "Study" &&
                                  name != "Library" && name != "Connections" && name != "Atlas" && name != "Lexicon" &&
                                  name != "Genealogies" && name != "Chronicles" && name != "Dictionary" && name != "Commentary" && name != "Hebrew Scripture" && name != "Media" && name != "Gallery" && name != "Fellowship" && name != "Bulletin Boards" && name != "Mail");
    parallelWorkspace->setParallel(name == "Scriptures" && parallelToggle->isChecked());
    if (name == "Help") {
        workspaceContent->setPlainText(
            "Testament • Iron Gate Labs\n"
            "Version " TESTAMENT_RELEASE_VERSION "\n\n"
            "Scripture, research, Library, Atlas and Study work offline.\n"
            "Fellowship, Mail, Browser and Downloads connect only when you ask them to.\n\n"
            "Go to a verse with a reference such as John 3:16 or Jn 3:16.\n"
            "Use Settings to change the Ornate Cathedral or Modern Cathedral theme, "
            "back up personal study data, and optionally configure a local AI endpoint.\n\n"
            "AI explanations, when enabled, are labeled and are never Scripture.");
        statusBar()->showMessage("Application help");
        return;
    }
    if (name == "Hebrew Scripture") {
        statusBar()->showMessage("Hebrew source reading • no English token alignment");
        return;
    }
    if (name == "Bulletin Boards") { statusBar()->showMessage("Bulletin Boards • Telnet"); return; }
    if (name == "Fellowship") {
        statusBar()->showMessage("Fellowship • IRC, RSS and Atom, Usenet");
        return;
    }
    if (name == "Browser") { statusBar()->showMessage("Browser • local profile"); return; }
    if (name == "Mail") { statusBar()->showMessage("Local mail"); return; }
    if (name == "Downloads") { statusBar()->showMessage("Local transfer queue"); return; }
    if (name == "Gallery") { statusBar()->showMessage("Local artwork gallery"); return; }
    if (name == "Media") { statusBar()->showMessage("Local media catalog"); return; }
    if (name == "Settings") {
        statusBar()->showMessage("Local settings");
        return;
    }
    if (name == "Genealogies" || name == "Chronicles") {
        statusBar()->showMessage("Local Scripture research excerpts");
        return;
    }
    if (name == "Lexicon") {
        statusBar()->showMessage("Offline Hebrew, Aramaic and Greek lexicon");
        return;
    }
    if (name == "Dictionary" || name == "Commentary") {
        referenceWorkspace->setModule(name == "Dictionary" ? "easton" : "henry");
        statusBar()->showMessage("Offline reference library");
        return;
    }
    if (name == "Atlas") {
        sendStudyEvent(StudyEvent::Atlas);
        atlasWorkspace->setScope(atlasScope.book, atlasScope.chapter);
        atlasScope = {};
        statusBar()->showMessage("Offline biblical geography");
        return;
    }
    if (name == "Connections") {
        sendStudyEvent(StudyEvent::Connections, passageCitation(connectionPassage));
        connectionsWorkspace->setPassage(connectionPassage);
        sourcedConnections->setChapter(connectionPassage.book, connectionPassage.chapter, connectionPassage.translation,
                                       connectionPassage.firstVerse);
        statusBar()->showMessage("Local Scripture connections");
        return;
    }
    if (name == "Library") {
        libraryWorkspace->refresh();
        statusBar()->showMessage("Offline resource library");
        return;
    }
    if (name == "Study") {
        studyWorkspace->refresh();
        statusBar()->showMessage("Local personal study");
        return;
    }
    if (name == "Search") {
        searchWorkspace->focusQuery();
        statusBar()->showMessage("Offline Scripture search");
        return;
    }
    if (name == "Scriptures") scriptureButton->setChecked(true);
    if (name == "Scriptures") {
        if (current >= 0) { showChapter(current); return; }
        workspaceContent->setPlainText("Scripture database unavailable or empty. " + engine.error());
        previous->setEnabled(false); next->setEnabled(false);
    }
    else
    {
        workspaceContent->setHtml(
            "<h1 align='center'>" +
            name.toHtmlEscaped() +
            "</h1><hr>"
            "<p align='center'>"
            "This workspace is under development."
            "</p>"
        );
    }

    statusBar()->showMessage(name + " | Development preview");
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    QSettings settings;

    settings.setValue(
        "window/geometry",
        saveGeometry()
    );

    QMainWindow::closeEvent(event);
}

bool MainWindow::activateScriptureDatabase(const QString &baseline)
{
    if (searchWorkspace->busy()) return false;
    QString error;
    const auto path = managedScriptureDatabase(baseline, error);
    if (path.isEmpty()) return false;
    ScriptureEngine probe;
    if (!probe.open(path) || probe.translations().isEmpty()) return false;
    const auto previous=translations->currentData();
    const auto passage=chapters.value(current);
    const int scroll=workspaceContent->verticalScrollBar()->value();
    const int secondaryScroll=parallelWorkspace->comparisonPosition();
    const auto secondary=parallelWorkspace->comparisonSelector()->currentData().toString();
    if (!engine.open(path)) return false;
    {
        const QSignalBlocker blocker(translations);
        translations->clear();
        for (const auto &entry : engine.translations()) translations->addItem(entry.second,entry.first);
        const int restored=translations->findData(previous);
        const int web=translations->findData("engwebp");
        translations->setCurrentIndex(restored>=0 ? restored : web>=0 ? web : 0);
    }
    parallelWorkspace->refreshEditions();
    const bool retained=translations->currentData()==previous;
    loadTranslation(retained ? passage : ScriptureChapter{});
    if (retained)
        parallelWorkspace->restorePosition(scroll,secondaryScroll,secondary);
    searchWorkspace->setScriptureDatabase(path);
    libraryWorkspace->setScriptureEditions(path);
    activeScriptureSource = baseline;
    return true;
}

void MainWindow::loadTranslation(const ScriptureChapter &passage) {
    QSettings settings;
    const auto key = "reader/locations/" + translations->currentData().toString() + '/';
    const bool legacy = settings.value("reader/translation", "engwebp") == translations->currentData();
    QString book = settings.value(key + "book", legacy ? settings.value("reader/book", "GEN")
                                                       : QVariant("GEN")).toString();
    int chapter = settings.value(key + "chapter", legacy ? settings.value("reader/chapter", 1)
                                                         : QVariant(1)).toInt();
    auto available = engine.chapters(translations->currentData().toString());
    if (passage.chapter > 0) {
        book = passage.book;
        chapter = passage.chapter;
        const auto found = std::any_of(available.cbegin(), available.cend(), [&](const auto &entry) {
            return entry.book == book && entry.chapter == chapter;
        });
        if (!found) {
            const QSignalBlocker blocker(translations);
            translations->setCurrentIndex(translations->findData(settings.value("reader/translation")));
            statusBar()->showMessage("Chapter unavailable in that primary translation.", 5000);
            return;
        }
    }
    chapters = std::move(available);
    tree->clear(); current = -1;
    auto *ot = new QTreeWidgetItem(tree, QStringList{"Old Testament"});
    auto *nt = new QTreeWidgetItem(tree, QStringList{"New Testament"});
    QTreeWidgetItem *parent = nullptr;
    QString last;
    int target = 0;
    for (int i=0; i<chapters.size(); ++i) {
        const auto &c = chapters.at(i);
        if (c.book != last) {
            parent = new QTreeWidgetItem(c.testament == "OT" || c.testament == "Old Testament" ? ot : nt, QStringList{c.name});
            last = c.book;
        }
        auto *item = new QTreeWidgetItem(parent, QStringList{QString::number(c.chapter)});
        item->setData(0, Qt::UserRole, i);
        if (c.book == book && c.chapter == chapter) target = i;
    }
    if (!chapters.isEmpty()) showChapter(target);
    else { workspaceContent->setPlainText("No chapters available. " + engine.error()); previous->setEnabled(false); next->setEnabled(false); }
}
bool MainWindow::displayReference(const ScriptureReference &reference) {
    if (!reference.chapter) {
        statusBar()->showMessage(reference.problem.isEmpty()
            ? QString("Enter a reference such as John 3:16, Ps 23 or John 3:35–4:3.") : reference.problem, 6000);
        return false;
    }
    if (reference.range()) {
        // Ranges are validated against the translation first so they are never silently shortened.
        const auto translation = translations->currentData().toString();
        auto text = engine.passage(translation, reference);
        if (!text.error.isEmpty()) {
            statusBar()->showMessage(text.error, 6500);
            return false;
        }
        passageSelection = reference;
        activePassage = std::move(text);
    } else {
        passageSelection = {};
        activePassage = {};
    }
    if (reference.crossChapter()) {
        for (int i = 0; i < chapters.size(); ++i) {
            if (chapters.at(i).book != reference.book || chapters.at(i).chapter != reference.chapter) continue;
            focusVerse = reference.firstVerse;
            showReader();
            showChapter(i);
            workspaceContent->setFocus();
            statusBar()->showMessage(QString("Passage %1 selected across %2 chapters. Right-click a verse for passage actions.")
                .arg(passageCitation(studyPassage(translations->currentData().toString(), reference)))
                .arg(reference.endChapter - reference.chapter + 1), 6500);
            return true;
        }
        statusBar()->showMessage("Passage unavailable in the selected translation.", 5000);
        return false;
    }
    for (int i = 0; i < chapters.size(); ++i) {
        if (chapters.at(i).book != reference.book || chapters.at(i).chapter != reference.chapter)
            continue;
        QString label = reference.firstVerse;
        if (!reference.lastVerse.isEmpty()) {
            const auto translation = translations->currentData().toString();
            for (const auto &verse : engine.readChapter(translation, chapters.at(i))) {
                if (verse.first == reference.firstVerse + '-' + reference.lastVerse) {
                    label = verse.first;
                    break;
                }
            }
        }
        focusVerse = label;
        showReader();
        showChapter(i);
        workspaceContent->setFocus();
        return true;
    }
    statusBar()->showMessage("Passage unavailable in the selected translation.", 5000);
    return false;
}

void MainWindow::showChapter(int index) {
    if (index < 0 || index >= chapters.size()) return;
    const auto &c = chapters.at(index);
    auto text = engine.readChapter(translations->currentData().toString(), c);
    if (text.isEmpty()) { workspaceContent->setPlainText("Unable to read chapter. " + engine.error()); return; }
    current = index;
    workspaceTitle->setText(c.name + " " + QString::number(c.chapter));
    scriptureStatus->setText(workspaceTitle->text());
    scriptureStatus->setToolTip(workspaceTitle->text());
    displayedVerses = text;
    const auto selectedVerse = focusVerse;
    focusVerse.clear();
    const auto translationId = translations->currentData().toString();
    connectionPassage = {translationId, c.book, c.chapter, selectedVerse};
    QFont font(scriptureFont.isEmpty() ? QString("serif") : scriptureFont);
    if (scriptureFont.isEmpty()) font.setStyleHint(QFont::Serif);
    font.setPointSize(scriptureSize);
    const ScriptureTypography typography{font, scriptureSpacing, versePerLine};
    parallelWorkspace->beginChapterUpdate();
    versePositions = renderScripture(*workspaceContent, typography, translations->currentText(),
                                     text, chapterHighlights(translationId, c), translationId == "oshb");
    const auto rangeSelections = passageHighlights(translationId, c, text);
    if (!rangeSelections.isEmpty()) workspaceContent->setExtraSelections(rangeSelections);
    int anchorRow = -1;
    for (int row = 0; !selectedVerse.isEmpty() && row < text.size(); ++row)
        if (text.at(row).first == selectedVerse) { anchorRow = row; break; }
    if (anchorRow < 0 && !selectedVerse.isEmpty()) {
        static const QRegularExpression span(R"(^([0-9]{1,4})[a-z]?(?:[-–]([0-9]{1,4})[a-z]?)?$)");
        const auto want = span.match(selectedVerse);
        if (want.hasMatch()) {
            const int target = want.captured(1).toInt();
            for (int row = 0; row < text.size(); ++row) {
                const auto match = span.match(text.at(row).first);
                if (!match.hasMatch()) continue;
                const int first = match.captured(1).toInt();
                const int last = match.captured(2).isEmpty() ? first : match.captured(2).toInt();
                if (target >= first && target <= last) { anchorRow = row; break; }
            }
        }
    }
    bool missingVerse = false;
    if (anchorRow >= 0) {
        const int row = anchorRow;
        workspaceContent->scrollToAnchor("verse-" + QString::number(row));
        const int position = versePositions.value(row, -1);
        if (position >= 0) {
            QTextEdit::ExtraSelection selection;
            selection.cursor = QTextCursor(workspaceContent->document());
            selection.cursor.setPosition(position);
            const int end = versePositions.value(row + 1, -1);
            selection.cursor.setPosition(end > position ? end - 1 :
                                         workspaceContent->document()->characterCount() - 1,
                                         QTextCursor::KeepAnchor);
            selection.format.setBackground(QColor("#e5bc59"));
            selection.format.setForeground(QColor("#39291a"));
            workspaceContent->setExtraSelections(rangeSelections + QList<QTextEdit::ExtraSelection>{selection});
            QTimer::singleShot(2500, workspaceContent, [browser = workspaceContent, rangeSelections,
                              render = workspaceContent->property("scriptureRender")] {
                if (browser->property("scriptureRender") == render) browser->setExtraSelections(rangeSelections);
            });
        }
    } else if (!selectedVerse.isEmpty()) {
        statusBar()->showMessage("Verse unavailable in the selected translation.", 5000);
        missingVerse = true;
    }
    parallelWorkspace->showChapter(c, translationId, typography);
    previous->setEnabled(index>0); next->setEnabled(index+1<chapters.size());
    QTreeWidgetItemIterator it(tree);
    while (*it) { auto *item=*it; if (item->data(0,Qt::UserRole).isValid() && item->data(0,Qt::UserRole).toInt()==index) { for(auto *p=item->parent();p;p=p->parent()) p->setExpanded(true); tree->setCurrentItem(item); tree->scrollToItem(item); break; } ++it; }
    QSettings settings;
    const auto key = "reader/locations/" + translations->currentData().toString() + '/';
    settings.setValue(key + "book", c.book);
    settings.setValue(key + "chapter", c.chapter);
    settings.setValue("reader/translation", translations->currentData());
    const auto historyKey = translationId + '/' + c.book + '/' + QString::number(c.chapter);
    if (historyKey != lastHistory && personal.save({0, "history", {translationId, c.book, c.chapter}, {}}))
        lastHistory = historyKey;
    const auto bookKey = translationId + '/' + c.book;
    if (lastBook != bookKey) {
        lastBook = bookKey;
        sendStudyEvent(StudyEvent::Book, c.name + " (" + translations->currentText() + ')');
    } else {
        sendStudyEvent(StudyEvent::Chapter, passageCitation({translationId, c.book, c.chapter}));
    }
    if (anchorRow >= 0) sendStudyEvent(StudyEvent::Verse, passageCitation(connectionPassage));
    if (missingVerse) return;
    statusBar()->clearMessage();
}

void MainWindow::configureReader(QHBoxLayout &controls) {
    QSettings settings;
    scriptureSize = qBound(10, settings.value("reader/size", 16).toInt(), 36);
    scriptureSpacing = qBound(100, settings.value("reader/spacing", 140).toInt(), 220);
    scriptureFont = settings.value("reader/font").toString();
    versePerLine = settings.value("reader/versePerLine", true).toBool();

    auto *options = new QPushButton("Reading");
    options->setObjectName("scriptureReadingButton");
    controls.addWidget(options);
    auto *menu = new QMenu(options);
    options->setMenu(menu);
    menu->addAction("Go to reference…", this, &MainWindow::gotoReference);
    menu->addAction("Read Hebrew Scripture", this, [this] {
        const auto chapter = chapters.value(current);
        if (chapter.book == "RUT") {
            hebrewWorkspace->selectBook("Ruth");
            hebrewWorkspace->selectChapter(chapter.chapter);
        }
        openWorkspace("Hebrew Scripture");
    });
    menu->addAction("Increase Scripture size", this, [this] { resizeScripture(1); });
    menu->addAction("Decrease Scripture size", this, [this] { resizeScripture(-1); });
    menu->addAction("Scripture font…", this, [this] {
        bool ok;
        const auto font = QFontDialog::getFont(&ok, workspaceContent->document()->defaultFont(), this);
        if (!ok) return;
        scriptureFont = font.family();
        scriptureSize = qBound(10, font.pointSize(), 36);
        QSettings().setValue("reader/font", scriptureFont);
        QSettings().setValue("reader/size", scriptureSize);
        refreshReader();
    });
    menu->addAction("Line spacing…", this, [this] {
        bool ok;
        const int spacing = QInputDialog::getInt(this, "Line spacing", "Percent",
                                                scriptureSpacing, 100, 220, 5, &ok);
        if (!ok) return;
        scriptureSpacing = spacing;
        QSettings().setValue("reader/spacing", scriptureSpacing);
        refreshReader();
    });
    auto *plan = menu->addMenu(tr("Daily reading plan"));
    auto *readToday = plan->addAction(tr("Start Gospel of John plan"));
    auto *markChapter = plan->addAction(tr("Mark current plan chapter read"));
    auto *reviewPlan = plan->addAction(tr("Review plan progress…"));
    auto *endPlan = plan->addAction(tr("End plan"));
    const auto pendingChapter = [] {
        const auto completed = QSettings().value("reader/johnPlanCompleted").toStringList();
        for (int chapter=1; chapter<=21; ++chapter)
            if (!completed.contains(QString::number(chapter))) return chapter;
        return 0;
    };
    connect(plan,&QMenu::aboutToShow,plan,[=] {
        const bool active = QSettings().value("welcome/johnPlanStart").toDate().isValid();
        const int chapter = pendingChapter();
        readToday->setText(!active ? tr("Start Gospel of John plan") :
                           chapter ? tr("Continue plan · John %1").arg(chapter) : tr("Gospel of John plan completed"));
        readToday->setEnabled(!active || chapter > 0);
        markChapter->setEnabled(active && chapter > 0);
        reviewPlan->setEnabled(active);
        endPlan->setEnabled(active);
    });
    connect(readToday,&QAction::triggered,this,[this,pendingChapter] {
        QSettings settings;
        const bool active = settings.value("welcome/johnPlanStart").toDate().isValid();
        const int chapter = active ? pendingChapter() : 1;
        if (chapter && openStudyPassage({translations->currentData().toString(),"JHN",chapter}) && !active) {
            settings.setValue("welcome/johnPlanStart",QDate::currentDate());
            settings.remove("reader/johnPlanCompleted");
        }
    });
    connect(markChapter,&QAction::triggered,this,[this,pendingChapter] {
        QSettings settings;
        const auto chapter = chapters.value(current);
        const int pending = pendingChapter();
        if (!settings.value("welcome/johnPlanStart").toDate().isValid() || !pending ||
            chapter.book != "JHN" || chapter.chapter != pending) {
            statusBar()->showMessage(tr("Open the next plan chapter before marking it read."),5000);
            return;
        }
        auto completed = settings.value("reader/johnPlanCompleted").toStringList();
        completed.append(QString::number(pending));
        settings.setValue("reader/johnPlanCompleted",completed);
        statusBar()->showMessage(tr("John %1 marked read.").arg(pending),5000);
    });
    connect(reviewPlan,&QAction::triggered,this,[this,pendingChapter] {
        const int pending = pendingChapter();
        QMessageBox::information(this,tr("Gospel of John plan"),pending ?
            tr("%1 of 21 chapters read. Continue at John %2.").arg(pending-1).arg(pending) :
            tr("All 21 chapters have been marked read."));
    });
    connect(endPlan,&QAction::triggered,this,[this] {
        if (QMessageBox::question(this,tr("End Gospel of John plan"),tr("Clear the recorded progress for this plan?"),
            QMessageBox::Yes | QMessageBox::No,QMessageBox::No) != QMessageBox::Yes) return;
        QSettings settings;
        settings.remove("welcome/johnPlanStart");
        settings.remove("reader/johnPlanCompleted");
    });
    auto *surfaces = menu->addMenu(tr("Reading appearance"));
    surfaces->setObjectName("scriptureAppearanceMenu");

    auto *surfaceChoices = new QActionGroup(surfaces);
    const QList<std::tuple<QString, QString, ScriptureSurface>> choices{
        {tr("Ivory"), "ivory", ScriptureSurface::Ivory},
        {tr("Parchment"), "parchment", ScriptureSurface::Parchment},
        {tr("Charcoal"), "charcoal", ScriptureSurface::Charcoal},
        {tr("Candlelight"), "candlelight", ScriptureSurface::Candlelight}
    };
    for (const auto &[label, key, surface] : choices) {
        auto *choice = surfaces->addAction(label, this, [this, key] {
            QSettings().setValue("reader/surface", key);
            updateScriptureSurface();
        });
        choice->setCheckable(true);
        choice->setData(static_cast<int>(surface));
        surfaceChoices->addAction(choice);
    }
    auto *width = menu->addAction(tr("Comfortable reading width"));
    width->setCheckable(true);
    width->setChecked(settings.value("reader/comfortableWidth",false).toBool());
    connect(width,&QAction::toggled,this,[this](bool enabled) {
        QSettings().setValue("reader/comfortableWidth",enabled);
        updateScriptureSurface();
    });
    auto *line = menu->addAction("Show each verse on its own line");
    line->setCheckable(true);
    line->setChecked(versePerLine);
    line->setToolTip("Continuous mode groups verses without publisher paragraph divisions.");
    connect(line, &QAction::toggled, this, [this](bool checked) {
        versePerLine = checked;
        QSettings().setValue("reader/versePerLine", checked);
        refreshReader();
    });
    auto *reading = menu->addAction(tr("Reading mode"));
    reading->setCheckable(true);
    reading->setChecked(QSettings().value("reader/readingMode", false).toBool());
    reading->setObjectName("scriptureReadingMode");
    reading->setShortcut(QKeySequence("F8"));
    reading->setToolTip(tr("Hide navigation and study panels. Press Escape to leave reading mode."));
    connect(reading, &QAction::toggled, this, [this](bool enabled) { setReadingMode(enabled); });
    auto *fullscreen = menu->addAction(tr("Full screen"));
    fullscreen->setShortcut(QKeySequence::FullScreen);
    fullscreen->setToolTip(tr("Toggle full-screen reading. Press Escape to leave full screen."));
    connect(fullscreen, &QAction::triggered, this, [this] {
        if (isFullScreen()) showNormal();
        else showFullScreen();
    });
    readingMode = reading->isChecked();

    readerProgress = new QLabel;
    statusBar()->addPermanentWidget(readerProgress);
    auto *scroll = workspaceContent->verticalScrollBar();
    auto progress = [this, scroll] {
        const int maximum = scroll->maximum();
        readerProgress->setText(maximum ? QString("Chapter %1%").arg(100LL * scroll->value() / maximum)
                                        : QString("Full chapter visible"));
        readerProgress->setToolTip(readerProgress->text());
    };
    connect(scroll, &QScrollBar::valueChanged, this, progress);
    connect(scroll, &QScrollBar::rangeChanged, this, progress);
    progress();

    workspaceContent->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(workspaceContent, &QWidget::customContextMenuRequested, this, &MainWindow::readerMenu);
    auto shortcut = [this](const QKeySequence &key, auto action) {
        auto *binding = new QShortcut(key, this);
        connect(binding, &QShortcut::activated, this, [this, action] {
            if (!readerBar->isVisible()) return;
            auto *focus = QApplication::focusWidget();
            const auto *line = qobject_cast<QLineEdit *>(focus);
            const auto *plain = qobject_cast<QPlainTextEdit *>(focus);
            const auto *rich = qobject_cast<QTextEdit *>(focus);
            if ((line && !line->isReadOnly()) || (plain && !plain->isReadOnly()) ||
                (rich && !rich->isReadOnly())) return;
            action();
        });
    };
    locationShortcut = new QShortcut(QKeySequence("Ctrl+L"), this);
    connect(locationShortcut, &QShortcut::activated, this, [this] {
        if (activeWorkspace == "Browser" && browserWorkspace) {
            if (auto *field = browserWorkspace->findChild<QLineEdit *>("browserAddress")) {
                field->setFocus(Qt::ShortcutFocusReason);
                field->selectAll();
            }
            return;
        }
        if (activeWorkspace == "Scriptures") {
            auto *focus = QApplication::focusWidget();
            if (!qobject_cast<QLineEdit *>(focus) && !qobject_cast<QPlainTextEdit *>(focus) &&
                !qobject_cast<QTextEdit *>(focus)) gotoReference();
        }
    });

    scriptureFindShortcut = new QShortcut(QKeySequence::Find, this);
    connect(scriptureFindShortcut, &QShortcut::activated, this, [this] { openWorkspace("Search"); });
    shortcut(QKeySequence("Ctrl++"), [this] { resizeScripture(1); });
    shortcut(QKeySequence("Ctrl+="), [this] { resizeScripture(1); });
    shortcut(QKeySequence("Ctrl+-"), [this] { resizeScripture(-1); });
    shortcut(QKeySequence("Alt+Left"), [this] { navigateChapter(current - 1); });
    shortcut(QKeySequence("Alt+Right"), [this] { navigateChapter(current + 1); });
}

void MainWindow::gotoReference() {
    bool ok;
    const auto input = QInputDialog::getText(this, "Go to reference", "Scripture reference",
                                            QLineEdit::Normal, {}, &ok);
    if (ok) openReference(engine.reference(input));
}

void MainWindow::resizeScripture(int delta) {
    scriptureSize = qBound(10, scriptureSize + delta, 36);
    QSettings().setValue("reader/size", scriptureSize);
    refreshReader();
}

void MainWindow::refreshReader() {
    auto *scroll = workspaceContent->verticalScrollBar();
    const double fraction = scroll->maximum() ? double(scroll->value()) / scroll->maximum() : 0;
    showChapter(current);
    scroll->setValue(int(fraction * scroll->maximum()));
}

void MainWindow::readerMenu(const QPoint &position) {
    std::unique_ptr<QMenu> menu(workspaceContent->createStandardContextMenu(position));
    const int cursor = workspaceContent->cursorForPosition(position).position();
    int row = -1;
    if (readerBar->isVisible()) {
        for (int i = 0; i < versePositions.size(); ++i) {
            if (versePositions.at(i) >= 0 && versePositions.at(i) <= cursor) row = i;
        }
    }
    if (row >= 0 && current >= 0) {
        appendPassageSelectionActions(*menu, row);
        appendVerseActions(*menu, translations->currentData().toString(), chapters.at(current),
                           displayedVerses.at(row));
    }
    menu->exec(workspaceContent->viewport()->mapToGlobal(position));
}

QString MainWindow::passageCitation(const StudyPassage &p) {
    const auto book = bookNames.value(p.book, p.book);
    QString translation = p.translation;
    const int index = translations->findData(p.translation);
    if (index >= 0) translation = translations->itemText(index);
    QString result = book + ' ' + QString::number(p.chapter);
    if (!p.firstVerse.isEmpty()) result += ':' + p.firstVerse;
    if (p.endChapter > p.chapter) {
        result += "–" + QString::number(p.endChapter);
        if (!p.lastVerse.isEmpty()) result += ':' + p.lastVerse;
        else if (!p.firstVerse.isEmpty()) result += ":end";
    } else if (!p.lastVerse.isEmpty()) result += "–" + p.lastVerse;
    return result + " (" + translation + ')';
}

bool MainWindow::openStudyPassage(const StudyPassage &p) {
    const bool crossChapter = p.endChapter > p.chapter;
    const auto kind = crossChapter ? ResearchKind::Passage :
                      p.firstVerse.isEmpty() ? ResearchKind::Chapter :
                      p.lastVerse.isEmpty() ? ResearchKind::Verse : ResearchKind::Passage;
    ResearchTarget target{kind, p.translation, {}, p.book, p.firstVerse, p.lastVerse, p.chapter};
    target.endChapter = crossChapter ? p.endChapter : 0;
    return navigate({target, passageCitation(p)});
}

QList<QTextEdit::ExtraSelection> MainWindow::passageHighlights(const QString &translation, const ScriptureChapter &chapter,
                                                               const QList<QPair<QString, QString>> &verses) {
    QList<QTextEdit::ExtraSelection> result;
    if (!passageSelection.chapter || passageSelection.book != chapter.book ||
        chapter.chapter < passageSelection.chapter || chapter.chapter > passageSelection.finalChapter())
        return result;
    if (activePassage.translation != translation)
        activePassage = engine.passage(translation, passageSelection);
    if (!activePassage.error.isEmpty()) return result;
    QSet<QString> labels;
    for (const auto &verse : activePassage.verses)
        if (verse.chapter == chapter.chapter) labels.insert(verse.label);
    for (int row = 0; row < verses.size(); ++row) {
        if (!labels.contains(verses.at(row).first)) continue;
        const int position = versePositions.value(row, -1);
        if (position < 0) continue;
        QTextEdit::ExtraSelection selection;
        selection.cursor = QTextCursor(workspaceContent->document());
        selection.cursor.setPosition(position);
        const int end = versePositions.value(row + 1, -1);
        selection.cursor.setPosition(end > position ? end - 1 : workspaceContent->document()->characterCount() - 1,
                                     QTextCursor::KeepAnchor);
        selection.format.setBackground(QColor("#f1deaa"));
        selection.format.setForeground(QColor("#39291a"));
        result.append(selection);
    }
    return result;
}

bool MainWindow::selectPassage(const QString &translation, const ScriptureReference &reference) {
    auto text = engine.passage(translation, reference);
    if (!text.error.isEmpty()) {
        statusBar()->showMessage(text.error, 6500);
        return false;
    }
    passageSelection = reference;
    activePassage = std::move(text);
    passageAnchor = {};
    refreshReader();
    statusBar()->showMessage(QString("Selected %1 • %2 verses. Right-click a verse for passage actions.")
        .arg(passageCitation(studyPassage(translation, reference))).arg(activePassage.verses.size()), 6500);
    return true;
}

void MainWindow::clearPassageSelection() {
    passageSelection = {};
    activePassage = {};
    passageAnchor = {};
    refreshReader();
}

QString MainWindow::passageClipboardText(const PassageText &passage, bool withReference) {
    if (!withReference) {
        QStringList text;
        for (const auto &verse : passage.verses) text.append(verse.text);
        return text.join(' ');
    }
    return passageCitation(studyPassage(passage.translation, passage.reference)) + "\n\n" + passage.plainText();
}

void MainWindow::exportPassage(const PassageText &passage) {
    if (passage.verses.isEmpty()) return;
    const auto citation = passageCitation(studyPassage(passage.translation, passage.reference));
    QString name = citation.left(citation.indexOf(" (")).trimmed();
    name.replace(QRegularExpression("[^A-Za-z0-9]+"), "-");
    const auto path = QFileDialog::getSaveFileName(this, "Export passage", "testament-" + name + ".txt",
                                                  "UTF-8 text (*.txt)");
    if (path.isEmpty()) return;
    QString output = citation + "\n\n" + passage.plainText() + "\n";
    for (const auto &info : engine.translationInfo()) {
        if (info.id != passage.translation) continue;
        output += "\n" + info.name;
        if (!info.edition.isEmpty()) output += " • " + info.edition;
        if (!info.license.isEmpty()) output += "\n" + info.license;
        if (!info.source.isEmpty()) output += "\n" + info.source;
        output += "\n";
    }
    QSaveFile file(path);
    const auto bytes = output.toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        QMessageBox::warning(this, "Export passage", file.errorString());
    else statusBar()->showMessage("Passage exported.", 3500);
}

void MainWindow::showPassageText(const PassageText &passage) {
    if (passage.verses.isEmpty()) return;
    const auto stored = studyPassage(passage.translation, passage.reference);
    QDialog dialog(this);
    dialog.setWindowTitle("Passage • " + passageCitation(stored));
    auto *layout = new QVBoxLayout(&dialog);
    auto *text = new QTextBrowser;
    text->setOpenLinks(false);
    QFont font(scriptureFont.isEmpty() ? QString("serif") : scriptureFont);
    if (scriptureFont.isEmpty()) font.setStyleHint(QFont::Serif);
    font.setPointSize(scriptureSize);
    text->setFont(font);
    text->setPlainText(passageCitation(stored) + "\n\n" + passage.plainText());
    layout->addWidget(text, 1);
    auto *buttons = new QHBoxLayout;
    auto *copy = new QPushButton("Copy with reference");
    auto *collect = new QPushButton("Add to study collection…");
    auto *save = new QPushButton("Export…");
    auto *close = new QPushButton("Close");
    for (auto *button : {copy, collect, save}) buttons->addWidget(button);
    buttons->addStretch(1);
    buttons->addWidget(close);
    layout->addLayout(buttons);
    connect(copy, &QPushButton::clicked, &dialog, [this, passage] {
        QApplication::clipboard()->setText(passageClipboardText(passage, true));
    });
    connect(collect, &QPushButton::clicked, &dialog, [this, stored] { studyWorkspace->addToCollection(stored); });
    collect->setEnabled(personal.ready());
    connect(save, &QPushButton::clicked, &dialog, [this, passage] { exportPassage(passage); });
    connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    dialog.resize(640, 520);
    dialog.exec();
}

void MainWindow::appendPassageSelectionActions(QMenu &menu, int row) {
    const auto translation = translations->currentData().toString();
    const auto chapter = chapters.at(current);
    const auto verse = displayedVerses.at(row).first;
    const StudyPassage here{translation, chapter.book, chapter.chapter, verse};
    menu.addSeparator();
    auto *selection = menu.addMenu("Passage selection");
    selection->addAction("Start passage at " + passageCitation(here), this, [this, here] {
        passageAnchor = here;
        statusBar()->showMessage("Passage starts at " + passageCitation(here) +
                                 ". Move to the final verse, in this or a later chapter, and choose End passage.", 6500);
    });
    if (!passageAnchor.book.isEmpty() && passageAnchor.translation == translation) {
        auto *end = selection->addAction("End passage at " + passageCitation(here));
        if (passageAnchor.book != chapter.book) {
            end->setEnabled(false);
            end->setText("End passage here • passages stay within one book");
        } else {
            connect(end, &QAction::triggered, this, [this, here, translation] {
                const int order = engine.compareVerses(translation, passageAnchor.book, passageAnchor.chapter,
                                                       passageAnchor.firstVerse, here.book, here.chapter, here.firstVerse);
                if (!order) {
                    statusBar()->showMessage("The passage start is unavailable in this translation.", 5000);
                    return;
                }
                const auto &first = order > 0 && order != 2 ? here : passageAnchor;
                const auto &last = order > 0 && order != 2 ? passageAnchor : here;
                ScriptureReference reference{first.book, first.chapter, first.firstVerse, {}, 0, {}};
                if (order != 2) {
                    reference.lastVerse = last.firstVerse;
                    reference.endChapter = last.chapter > first.chapter ? last.chapter : 0;
                }
                selectPassage(translation, reference);
            });
        }
    }
    const auto cursor = workspaceContent->textCursor();
    if (cursor.hasSelection()) {
        auto rowAt = [this](int position) {
            int found = -1;
            for (int i = 0; i < versePositions.size(); ++i)
                if (versePositions.at(i) >= 0 && versePositions.at(i) <= position) found = i;
            return found;
        };
        const int first = rowAt(cursor.selectionStart()), last = rowAt(qMax(cursor.selectionStart(), cursor.selectionEnd() - 1));
        if (first >= 0 && last > first && last < displayedVerses.size()) {
            selection->addAction(QString("Select highlighted verses %1–%2").arg(displayedVerses.at(first).first,
                                                                               displayedVerses.at(last).first),
                                 this, [this, translation, chapter, a = displayedVerses.at(first).first,
                                        b = displayedVerses.at(last).first] {
                selectPassage(translation, {chapter.book, chapter.chapter, a, b, 0, {}});
            });
        }
    }
    if (!passageSelection.chapter) return;
    if (activePassage.translation != translation) activePassage = engine.passage(translation, passageSelection);
    const auto stored = studyPassage(translation, passageSelection);
    selection->addSeparator();
    if (!activePassage.error.isEmpty()) {
        auto *problem = selection->addAction(passageCitation(stored) + " • " + activePassage.error);
        problem->setEnabled(false);
        selection->addAction("Clear passage selection", this, [this] { clearPassageSelection(); });
        return;
    }
    const auto passage = activePassage;
    selection->addAction("Read " + passageCitation(stored) + "…", this, [this, passage] { showPassageText(passage); });
    selection->addAction("Copy passage", this, [this, passage] {
        QApplication::clipboard()->setText(passageClipboardText(passage, false));
    });
    selection->addAction("Copy passage with reference", this, [this, passage] {
        QApplication::clipboard()->setText(passageClipboardText(passage, true));
    });
    if (personal.ready()) {
        selection->addAction("Bookmark passage", this, [this, stored] {
            if (personal.save({0, "bookmark", stored, {}})) {
                sendStudyEvent(StudyEvent::Bookmark, passageCitation(stored));
                statusBar()->showMessage("Saved to Study.", 3500);
            } else statusBar()->showMessage(personal.error(), 5000);
        });
        selection->addAction("Add passage to study collection", this, [this, stored] { studyWorkspace->addToCollection(stored); });
        selection->addAction("Create or edit passage note", this, [this, stored] { studyWorkspace->editNote(stored); });
    }
    selection->addAction("Export passage…", this, [this, passage] { exportPassage(passage); });
    selection->addAction("Clear passage selection", this, [this] { clearPassageSelection(); });
}

void MainWindow::appendStudyActions(QMenu &menu, const StudyPassage &passage) {
    auto save = [this, passage](const QString &kind, const QString &content = {}) {
        if (personal.save({0, kind, passage, content})) {
            if (kind == "bookmark") sendStudyEvent(StudyEvent::Bookmark, passageCitation(passage));
            statusBar()->showMessage("Saved to Study.", 3500);
        }
        else statusBar()->showMessage(personal.error(), 5000);
    };
    menu.addAction("Listen to registered chapter audio",this,[this,passage] {
        if (!mediaWorkspace->playChapter(passage))
            statusBar()->showMessage("No playable recording is registered for this edition and chapter.",5000);
    });
    menu.addAction("Bookmark verse", this, [save] { save("bookmark"); });
    menu.addAction("Add to favorites", this, [save] { save("favorite"); });
    auto *colors = menu.addMenu("Highlight verse");
    for (const auto &color : QStringList{"Amber", "Sage", "Rose"})
        colors->addAction(color, this, [this, save, color] { save("highlight", color.toLower()); refreshReader(); });
    menu.addAction("Remove highlight", this, [this, passage] {
        if (personal.removeHighlight(passage)) refreshReader();
        else statusBar()->showMessage(personal.error(), 5000);
    });
    menu.addAction("Create or edit note", this, [this, passage] { studyWorkspace->editNote(passage); });
    menu.addAction("Add to study collection", this, [this, passage] { studyWorkspace->addToCollection(passage); });
}

void MainWindow::setBuddyTip(const QString &text, BuddyPose pose) {
    buddyMessage->setText(text);
    buddyPose = pose;
    updateBuddyArtwork();
    for (auto *embedded : {homeBuddy, compactBuddy})
        if (embedded) embedded->findChild<QLabel *>("embeddedBuddyTip")->setText(text);
}

void MainWindow::setBuddyWorkspace(const QString &workspace) {
    const auto tip = !buddy.contextual ? StudyBuddy::welcome() :
        StudyBuddy::modernWorkspaceHint(workspace);
    setBuddyTip(tip, buddy.contextual ? StudyBuddy::poseForWorkspace(workspace) : BuddyPose::Welcome);
}

void MainWindow::sendStudyEvent(StudyEvent event, const QString &context) {
    if ((!buddyPanel->isHidden()) ||
        (event == StudyEvent::Research && activeWorkspace != "Scriptures")) return;
    const auto tip = buddy.respond(event, context);
    if (!tip.isEmpty()) setBuddyTip(tip, StudyBuddy::poseForEvent(event));
}

void MainWindow::updateBuddyArtwork() {
    showBuddyPortrait(*buddyPanel->findChild<QLabel *>("buddyIcon"), buddyPose);
    for (auto *embedded : {homeBuddy, compactBuddy})
        if (embedded) showBuddyPortrait(*embedded->findChild<QLabel *>("embeddedBuddyPortrait"), buddyPose);
}

QWidget *MainWindow::makeEmbeddedBuddy() {
    auto *panel = new CathedralPanel;
    panel->setProperty("embeddedStudyBuddy", true);
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(6, 3, 6, 4);
    layout->setSpacing(2);

    auto *toggle = new QToolButton;
    toggle->setObjectName("embeddedBuddyToggle");
    toggle->setText(tr("Study Buddy"));
    toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toggle->setArrowType(Qt::RightArrow);
    toggle->setCheckable(true);
    toggle->setFocusPolicy(Qt::StrongFocus);
    layout->addWidget(toggle, 0, Qt::AlignLeft);

    auto *content = new QWidget;
    content->setObjectName("embeddedBuddyContent");
    auto *row = new QHBoxLayout(content);
    row->setContentsMargins(0, 0, 0, 0);
    auto *portrait = new QLabel;
    portrait->setObjectName("embeddedBuddyPortrait");
    portrait->setAlignment(Qt::AlignCenter);
    row->addWidget(portrait);
    auto *tip = new QLabel;
    tip->setObjectName("embeddedBuddyTip");
    tip->setTextFormat(Qt::PlainText);
    tip->setWordWrap(true);
    row->addWidget(tip, 1);
    auto *hide = new QPushButton(tr("Hide"));
    hide->setAccessibleName(tr("Hide Study Buddy"));
    connect(hide, &QPushButton::clicked, this, [this] { setBuddyVisible(false); });
    row->addWidget(hide);
    layout->addWidget(content);
    content->hide();
    connect(toggle, &QToolButton::toggled, content, &QWidget::setVisible);
    connect(toggle, &QToolButton::toggled, toggle, [toggle](bool expanded) {
        toggle->setArrowType(expanded ? Qt::DownArrow : Qt::RightArrow);
        toggle->setToolTip(expanded ? tr("Collapse Study Buddy") : tr("Expand Study Buddy"));
    });
    toggle->setToolTip(tr("Expand Study Buddy"));
    return panel;
}

void MainWindow::expandEmbeddedBuddy(QWidget *panel) {
    auto *toggle = panel->findChild<QToolButton *>("embeddedBuddyToggle");
    toggle->setChecked(true);
    toggle->setFocus(Qt::ShortcutFocusReason);

}

void MainWindow::showStudyBuddy() {
    if (!buddy.enabled) return;
    setBuddyVisible(true);
    if (buddyMessage->text().isEmpty()) setBuddyWorkspace(activeWorkspace);
    if (activeWorkspace == "Home") {
        if (courtyardArtwork->artworkVisible() && QFile::exists(":/testament-artwork/buddy/welcome.png")) {
            courtyardArtwork->setFocus(Qt::ShortcutFocusReason);
            courtyardArtwork->greet(buddyMessage->text());
        } else expandEmbeddedBuddy(homeBuddy);
    }
    else if (compactBuddy->isVisible()) expandEmbeddedBuddy(compactBuddy);
}

void MainWindow::setBuddyVisible(bool visible) {
    QSettings().setValue("buddy/visible", visible);
    buddyVisible = visible;
    updateWorkspaceLayout();
}

void MainWindow::configureBuddySettings() {
    QSettings settings;
    buddy.enabled = settings.value("buddy/enabled", true).toBool();
    buddy.contextual = settings.value("buddy/contextual", true).toBool();
    buddyToggle->setEnabled(buddy.enabled);
    buddyVisible = settings.value("buddy/visible", true).toBool();
    settingsWorkspace = new QWidget;
    auto *settingsOuter = new QVBoxLayout(settingsWorkspace);
    settingsOuter->setContentsMargins(0, 0, 0, 0);
    auto *settingsScroll = new QScrollArea;
    settingsScroll->setObjectName("settingsScroll");
    settingsScroll->setWidgetResizable(true);
    settingsScroll->setFrameShape(QFrame::NoFrame);
    auto *settingsBody = new QWidget;
    settingsScroll->setWidget(settingsBody);
    settingsOuter->addWidget(settingsScroll);
    auto *layout = new QVBoxLayout(settingsBody);
    auto *enabled = new QCheckBox("Enable Study Buddy");
    auto *contextual = new QCheckBox("Show contextual study tips");
    enabled->setChecked(buddy.enabled);
    contextual->setChecked(buddy.contextual);
    contextual->setEnabled(buddy.enabled);
    auto *general = new QLabel("General");
    general->setObjectName("panelTitle");
    layout->addWidget(general);
    for (const auto &[label, key, defaultValue] :
         {std::tuple{"Resume last workspace at startup", "theme/resumeWorkspace", false},
          std::tuple{"Show decorative welcome artwork", "theme/welcomeArtwork", true}}) {
        auto *option = new QCheckBox(tr(label));
        option->setObjectName(key);
        option->setChecked(settings.value(key, defaultValue).toBool());
        connect(option, &QCheckBox::toggled, this, [this, key](bool checked) {
            QSettings().setValue(key, checked);
            updateWorkspaceLayout();
        });
        layout->addWidget(option);
    }
    layout->addWidget(enabled);
    layout->addWidget(contextual);
    auto *appearance = new QLabel(tr("Appearance"));
    appearance->setObjectName("panelTitle");
    layout->addWidget(appearance);
    auto *themes = new QComboBox;
    themes->setObjectName("applicationTheme");
    themes->setAccessibleName(tr("Application theme"));
    for (const auto &choice : applicationThemes()) {
        themes->addItem(choice.title, choice.id);
        if (choice.theme == selectedApplicationTheme()) themes->setCurrentIndex(themes->count() - 1);
    }
    layout->addWidget(themes, 0, Qt::AlignLeft);
    connect(themes, &QComboBox::currentIndexChanged, this, [this, themes] {
        QSettings().setValue("appearance/theme", themes->currentData().toString());
        applyModernAppearance();
    });
    auto *splash = new QCheckBox(tr("Show startup splash"));
    splash->setObjectName("startupSplash");
    splash->setChecked(settings.value("appearance/splash", true).toBool());
    connect(splash, &QCheckBox::toggled, this, [](bool value) { QSettings().setValue("appearance/splash", value); });
    layout->addWidget(splash);
    for (const auto &[label, key, fallback] : {
            std::tuple{"Animate monastery courtyard", "appearance/courtyardAnimation", true},
            std::tuple{"Reduce courtyard motion", "appearance/courtyardReducedMotion", false},
            std::tuple{"Shimmer the Testament title at startup", "appearance/titleShimmer", false}}) {
        auto *option = new QCheckBox(tr(label));
        option->setObjectName(key);
        option->setChecked(settings.value(key, fallback).toBool());
        connect(option, &QCheckBox::toggled, this, [this, key](bool value) {
            QSettings().setValue(key, value);
            updateCourtyardMotion();
        });
        layout->addWidget(option);
    }
    auto *companions = new QToolButton;
    companions->setText(tr("Courtyard companions"));
    companions->setPopupMode(QToolButton::InstantPopup);
    auto *companionsMenu = new QMenu(companions);
    companions->setMenu(companionsMenu);
    const QList<QPair<QString, QString>> companionOptions{
        {"david", tr("David")}, {"moses", tr("Moses")}, {"paul", tr("Paul")}, {"peter", tr("Peter")}
    };
    for (const auto &[id, name] : companionOptions) {
        auto *visible = companionsMenu->addAction(name);
        visible->setObjectName("courtyard-" + id);
        visible->setCheckable(true);
        visible->setChecked(!settings.value("appearance/hiddenCompanions").toStringList().contains(id));
        connect(visible, &QAction::toggled, this, [this, id](bool enabled) {
            QSettings settings;
            auto hidden = settings.value("appearance/hiddenCompanions").toStringList();
            hidden.removeAll(id);
            if (!enabled) hidden.append(id);
            settings.setValue("appearance/hiddenCompanions", hidden);
            updateCourtyardMotion();
        });
    }
    layout->addWidget(companions, 0, Qt::AlignLeft);
    auto *companionsEnabled = new QCheckBox(tr("Show biblical companions in the courtyard"));
    companionsEnabled->setObjectName("appearance/companionsEnabled");
    companionsEnabled->setChecked(settings.value("appearance/companionsEnabled", true).toBool());
    connect(companionsEnabled, &QCheckBox::toggled, this, [this](bool value) {
        QSettings().setValue("appearance/companionsEnabled", value);
        updateCourtyardMotion();
    });
    layout->addWidget(companionsEnabled);
    auto *privacy = new QLabel(tr("Backup, restore and optional local AI"));
    privacy->setObjectName("panelTitle");
    layout->addWidget(privacy);
    auto *backup = new QPushButton(tr("Back up personal study data…"));
    backup->setObjectName("backupStudyData");
    auto *restore = new QPushButton(tr("Restore personal study data…"));
    restore->setObjectName("restoreStudyData");
    auto *resetAppearance = new QPushButton(tr("Reset appearance preferences"));
    resetAppearance->setObjectName("resetAppearance");
    layout->addWidget(backup);
    layout->addWidget(restore);
    layout->addWidget(resetAppearance);
    connect(backup, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getSaveFileName(this, tr("Back up personal study data"),
            QDir::home().filePath("testament-study-backup.tar.gz"), tr("Testament backup (*.tar.gz)"));
        if (path.isEmpty()) return;
        auto plan = defaultUserBackupPlan();
        plan.personalDatabase = qEnvironmentVariable("TESTAMENT_PERSONAL_DB");
        if (plan.personalDatabase.isEmpty()) plan.personalDatabase = runtimeUserPath("data/personal/personal.sqlite");
        plan.connectionsDatabase = qEnvironmentVariable("TESTAMENT_CONNECTIONS_DB");
        if (plan.connectionsDatabase.isEmpty()) plan.connectionsDatabase = runtimeUserPath("data/research/connections.sqlite");
        const auto result = createUserBackup(path, plan);
        if (!result.ok) QMessageBox::warning(this, tr("Backup failed"), result.error);
        else QMessageBox::information(this, tr("Backup complete"),
            tr("Personal study data was saved.\nSHA-256: %1\nPasswords and keyring secrets were not included.").arg(result.sha256));
    });
    connect(restore, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, tr("Restore personal study data"),
            QDir::homePath(), tr("Testament backup (*.tar.gz)"));
        if (path.isEmpty()) return;
        if (QMessageBox::question(this, tr("Restore personal study data"),
                tr("Restore will replace notes, bookmarks, highlights, settings and other personal files from the backup. "
                   "Downloadable Bible libraries are not deleted. Continue?")) != QMessageBox::Yes) return;
        auto plan = defaultUserBackupPlan();
        plan.personalDatabase = qEnvironmentVariable("TESTAMENT_PERSONAL_DB");
        if (plan.personalDatabase.isEmpty()) plan.personalDatabase = runtimeUserPath("data/personal/personal.sqlite");
        plan.connectionsDatabase = qEnvironmentVariable("TESTAMENT_CONNECTIONS_DB");
        if (plan.connectionsDatabase.isEmpty()) plan.connectionsDatabase = runtimeUserPath("data/research/connections.sqlite");
        const auto result = restoreUserBackup(path, plan);
        if (!result.ok) {
            QMessageBox::warning(this, tr("Restore failed"), result.error);
            return;
        }
        QMessageBox::information(this, tr("Restore complete"),
            tr("Personal study data was restored. Restart Testament to reopen every database cleanly."));
        close();
    });
    connect(resetAppearance, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, tr("Reset appearance"),
                tr("Reset theme, animation and welcome appearance? Notes, bookmarks and highlights will stay.")) != QMessageBox::Yes)
            return;
        QSettings settings;
        for (const auto &key : settings.allKeys())
            if (key.startsWith("appearance/") || key.startsWith("theme/") || key.startsWith("reader/"))
                settings.remove(key);
        applyModernAppearance();
        updateCourtyardMotion();
    });
    auto *aiEnabled = new QCheckBox(tr("Enable optional local AI study assistance"));
    aiEnabled->setObjectName("ai/enabled");
    aiEnabled->setChecked(settings.value("ai/enabled", false).toBool());
    auto *aiEndpoint = new QLineEdit(LocalAi::endpoint());
    aiEndpoint->setObjectName("ai/endpoint");
    aiEndpoint->setPlaceholderText(tr("http://127.0.0.1:11434"));
    auto *aiModel = new QLineEdit(LocalAi::model());
    aiModel->setObjectName("ai/model");
    auto *aiAsk = new QPushButton(tr("Ask local AI about the current passage…"));
    aiAsk->setObjectName("ai/ask");
    layout->addWidget(aiEnabled);
    layout->addWidget(new QLabel(tr("Local AI endpoint")));
    layout->addWidget(aiEndpoint);
    layout->addWidget(new QLabel(tr("Local AI model")));
    layout->addWidget(aiModel);
    layout->addWidget(aiAsk);
    connect(aiEnabled, &QCheckBox::toggled, this, [](bool value) { QSettings().setValue("ai/enabled", value); });
    connect(aiEndpoint, &QLineEdit::editingFinished, this, [aiEndpoint] { QSettings().setValue("ai/endpoint", aiEndpoint->text().trimmed()); });
    connect(aiModel, &QLineEdit::editingFinished, this, [aiModel] { QSettings().setValue("ai/model", aiModel->text().trimmed()); });
    connect(aiAsk, &QPushButton::clicked, this, [this] {
        if (!LocalAi::enabled()) {
            QMessageBox::information(this, tr("Local AI"), tr("Enable local AI and set an endpoint first. Core Bible study does not need AI."));
            return;
        }
        const auto question = QInputDialog::getText(this, tr("Ask local AI"),
            tr("Question about the current passage. Journals and mail are never sent automatically."));
        if (question.trimmed().isEmpty()) return;
        QString context;
        if (current >= 0) {
            const auto chapter = chapters.value(current);
            context = passageCitation({translations->currentData().toString(), chapter.book, chapter.chapter, {}, {}});
            const auto text = engine.passage(translations->currentData().toString(),
                                             {chapter.book, chapter.chapter, {}, {}});
            if (text.error.isEmpty()) context += "\n" + text.plainText();
        }
        auto *ai = new LocalAi(this);
        connect(ai, &LocalAi::finished, this, [this, ai](const QString &answer) {
            QMessageBox::information(this, tr("AI-generated explanation"), answer);
            ai->deleteLater();
        });
        connect(ai, &LocalAi::failed, this, [this, ai](const QString &reason) {
            QMessageBox::warning(this, tr("Local AI"), reason);
            ai->deleteLater();
        });
        ai->ask(question, context);
    });
    const auto profileKind = qgetenv("TESTAMENT_PROFILE_KIND");
    auto *profile = new QLabel(profileKind == "private-beta" ? tr("Private beta · offline launch")
                             : profileKind == "offline-review" ? tr("Disposable review · offline launch")
                             : profileKind == "combined-review" ? tr("Disposable review · Internet enabled")
                             : tr("Local profile · connections on request"));
    profile->setWordWrap(true);
    layout->addWidget(profile);
    auto *workspaces = new QToolButton;
    workspaces->setText("Workspace preferences");
    workspaces->setAccessibleName("Open workspace preferences");
    workspaces->setPopupMode(QToolButton::InstantPopup);
    auto *sections = new QMenu(workspaces);
    workspaces->setMenu(sections);
    const QList<QPair<QString, QString>> preferences{
        {"Scripture and reading", "Scriptures"}, {"Research and library", "Library"},
        {"Media", "Media"}, {"Fellowship", "Fellowship"}, {"Mail and accounts", "Mail"},
#ifdef TESTAMENT_WEBENGINE
        {"Browser and privacy", "Browser"},
#endif
        {"Downloads and storage", "Downloads"}
    };
    for (const auto &[label, route] : preferences)
        sections->addAction(label, this, [this, route] { openWorkspace(route); });
    layout->addWidget(workspaces, 0, Qt::AlignLeft);
    layout->addStretch();
    connect(enabled, &QCheckBox::toggled, this, [this, contextual](bool value) {
        buddy.enabled = value;
        buddyToggle->setEnabled(value);
        contextual->setEnabled(value);
        QSettings().setValue("buddy/enabled", value);
        setBuddyTip(StudyBuddy::welcome(), BuddyPose::Welcome);
        updateWorkspaceLayout();
    });
    connect(contextual, &QCheckBox::toggled, this, [this](bool value) {
        buddy.contextual = value;
        QSettings().setValue("buddy/contextual", value);
        setBuddyTip(StudyBuddy::welcome(), BuddyPose::Welcome);
        if (value) setBuddyWorkspace(activeWorkspace);
    });
}

void MainWindow::applyModernAppearance() {
    QList<QPair<QTextDocument *, QFont>> readingFonts;
    for (const auto *browser : findChildren<QTextBrowser *>()) {
        if (browser->objectName() == "scripturePaper" || browser->objectName() == "parchment")
            readingFonts.append({browser->document(), browser->document()->defaultFont()});
    }
    const auto selected = selectedApplicationTheme();
    illuminatedChrome = selected == ApplicationTheme::Illuminated;
    setProperty("cathedralGraphics", illuminatedChrome);
    primaryButtons.value("Home")->setCheckable(illuminatedChrome);
    applyApplicationTheme(selected);
    workspaceTitle->setIlluminated(illuminatedChrome);
    setWindowIcon(illuminatedChrome ? cathedralIcon("Scriptures") : testamentIcon());
    for (auto *button : findChild<QWidget *>("primaryNavigation")->findChildren<QToolButton *>()) {
        const auto role = button->accessibleName();
        const auto icon = CathedralSkin::icon(role);
        button->setIcon(illuminatedChrome
            ? (icon.isNull() ? cathedralIcon(role) : icon)
            : button->property("modernNavIcon").value<QIcon>());
        if (!illuminatedChrome) {
            button->setMinimumSize(0,0);
            button->setMaximumSize(QWIDGETSIZE_MAX,QWIDGETSIZE_MAX);
        }
    }
    for (auto *action : findChildren<QAction *>()) {
        const auto group = action->property("workspaceGroup").toString();
        if (!group.isEmpty() && !action->property("workspaceChild").toBool() && primaryButtons.contains(group))
            action->setIcon(primaryButtons.value(group)->icon());
    }
    if (courtyardArtwork) {
        courtyardArtwork->refreshPresentation();
    }
    tree->setStyleSheet(illuminatedChrome
        ? QStringLiteral("QTreeWidget#scriptureLibraryTree { background: transparent; border: none; color: #ffebc2; }")
        : QString{});
    tree->viewport()->setAutoFillBackground(!illuminatedChrome);
    for (const auto &[document, font] : readingFonts) document->setDefaultFont(font);
    setProperty("modernAppearance", true);
    auto *stripLayout = findChild<QWidget *>("primaryNavigation")->layout();
    stripLayout->setAlignment(Qt::AlignLeft);
    for (auto *panelLayout : findChildren<QVBoxLayout *>()) {
        if (!panelLayout->property("workspacePanelLayout").toBool()) continue;
        panelLayout->setContentsMargins(7, 7, 7, 7);
        panelLayout->setSpacing(5);
    }
    auto *buddyArtwork = findChild<QLabel *>("buddyIcon");
    buddyArtwork->setMinimumSize(0, 0);
    buddyArtwork->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    setBuddyWorkspace(activeWorkspace);
    updateScriptureSurface();
    updateWorkspaceLayout();
    updateWorkspaceNavigation(activeWorkspace, false);
}

void MainWindow::updateScriptureSurface() {
    const auto surface = modernScriptureSurface(QSettings());
    auto *menu = findChild<QMenu *>("scriptureAppearanceMenu");
    for (auto *choice : menu->actions())
        choice->setChecked(choice->data().toInt() == static_cast<int>(surface));
    const bool comfortable = QSettings().value("reader/comfortableWidth",false).toBool();
    for (auto *reader : findChildren<QTextBrowser *>("scripturePaper")) {
        setScriptureSurface(*reader,surface);
        if (auto *presentation = dynamic_cast<ScriptureReader *>(reader))
            presentation->setComfortableWidth(comfortable);
        if (reader == workspaceContent || parallelWorkspace->isAncestorOf(reader))
            setEditorialMarksFallback(*reader,true);
    }
}

void MainWindow::resizeEvent(QResizeEvent *event) {
    QMainWindow::resizeEvent(event);
    updateWorkspaceLayout();
}

void MainWindow::changeEvent(QEvent *event) {
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange) updateCourtyardMotion();
}

void MainWindow::updateCourtyardMotion() {
    if (!courtyardArtwork) return;
    const QSettings settings;
    courtyardArtwork->setTitleShimmer(settings.value("appearance/titleShimmer", false).toBool());
    auto hidden = settings.value("appearance/hiddenCompanions").toStringList();
    if (!settings.value("appearance/companionsEnabled", true).toBool())
        hidden = QStringList{"david", "moses", "paul", "peter"};
    courtyardArtwork->configure(settings.value("appearance/courtyardAnimation", true).toBool(),
        settings.value("appearance/courtyardReducedMotion", false).toBool(), buddy.enabled && buddyVisible, isMinimized(),
        hidden);
}

void MainWindow::setReadingMode(bool enabled) {
    readingMode = enabled;
    QSettings().setValue("reader/readingMode", enabled);
    if (enabled && activeWorkspace != "Scriptures") showReader();
    updateWorkspaceLayout();
    statusBar()->showMessage(enabled ? tr("Reading mode. Press Escape to restore the study panels.")
                                     : tr("Study panels restored."), 4000);
}

void MainWindow::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape) {
        if (readingMode) {
            setReadingMode(false);
            if (auto *action = findChild<QAction *>("scriptureReadingMode")) action->setChecked(false);
            return;
        }
        if (isFullScreen()) {
            showNormal();
            return;
        }
    }
    QMainWindow::keyPressEvent(event);
}

void MainWindow::updateWorkspaceLayout() {
    if (!scriptureTreePanel || !workspaceTitle || activeWorkspace.isEmpty()) return;
    const bool atHome = activeWorkspace == "Home";
    const bool reading = readingMode && activeWorkspace == "Scriptures";
    const bool libraryFlagship = illuminatedChrome && activeWorkspace == "Library";
    if (libraryWorkspace) {
        libraryWorkspace->setGraphicalSkin(libraryFlagship);
        auto *container = libraryWorkspace->parentWidget();
        if (container && container->property("libraryCanvas").toBool() != libraryFlagship) {
            container->setProperty("libraryCanvas", libraryFlagship);
            container->setStyleSheet(libraryFlagship
                ? QStringLiteral("QFrame#parchmentFrame { background: #1b1009; border: none; }") : QString{});
        }
    }
    const bool compactShell = width() < 1100;
    const bool connected = illuminatedChrome && !atHome && !reading;
    const bool showMural = connected && !compactShell && height() >= 680;
    const qreal scale = showMural ? qMin(height()/1042.0,width()/1110.0) : 0.27;
    const int columnWidth = showMural ? qRound(243*scale) : 0;
    auto *nav = findChild<QWidget *>("primaryNavigation");
    nav->setProperty("cathedralGraphics", illuminatedChrome);
    nav->layout()->setSpacing(illuminatedChrome ? 2 : 3);
    auto *scroll = findChild<QScrollArea *>("primaryNavigationScroll");
    scroll->setFixedHeight(connected ? qMax(63,qRound(69*scale)) : illuminatedChrome ? 63 : 58);
    scroll->setVisible(!reading);
    cathedralFooter->setVisible(!reading);
    if (nav->property("connectedBacking").toBool() != connected) {
        nav->setProperty("connectedBacking",connected);
        scroll->setStyleSheet(connected ? QStringLiteral(
            "QScrollArea#primaryNavigationScroll, QScrollArea#primaryNavigationScroll > QWidget, "
            "QScrollArea#primaryNavigationScroll QWidget#primaryNavigation { background: transparent; border: none; }") : QString{});
    }
    auto *rootLayout = cathedralWorkspace->parentWidget()->layout();
    const int rootInset = connected ? 0 : 8;
    rootLayout->setContentsMargins(rootInset,rootInset,rootInset,rootInset);
    rootLayout->setSpacing(connected ? 0 : 6);
    cathedralWorkspace->setVisible(!atHome);
    cathedralNavigation->setArchitecture(connected,scale);
    cathedralWorkspace->setArchitecture(connected,scale);
    if (connected) cathedralWorkspace->layout()->setContentsMargins(qRound(5*scale)+3,qRound(21*scale)+2,
                                                                     qRound(19*scale)+3,qRound(23*scale)+2);
    else cathedralWorkspace->layout()->setContentsMargins(0,0,0,0);
    cathedralFooter->setArchitecture(connected,columnWidth,qMax(28,qRound(42*scale)));
    if (illuminatedChrome) {
        for (auto *button : nav->findChildren<QToolButton *>())
            button->setFixedSize(compactShell ? 68 : 82,52);
    }
    for (auto *part : {static_cast<QWidget *>(cathedralHeader), scriptureTreePanel, welcomePage, compactBuddy})
        part->setProperty("cathedralGraphics", illuminatedChrome);
    cathedralHeader->update();
    workspaceTitle->setProperty("cathedralGraphics", illuminatedChrome && activeWorkspace == "Scriptures");
    workspaceTitle->update();
    cathedralHeader->setArchitecture(connected,columnWidth);
    cathedralHeader->setFixedHeight(showMural ? qRound(243*scale) : 47);
    cathedralHeader->setVisible(connected);
    cathedralRail->setFixedWidth(columnWidth);
    cathedralRail->setVisible(showMural);
    const int inset = illuminatedChrome ? CathedralSkin::ornamentDepth + 1 : 0;
    welcomePage->setProperty("cathedralFrameless",true);
    welcomePage->layout()->setContentsMargins(0,0,0,0);
    scriptureTreePanel->layout()->setContentsMargins(qMax(7,inset),qMax(7,inset),qMax(7,inset),qMax(7,inset));
    workspaceBody->setProperty("cathedralGraphics", illuminatedChrome);
    workspaceBody->setVisible(!atHome);
    welcomePage->setVisible(atHome);
    if (atHome) {
        readerProgress->hide();
        const bool showArtwork = QSettings().value("theme/welcomeArtwork", true).toBool() && QFile::exists(CourtyardScene::artwork);
        courtyardArtwork->setArtworkVisible(showArtwork);
    }
    const bool terminal = activeWorkspace == "Bulletin Boards";
    scriptureTreePanel->setVisible(activeWorkspace == "Scriptures" && !reading);
    scriptureStatus->setVisible(activeWorkspace == "Scriptures");
    const bool compactTitle = activeWorkspace=="Browser" || activeWorkspace=="Downloads" || activeWorkspace=="Media" ||
                              activeWorkspace=="Library" || activeWorkspace=="Fellowship" || activeWorkspace=="Mail";
    workspaceTitle->setVisible(!libraryFlagship && (compactTitle ? height()>760 :
        height()>=720 || (activeWorkspace!="Search" && activeWorkspace!="Atlas" && activeWorkspace!="Connections" && activeWorkspace!="Fellowship")));
    const bool compactComparison = width() < 1050 && activeWorkspace == "Scriptures" &&
                                   parallelToggle->isChecked();
    const bool compactCommunications = width() < 1100 &&
        (activeWorkspace == "Browser" || activeWorkspace == "Fellowship" || activeWorkspace == "Bulletin Boards" || activeWorkspace == "Downloads" ||
         activeWorkspace == "Media" || activeWorkspace == "Library" || activeWorkspace == "Mail");
    const bool showBuddy = buddy.enabled && buddyVisible;
    const bool useCompact = terminal || compactComparison || compactCommunications || libraryFlagship;
    buddyPanel->setVisible(showBuddy && !useCompact && !reading);
    homeBuddy->setVisible(atHome && showBuddy && (!courtyardArtwork->artworkVisible() ||
        !QFile::exists(":/testament-artwork/buddy/welcome.png")));
    updateCourtyardMotion();
    compactBuddy->setVisible(!atHome && showBuddy && useCompact && !reading);
    if (compactBuddy->isHidden())
        compactBuddy->findChild<QToolButton *>("embeddedBuddyToggle")->setChecked(false);
}

void MainWindow::showReader() {
    updateWorkspaceNavigation("Scriptures");
    if (activeWorkspace != "Scriptures") setBuddyWorkspace("Scriptures");
    activeWorkspace = "Scriptures";
    updateWorkspaceLayout();
    searchWorkspace->hide();
    studyWorkspace->hide();
    libraryWorkspace->hide();
    connectionTabs->hide();
    settingsWorkspace->hide();
    atlasWorkspace->hide();
    lexiconWorkspace->hide();
    referenceWorkspace->hide();
    hebrewWorkspace->hide();
    galleryWorkspace->hide();
    mediaWorkspace->hide();
    fellowshipWorkspace->hide();
    mailWorkspace->hide();
    bbsWorkspace->hide();
    downloadsWorkspace->hide();
    if (browserHost) browserHost->hide();
    genealogies->hide();
    chronicles->hide();
    parallelWorkspace->show();
    parallelWorkspace->setParallel(parallelToggle->isChecked());
    readerBar->show();
    readerProgress->show();
}

void MainWindow::setParallelReading(bool enabled) {
    QSettings().setValue("reader/parallel", enabled);
    const auto top = workspaceContent->cursorForPosition(QPoint(2, 2));
    const int revision = workspaceContent->document()->revision();
    updateWorkspaceLayout();
    parallelWorkspace->setParallel(enabled && activeWorkspace == "Scriptures");
    QTimer::singleShot(0, this, [this, top, revision, enabled] {
        if (activeWorkspace != "Scriptures" || parallelToggle->isChecked() != enabled ||
            workspaceContent->document()->revision() != revision) return;
        auto *scroll = workspaceContent->verticalScrollBar();
        scroll->setValue(scroll->value() + workspaceContent->cursorRect(top).top());
    });
}

QHash<QString, QColor> MainWindow::chapterHighlights(const QString &id, const ScriptureChapter &chapter) {
    QHash<QString, QColor> colors;
    for (const auto &entry : personal.entries("highlight")) {
        const auto &p = entry.passage;
        if (p.translation != id || p.book != chapter.book || p.chapter != chapter.chapter ||
            p.endChapter != chapter.chapter) continue;
        if (entry.content == "amber") colors.insert(p.firstVerse, QColor("#efd38b"));
        if (entry.content == "sage") colors.insert(p.firstVerse, QColor("#cbd5a8"));
        if (entry.content == "rose") colors.insert(p.firstVerse, QColor("#ebc2b5"));
    }
    return colors;
}

void MainWindow::appendVerseActions(QMenu &menu, const QString &translation, const ScriptureChapter &chapter,
                                    const QPair<QString, QString> &verse) {
    const StudyPassage passage{translation, chapter.book, chapter.chapter, verse.first};
    const auto citation = passageCitation(passage);
    menu.addSeparator();
    menu.addAction("Copy verse", this, [verse] { QApplication::clipboard()->setText(verse.second); });
    menu.addAction("Copy verse with reference", this, [verse, citation] {
        QApplication::clipboard()->setText(verse.second + '\n' + citation);
    });
    if (translation == "engwebp" || translation == "oshb") {
        const QString counterpart = translation == "oshb" ? "engwebp" : "oshb";
        const QString reference = QString("%1.%2.%3").arg(chapter.book).arg(chapter.chapter).arg(verse.first);
        const auto mapping = verseMappings.resolve(translation, counterpart, reference);
        if (mapping.status == MappingStatus::Exact && translations->findData(counterpart) >= 0) {
            const auto parts = mapping.target.first().split('.');
            if (parts.size() == 3 && parts.at(1).toInt() > 0) {
                const StudyPassage target{counterpart, parts.at(0), parts.at(1).toInt(), parts.at(2)};
                auto *jump = menu.addAction("Open qualified correspondence • " + passageCitation(target),
                                            this, [this, target] { openStudyPassage(target); });
                jump->setToolTip(mapping.provenance);
            }
        }
    }
    auto *research=menu.addMenu("Explore this passage");
    if (translation == "sblgnt") {
        research->addAction("Inspect annotated Greek tokens…", this, [this, passage] {
            const auto words = engine.originalWords(passage.translation, passage.book, passage.chapter, passage.firstVerse);
            if (words.isEmpty()) return;
            QDialog dialog(this);
            dialog.setWindowTitle("Annotated Greek tokens • " + passageCitation(passage));
            auto *layout = new QVBoxLayout(&dialog);
            auto *picker = new QComboBox;
            for (const auto &word : words) picker->addItem(word.surface);
            layout->addWidget(picker);
            auto *details = new QLabel;
            details->setTextFormat(Qt::PlainText);
            details->setWordWrap(true);
            layout->addWidget(details);
            auto *lookup=new QPushButton("Look for this lemma in the Greek lexicon");
            layout->addWidget(lookup);
            connect(lookup,&QPushButton::clicked,&dialog,[&] {
                const auto lemma=words.value(picker->currentIndex()).lemma;
                if (lemma.isEmpty()) return;
                dialog.accept();
                navigate({{ResearchKind::Workspace,"strongs:xml","Lexicon",{},lemma},"Greek lemma • "+lemma});
            });
            auto *results = new QListWidget;
            layout->addWidget(results);
            QList<WordOccurrence> occurrences;
            const auto update = [&] {
                const auto word = words.value(picker->currentIndex());
                lookup->setEnabled(!word.lemma.isEmpty());
                details->setText(word.lemma.isEmpty()
                    ? QString("MorphGNT annotation unavailable for this verse.")
                    : QString("Lemma %1  •  %2  •  %3\nMorphGNT v6.12 • Up to 100 annotated occurrences")
                          .arg(word.lemma, word.partOfSpeech, word.morphology));
                occurrences = engine.lemmaOccurrences(passage.translation, word.lemma);
                results->clear();
                for (const auto &entry : occurrences)
                    results->addItem(QString("%1 %2:%3  %4").arg(bookNames.value(entry.book, entry.book))
                                     .arg(entry.chapter).arg(entry.verse, entry.surface));
            };
            connect(picker, &QComboBox::currentIndexChanged, &dialog, update);
            connect(results, &QListWidget::itemActivated, &dialog, [&](QListWidgetItem *item) {
                const auto row = results->row(item);
                if (row < 0 || row >= occurrences.size()) return;
                const auto target = occurrences.at(row);
                dialog.accept();
                openStudyPassage({passage.translation, target.book, target.chapter, target.verse});
            });
            update();
            dialog.resize(580, 400);
            dialog.exec();
        });
    }
    research->addAction(passage.firstVerse.isEmpty() ? "Find cross-references for this chapter"
                                                     : "Find cross-references for this verse",
                        this, [this, passage] {
        connectionPassage = passage;
        openWorkspace("Connections");
        connectionTabs->setCurrentWidget(sourcedConnections);
    });
    research->addAction("Look up selected word in Dictionary", this, [this] {
        QString word = workspaceContent->textCursor().selectedText().simplified();
        if (word.isEmpty()) {
            auto cursor = workspaceContent->textCursor();
            cursor.select(QTextCursor::WordUnderCursor);
            word = cursor.selectedText().simplified();
        }
        word.remove(QRegularExpression("[^\\p{L}\\p{N}'-]+"));
        if (word.isEmpty()) {
            statusBar()->showMessage("Select a word to look up.", 4000);
            return;
        }
        openWorkspace("Dictionary");
        referenceWorkspace->lookup(word);
    });
    auto *places = research->addAction("Find locations in this chapter");
    places->setEnabled(atlasWorkspace->hasPlaces(chapter.book, chapter.chapter));
    connect(places, &QAction::triggered, this, [this, passage] {
        navigate({{ResearchKind::Workspace, "testament", "Atlas", passage.book, {}, {}, passage.chapter},
                  "Atlas • " + passageCitation({passage.translation, passage.book, passage.chapter})});
    });
    for (auto item : {qMakePair(genealogies, QString("Genealogies")), qMakePair(chronicles, QString("Chronicles"))}) {
        const auto id = item.first->firstRecord(translation, chapter.book, chapter.chapter);
        auto *action = research->addAction("Open " + item.second + " for this chapter");
        action->setEnabled(!id.isEmpty());
        connect(action, &QAction::triggered, this, [this, target = savedResearchTarget(item.second, id), label = item.second] {
            navigate({target,label});
        });
    }
    for (const auto &work : {qMakePair(QString("henry"),QString("Commentary")),
                             qMakePair(QString("henry-concise"),QString("Commentary Concise"))}) {
        const auto chapters=listArticles(referenceDatabase,work.first,{},chapter.book,chapter.chapter);
        auto *action=research->addAction(work.first=="henry" ? "Read Matthew Henry • Whole Bible" : "Read Matthew Henry • Concise");
        action->setEnabled(!chapters.isEmpty());
        if (!chapters.isEmpty()) {
            const auto entry=chapters.front();
            connect(action,&QAction::triggered,this,[this,entry,target=savedResearchTarget(work.second,entry.id)] {
                navigate({target,entry.title});
            });
        }
    }
    if (translation=="oshb" && chapter.order>0 && chapter.order<=hebrewBooks().size()) {
        const auto osis=hebrewBooks().at(chapter.order-1).osis;
        research->addAction("Inspect annotated Hebrew tokens",this,[this,osis,passage] {
            navigate({{ResearchKind::Workspace,"oshb","Hebrew Scripture",osis,passage.firstVerse,{},passage.chapter},
                      "OSHB annotations • "+passageCitation(passage)});
        });
    } else if (chapter.book=="RUT" && hebrewWorkspace->available()) {
        research->addAction("Open Hebrew Ruth chapter",this,[this,passage] {
            navigate({{ResearchKind::Workspace,"oshb","Hebrew Scripture","Ruth",{},{},passage.chapter},
                      "OSHB Ruth • chapter context"});
        });
    }
    if (personal.ready()) appendStudyActions(menu, passage);
}

void MainWindow::openWorkspace(const QString &name) {
    if (name == "Scriptures" && activeWorkspace != name && lastScripture.target.valid()) {
        navigate(lastScripture);
        return;
    }
    if (name == "Scriptures" && current >= 0) {
        if (activeWorkspace != name) navigateChapter(current);
        return;
    }
    if (name == "Connections") {
        const auto &p = connectionPassage;
        navigate({{ResearchKind::Workspace, p.translation.isEmpty() ? "testament" : p.translation,
                   name, p.book, p.firstVerse, p.lastVerse, p.chapter}, name});
        return;
    }
    navigate({{ResearchKind::Workspace, "testament", name}, name});
}

void MainWindow::openReference(const ScriptureReference &reference) {
    if (reference.chapter <= 0) {
        statusBar()->showMessage(reference.problem.isEmpty()
            ? QString("Enter a reference such as John 3:16, Ps 23 or John 3:35–4:3.") : reference.problem, 6000);
        return;
    }
    openStudyPassage(studyPassage(translations->currentData().toString(), reference));
}

void MainWindow::navigateChapter(int index) {
    if (index < 0 || index >= chapters.size()) return;
    const auto &chapter = chapters.at(index);
    openStudyPassage({translations->currentData().toString(), chapter.book, chapter.chapter});
}

void MainWindow::captureResearchStop() {
    auto *stop = navigation.current();
    if (!stop || !stop->target.scripture() || activeWorkspace != "Scriptures") return;
    stop->primaryScroll = workspaceContent->verticalScrollBar()->value();
    stop->comparisonScroll = parallelWorkspace->comparisonPosition();
    stop->comparison = parallelWorkspace->comparisonSelector()->currentData().toString();
    stop->parallel = parallelToggle->isChecked();
    lastScripture = *stop;
    navigation.rememberCurrent();
}

void MainWindow::updateResearchControls() {
    researchBack->setEnabled(navigation.back());
    researchForward->setEnabled(navigation.forward());
    researchRecent->setEnabled(!navigation.recent().isEmpty());
}

bool MainWindow::navigate(ResearchStop stop) {
    captureResearchStop();
    if (!stop.target.valid() || !displayTarget(stop)) return false;
    navigation.visit(stop);
    updateResearchControls();
    return true;
}

bool MainWindow::displayTarget(const ResearchStop &stop) {
    const auto &target = stop.target;
    if (target.scripture()) {
        const int index = translations->findData(target.dataset);
        if (index < 0) {
            statusBar()->showMessage("That Scripture edition is unavailable.", 5000);
            return false;
        }
        if (index != translations->currentIndex()) {
            const auto available = engine.chapters(target.dataset);
            if (std::none_of(available.begin(), available.end(), [&](const auto &c) {
                return c.book == target.book && c.chapter == target.chapter;
            })) {
                statusBar()->showMessage("That Scripture chapter is unavailable.", 5000);
                return false;
            }
            const QSignalBlocker blocker(translations);
            translations->setCurrentIndex(index);
            loadTranslation({target.book, {}, {}, 0, target.chapter});
        }
        if (stop.primaryScroll >= 0) {
            QSignalBlocker block(parallelToggle);
            parallelToggle->setChecked(stop.parallel);
            QSettings().setValue("reader/parallel", stop.parallel);
        }
        if (!displayReference({target.book, target.chapter, target.first, target.last, target.endChapter})) return false;
        if (stop.primaryScroll >= 0)
            parallelWorkspace->restorePosition(stop.primaryScroll, stop.comparisonScroll, stop.comparison);
        return true;
    }
    if (target.kind == ResearchKind::Workspace) {
        if (target.id=="Hebrew Scripture" && !target.book.isEmpty()) {
            hebrewWorkspace->selectBook(target.book);
            hebrewWorkspace->selectChapter(target.chapter);
        }
        if (target.id == "Atlas") atlasScope = {{}, target.book, target.chapter};
        if (target.id == "Connections" && target.chapter > 0)
            connectionPassage = {target.dataset, target.book, target.chapter, target.first, target.last};
        displayWorkspace(target.id);
        if (target.id=="Lexicon" && target.dataset=="strongs:xml" && !target.first.isEmpty())
            lexiconWorkspace->searchEntries(target.first,"Greek");
        if (target.id=="Hebrew Scripture" && !target.book.isEmpty()) hebrewWorkspace->selectVerse(target.first);
        return true;
    }
    bool available = false;
    if (target.kind == ResearchKind::Journey) {
        displayWorkspace("Atlas");
        available=atlasWorkspace->openJourney(target.id);
    } else if (target.kind == ResearchKind::Place) {
        displayWorkspace("Atlas");
        available = atlasWorkspace->openPlace(target.id);
    } else if (target.kind == ResearchKind::LexicalEntry) {
        displayWorkspace("Lexicon");
        available = lexiconWorkspace->openEntry(target.id);
    } else if (target.kind == ResearchKind::Artwork) {
        displayWorkspace("Gallery");
        available = galleryWorkspace->openItem(target.id);
    } else if (target.kind == ResearchKind::Book) {
        displayWorkspace("Library");
        available=libraryWorkspace->openTextModule(target.id);
    } else if (target.kind == ResearchKind::Transfer) {
        displayWorkspace("Downloads");
        available=downloadsWorkspace->openJob(target.id);
    } else if (target.kind == ResearchKind::Media) {
        displayWorkspace("Media");
        available = mediaWorkspace->openItem(target.id);
    } else if (target.kind == ResearchKind::Note || target.kind == ResearchKind::Collection) {
        displayWorkspace("Study");
        available = target.kind == ResearchKind::Note ? studyWorkspace->openNote(target.id.toLongLong())
                                                       : studyWorkspace->showCollection(target.id.toLongLong());
    } else if (target.kind == ResearchKind::Dictionary || target.kind == ResearchKind::Commentary) {
        displayWorkspace(target.kind == ResearchKind::Dictionary ? "Dictionary" : "Commentary");
        for (const auto &module : {QString("henry-concise"), QString("smith"), QString("wesley")})
            if (target.dataset == "ccel:" + module) referenceWorkspace->setModule(module);
        available = referenceWorkspace->openArticle(target.id);
    } else if (target.kind == ResearchKind::CrossReference) {
        displayWorkspace("Connections");
        connectionTabs->setCurrentWidget(sourcedConnections);
        available = sourcedConnections->openRelationship(target.id);
    } else if (target.kind == ResearchKind::Person || target.kind == ResearchKind::Event) {
        displayWorkspace(target.kind == ResearchKind::Person ? "Genealogies" : "Chronicles");
        available = (target.kind == ResearchKind::Person ? genealogies : chronicles)->openRecord(target.id);
    } else {
        statusBar()->showMessage("This research target is unavailable.", 5000);
        return false;
    }
    if (available)
        sendStudyEvent(StudyEvent::Research, target.dataset + '/' + target.id);
    else statusBar()->showMessage("Saved resource unavailable. Its reference is preserved in Study.", 5000);
    return true;
}

void MainWindow::openSavedResearch(const ResearchReference &reference) {
    navigate({savedResearchTarget(reference.kind, reference.id), reference.title});
}
