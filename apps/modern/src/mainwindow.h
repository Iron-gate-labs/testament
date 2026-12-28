#pragma once

#include <QMainWindow>
#include <QHash>
#include <QTextEdit>
#include <functional>
#include "scriptureengine.h"
#include "personalstore.h"
#include "studybuddy.h"
#include "researchnavigation.h"
#include "versification.h"
class QTreeWidget;
class QComboBox;
class QPushButton;
class QWidget;
class WordsOfJesus;
class CathedralHeading;
class CathedralHeader;
class CathedralRail;
class CathedralArchitecturePanel;
class CathedralStatusBar;
class CourtyardScene;
class QAbstractButton;
class QAction;

class QLabel;
class QDialog;
class QTextBrowser;
class QCloseEvent;
class QResizeEvent;
class SearchWorkspace;
class StudyWorkspace;
class LibraryWorkspace;
class ParallelWorkspace;
class ConnectionsWorkspace;
class SourcedConnectionsWorkspace;
class QTabBar;
class QTabWidget;
class AtlasWorkspace;
class LexiconWorkspace;
class ReferenceWorkspace;
class HebrewWorkspace;
class GalleryWorkspace;
class MediaWorkspace;
class FellowshipWorkspace;
class MailWorkspace;
class BbsWorkspace;
class DownloadsWorkspace;
class ExcerptsWorkspace;
class QPoint;
class QMenu;
class QHBoxLayout;
class QToolButton;
class QShortcut;

class MainWindow : public QMainWindow
{
public:
    using StartupStage = std::function<void(const QString &)>;
    explicit MainWindow(QWidget *parent = nullptr, const StartupStage &startup = {});

protected:
    void closeEvent(QCloseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    QWidget *scriptureTreePanel = nullptr;
    QString activeWorkspace;
    ResearchNavigation navigation;
    ResearchStop lastScripture;
    QPushButton *researchBack = nullptr, *researchForward = nullptr, *researchRecent = nullptr;
    bool navigate(ResearchStop stop);
    void captureResearchStop();
    void updateResearchControls();
    bool displayTarget(const ResearchStop &stop);
    void displayWorkspace(const QString &name);
    bool displayReference(const ScriptureReference &reference);
    void navigateChapter(int index);
    void openSavedResearch(const ResearchReference &reference);
    void updateWorkspaceLayout();
    QWidget *workspaceBody = nullptr;
    QWidget *welcomePage = nullptr;
    WordsOfJesus *wordsOfJesus = nullptr;
    CourtyardScene *courtyardArtwork = nullptr;
    void updateCourtyardMotion();
    QString lastModernWorkspace;
    void showWelcome();
    CathedralHeading *workspaceTitle = nullptr;
    CathedralHeader *cathedralHeader = nullptr;
    CathedralRail *cathedralRail = nullptr;
    CathedralArchitecturePanel *cathedralNavigation = nullptr;
    CathedralArchitecturePanel *cathedralWorkspace = nullptr;
    CathedralStatusBar *cathedralFooter = nullptr;
    bool illuminatedChrome = false;
    AtlasWorkspace *atlasWorkspace = nullptr;
    LexiconWorkspace *lexiconWorkspace = nullptr;
    ReferenceWorkspace *referenceWorkspace = nullptr;
    HebrewWorkspace *hebrewWorkspace = nullptr;
    GalleryWorkspace *galleryWorkspace = nullptr;
    MediaWorkspace *mediaWorkspace = nullptr;
    MailWorkspace *mailWorkspace = nullptr;
    FellowshipWorkspace *fellowshipWorkspace = nullptr;
    DownloadsWorkspace *downloadsWorkspace = nullptr;
    QWidget *browserHost = nullptr;
    QWidget *browserWorkspace = nullptr;
    BbsWorkspace *bbsWorkspace = nullptr;
    QString referenceDatabase;
    ExcerptsWorkspace *genealogies = nullptr, *chronicles = nullptr;
    StudyPassage atlasScope;
    QTextBrowser *workspaceContent;

    ScriptureEngine engine;
    VersificationMap verseMappings;
    PersonalStore personal;
    StudyWorkspace *studyWorkspace = nullptr;
    LibraryWorkspace *libraryWorkspace = nullptr;
    ParallelWorkspace *parallelWorkspace = nullptr;
    ConnectionsWorkspace *connectionsWorkspace = nullptr;
    QTabWidget *connectionTabs = nullptr;
    SourcedConnectionsWorkspace *sourcedConnections = nullptr;
    StudyPassage connectionPassage;
    StudyBuddy buddy;
    QWidget *buddyPanel = nullptr, *settingsWorkspace = nullptr;
    QLabel *buddyMessage = nullptr;
    QWidget *homeBuddy = nullptr, *compactBuddy = nullptr;
    QWidget *makeEmbeddedBuddy();
    void expandEmbeddedBuddy(QWidget *panel);
    BuddyPose buddyPose = BuddyPose::Welcome;
    QAction *buddyToggle = nullptr;
    QString lastBook;
    void sendStudyEvent(StudyEvent event, const QString &context = {});
    void configureBuddySettings();
    void applyModernAppearance();
    void updateScriptureSurface();
    void setBuddyVisible(bool visible);
    void showStudyBuddy();
    void setBuddyTip(const QString &text, BuddyPose pose);
    void setBuddyWorkspace(const QString &workspace);
    void updateBuddyArtwork();
    QString lastHistory;
    QHash<QString, QString> bookNames;
    QString passageCitation(const StudyPassage &passage);
    bool openStudyPassage(const StudyPassage &passage);
    QHash<QString, QColor> chapterHighlights(const QString &translation, const ScriptureChapter &chapter);
    void appendVerseActions(QMenu &menu, const QString &translation, const ScriptureChapter &chapter,
                            const QPair<QString, QString> &verse);
    void appendStudyActions(QMenu &menu, const StudyPassage &passage);
    // Cross-chapter passage selection in the reader.
    ScriptureReference passageSelection;
    PassageText activePassage;
    StudyPassage passageAnchor;
    QList<QTextEdit::ExtraSelection> passageHighlights(const QString &translation, const ScriptureChapter &chapter,
                                                     const QList<QPair<QString, QString>> &verses);
    void appendPassageSelectionActions(QMenu &menu, int row);
    bool selectPassage(const QString &translation, const ScriptureReference &reference);
    void clearPassageSelection();
    QString passageClipboardText(const PassageText &passage, bool withReference);
    void showPassageText(const PassageText &passage);
    void exportPassage(const PassageText &passage);
    SearchWorkspace *searchWorkspace = nullptr;
    QHash<QString, QToolButton *> primaryButtons;
    QTabBar *workspaceTabs = nullptr;
    QHash<QString, QString> workspaceLastRoutes;
    QShortcut *locationShortcut = nullptr, *scriptureFindShortcut = nullptr;
    void updateWorkspaceNavigation(const QString &name, bool recordVisit = true);
    QString focusVerse, scriptureFont;
    int scriptureSize = 16, scriptureSpacing = 140;
    bool versePerLine = true;
    bool readingMode = false;
    void setReadingMode(bool enabled);
    QLabel *readerProgress = nullptr;
    QLabel *scriptureStatus = nullptr;
    QList<QPair<QString, QString>> displayedVerses;
    QList<int> versePositions;
    void configureReader(QHBoxLayout &controls);
    void gotoReference();
    void resizeScripture(int delta);
    void readerMenu(const QPoint &position);
    void refreshReader();
    void openReference(const ScriptureReference &reference);
    QTreeWidget *tree = nullptr;
    QComboBox *translations = nullptr;
    QWidget *readerBar = nullptr;
    QPushButton *parallelToggle = nullptr;
    bool buddyVisible = true;
    void setParallelReading(bool enabled);
    void showReader();
    QPushButton *previous = nullptr, *next = nullptr;
    QAbstractButton *scriptureButton = nullptr;
    QList<ScriptureChapter> chapters;
    int current = -1;
    QString activeScriptureSource;
    bool activateScriptureDatabase(const QString &path);
    void loadTranslation(const ScriptureChapter &target = {});
    void showChapter(int index);
    void buildInterface(const StartupStage &startup);
    void openWorkspace(const QString &name);
};
