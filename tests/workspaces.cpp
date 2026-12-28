#include <iostream>
#include "referenceworks.h"
#include "reviewedcollections.h"
#include <QFileInfo>
#include <algorithm>
#include "reviewedresource.h"
#include "endpointdirectory.h"
#include "modulestore.h"
#include <QTabBar>
#include "downloadsworkspace.h"
#include "recoveryworkspace.h"
#include "bbsworkspace.h"
#include "torrentworkspace.h"
#include <QSpinBox>
#include "modemtransfer.h"
#include "networkdirectory.h"
#include <QTcpServer>
#include <QTcpSocket>
#include <QMessageBox>
#include <QFileDialog>
#include <QTableWidget>
#include "atlasgeometry.h"
#include "galleryworkspace.h"
#include "scripturepresentation.h"
#include "mainwindow.h"
#include "libraryworkspace.h"
#include "cathedralskin.h"
#include <QPainter>
#include "wordsofjesus.h"
#include "courtyardscene.h"
#include "mailworkspace.h"
#include <QMouseEvent>
#include <QGraphicsOpacityEffect>

#include <QAccessible>
#include <QApplication>
#include <QKeyEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTabWidget>
#include <QClipboard>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QSettings>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QFileInfo>
#include <QTextBrowser>
#include <QTextFrame>
#include <QSet>
#include <QTextStream>
#include <QStatusBar>
#include <QThread>
#include <QToolButton>
#include <QSlider>
#include <QUrl>
#include <QTimer>
#include <QMenu>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QTextBlock>
#include <QFontInfo>
#include <QTabWidget>
#include <QGraphicsView>
#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QTreeWidget>
#include <QInputDialog>
#include <QDialogButtonBox>
#include <QDialog>
#include <QRawFont>
#include <QStyleOptionComboBox>

namespace {
int libraryFlagshipFixture(QApplication &app) {
    QTemporaryDir root;
    if (!root.isValid()) return 2;
    app.setOrganizationName("Testament Fixtures");
    app.setApplicationName("Library Flagship");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root.path());
    qputenv("XDG_DATA_HOME", root.filePath("data").toUtf8());
    qputenv("TESTAMENT_PERSONAL_DB", root.filePath("personal.sqlite").toUtf8());
    qputenv("TESTAMENT_CONNECTIONS_DB", root.filePath("connections.sqlite").toUtf8());
    qputenv("TESTAMENT_MODULE_DIR", root.filePath("modules").toUtf8());
    QSettings().setValue("appearance/courtyardReducedMotion", true);
    QSettings().setValue("appearance/theme", "illuminated");
    MainWindow window;
    window.resize(1600, 900);
    window.show();
    auto *nav = window.findChild<QWidget *>("primaryNavigation");
    auto *library = window.findChild<QWidget *>("libraryWorkspace");
    auto *themes = window.findChild<QComboBox *>("applicationTheme");
    if (!nav || !library || !themes) return 2;
    auto *title = library->findChild<QWidget *>("libraryFlagshipTitle");
    auto *resources = library->findChild<QListWidget *>("libraryResources");
    auto *details = library->findChild<QPlainTextEdit *>("libraryResourceDescription");
    auto *tabs = library->findChild<QTabWidget *>("libraryGraphicalTabs");
    auto *search = library->findChild<QLineEdit *>("libraryInstalledSearch");
    if (!title || !resources || !details || !tabs || !search) return 2;
    const auto route = [&](const QString &name) {
        for (auto *button : nav->findChildren<QToolButton *>()) {
            if (button->accessibleName() != name) continue;
            button->click();
            app.processEvents();
            return true;
        }
        return false;
    };
    QTextStream log(stdout);
    int errors = 0;
    const auto check = [&](bool valid, const QString &text) {
        log << (valid ? "PASS " : "FAIL ") << text << Qt::endl;
        errors += !valid;
    };
    const auto base = qEnvironmentVariable("TESTAMENT_SCREENSHOTS");
    const auto grab = [&](const QString &name) {
        if (!base.isEmpty()) check(window.grab().save(base + '/' + name + ".png"), "capture " + name);
    };
    check(route("Library") && title->isVisible() && nav->property("cathedralGraphics").toBool(),
          "Library activates bespoke chrome and native title");
    check(resources->count() > 0 && details->toPlainText().contains("Language"), "the view renders actual local resource metadata");
    resources->setFocus();
    const int before = resources->currentRow();
    QKeyEvent down(QEvent::KeyPress,Qt::Key_Down,Qt::NoModifier);
    QApplication::sendEvent(resources,&down);
    check(resources->count() < 2 || resources->currentRow() != before, "native keyboard selection still works");
    const auto selection = resources->currentIndex().data().toString();
    search->setText(QStringLiteral(" "));
    check(resources->count() > 1 && resources->currentItem() && resources->currentItem()->text() == selection,
          "a matching Library filter retains the selected resource");
    search->setText("missing fixture resource");
    check(!resources->count() && details->toPlainText().contains("No installed"), "the search and empty state use the store");
    search->clear();
    check(resources->count() > 0 && !selection.isEmpty(), "clearing the filter restores installed resources");
    for (const auto size : {QSize(1600,900),QSize(1280,800),QSize(800,600)}) {
        window.resize(size);
        app.processEvents();
        check(window.size() == size && title->geometry().width() > 450 && resources->viewport()->width() > 140 &&
              details->viewport()->height() > 90, QString("flagship panels fit at %1×%2").arg(size.width()).arg(size.height()));
        grab(QString("library-flagship-%1").arg(size.width()));
    }
    tabs->setCurrentIndex(tabs->count()-1);
    check(tabs->currentIndex() > 0 && tabs->currentWidget()->isVisible(), "Library update browsing remains reachable");
    tabs->setCurrentIndex(0);
    auto *header = window.findChild<QWidget *>("cathedralHeader");
    auto *rail = window.findChild<QWidget *>("cathedralGlassRail");
    auto *sceneTitle = window.findChild<QWidget *>("courtyardTitle");
    window.resize(1280,800);
    app.processEvents();
    check(route("Scriptures") && !library->isVisible() && nav->property("cathedralGraphics").toBool() &&
          header && header->isVisible() && rail && rail->isVisible(),
          "Scriptures shares the Cathedral shell with Library");
    grab("scriptures-1280");
    auto *navigationBacking = window.findChild<QWidget *>("cathedralNavigationBacking");
    auto *architecture = window.findChild<QWidget *>("cathedralWorkspaceArchitecture");
    if (header && rail && navigationBacking && architecture) {
        const auto x = [&](const QWidget *part) { return part->mapTo(&window,QPoint{}).x(); };
        const auto y = [&](const QWidget *part) { return part->mapTo(&window,QPoint{}).y(); };
        check(x(header) == x(rail) && y(header) + header->height() == y(rail) &&
              x(rail) + rail->width() == x(navigationBacking) && y(rail) == y(navigationBacking) &&
              x(architecture) == x(navigationBacking) &&
              y(architecture) == y(navigationBacking) + navigationBacking->height() &&
              y(rail) + rail->height() == y(window.statusBar()) &&
              rail->width() == header->height(), "header, mural, trim, navigation and native footer share their joins");
        check(qAbs(rail->height() - qRound(rail->width()*757.0/243.0)) <= 3,
              "regular mural fills its column at the master aspect ratio");
        window.resize(1920,1080);
        app.processEvents();
        check(header->isVisible() && rail->isVisible() && rail->width() == header->height() &&
              y(rail) + rail->height() == y(window.statusBar()), "wide shell retains connected geometry");
        grab("scriptures-1920");
        window.resize(1280,800);
        app.processEvents();
    }
    const QList<QPair<QString,QSize>> connectedAssets{
        {"header-panorama",{1509,243}}, {"stained-glass-column",{243,757}}, {"navigation-backing",{1266,69}},
        {"workspace-top",{1266,21}}, {"workspace-left",{5,644}}, {"workspace-right",{19,644}},
        {"workspace-bottom",{1266,23}}, {"footer-left",{243,42}}, {"footer-main",{1266,42}}
    };
    check(std::all_of(connectedAssets.cbegin(),connectedAssets.cend(),[](const auto &entry) {
        return QPixmap(":/testament-cathedral-connected/art/connected/" + entry.first + ".png").size() == entry.second;
    }), "nine manifest assets resolve through the Qt resource bundle");
    QToolButton *welcome = nullptr;
    for (auto *button : nav->findChildren<QToolButton *>())
        if (button->accessibleName() == "Welcome") welcome = button;
    check(route("Welcome") && nav->property("cathedralGraphics").toBool() && header && header->isHidden() &&
          rail && rail->isHidden() && sceneTitle && sceneTitle->isVisible() && welcome && welcome->isChecked(),
          "Welcome keeps interactive navigation and uses its in-scene title without shared chrome");
    grab("welcome-1280");
    window.resize(800,600);
    app.processEvents();
    check(header && header->isHidden() && rail && rail->isHidden(), "compact Welcome preserves its immersive layout");
    grab("welcome-800");
    check(route("Scriptures"), "compact Scriptures opens");
    grab("scriptures-800");
    auto *reading = window.findChild<QPushButton *>("scriptureReadingButton");
    auto *appearances = window.findChild<QMenu *>("scriptureAppearanceMenu");
    QTextBrowser *reader = nullptr;
    for (auto *candidate : window.findChildren<QTextBrowser *>("scripturePaper"))
        if (candidate->isVisible()) { reader = candidate; break; }
    check(reading && reading->menu() && appearances && appearances->menuAction()->isVisible() && reader,
          "all four presets are reachable from the public Reading menu");
    if (reader && appearances) {
        QSet<QRgb> backgrounds;
        const auto text = reader->toPlainText();
        for (auto *choice : appearances->actions()) {
            choice->trigger();
            app.processEvents();
            backgrounds.insert(reader->viewport()->grab().toImage().pixel(3,3));
        }
        check(backgrounds.size() == 4 && reader->toPlainText() == text,
              "the four Scripture presets paint distinct backgrounds without reloading text");
        const auto dark = reader->viewport()->grab().toImage().pixel(3,3);
        themes->setCurrentIndex(themes->findData("cathedral"));
        app.processEvents();
        check(dark == reader->viewport()->grab().toImage().pixel(3,3), "Scripture background survives application theme changes");
        themes->setCurrentIndex(themes->findData("illuminated"));
        app.processEvents();
        grab("scriptures-candlelight-800");
        if (reading && reading->menu()) {
            window.resize(1920,1000);
            app.processEvents();
            const auto regular = reader->document()->rootFrame()->frameFormat().leftMargin();
            for (auto *action : reading->menu()->actions())
                if (action->text() == "Comfortable reading width") action->trigger();
            app.processEvents();
            const auto narrow = reader->document()->rootFrame()->frameFormat();
            check(narrow.leftMargin() > regular && narrow.leftMargin() == narrow.rightMargin() &&
                  QSettings().value("reader/comfortableWidth").toBool(), "optional comfortable measure centers text and persists");
            grab("scriptures-comfortable-1920");
        }
        auto *parallel = window.findChild<QPushButton *>("parallelReadingToggle");
        if (parallel) parallel->setChecked(true);
        app.processEvents();
        QTextBrowser *comparison = nullptr;
        for (auto *candidate : window.findChildren<QTextBrowser *>("scripturePaper"))
            if (candidate->accessibleName() == "Right Scripture column") comparison = candidate;
        check(comparison && comparison->isVisible() && comparison->viewport()->grab().toImage().pixel(3,3) == dark,
              "parallel Scripture paints the same Candlelight surface");
        if (parallel) parallel->setChecked(false);
    }
    const QRect sample(0,0,240,51);
    QImage flat(sample.size(), QImage::Format_RGB32), framed(sample.size(), QImage::Format_RGB32);
    {
        QPainter plain(&flat), decorated(&framed);
        CathedralSkin::surface(plain,sample,true);
        CathedralSkin::panel(decorated,sample,true);
    }
    const int depth = CathedralSkin::ornamentDepth;
    const QRect content = sample.adjusted(depth,depth,-depth,-depth);
    check(flat.copy(content) == framed.copy(content) && flat != framed, "ornament cannot paint into the content inset");
    QStringList skins{"frame","icons","panorama","rail"};
    for (const auto &state : {"normal","hover","pressed","selected","disabled","focus"})
        skins.append("button-" + QString::fromLatin1(state));
    for (const auto &state : {"normal","hover","selected","disabled","focus"})
        skins.append("tab-" + QString::fromLatin1(state));
    const QPixmap titleAsset(":/testament-artwork/welcome/courtyard-title.png");
    const QPixmap devotionalFrame(":/testament-artwork/welcome/courtyard-devotional.png");
    check(std::all_of(skins.cbegin(),skins.cend(),[](const QString &name) {
              return !QPixmap(":/testament-library/art/" + name + ".png").isNull();
          }) && titleAsset.size() == QSize(384,80) && devotionalFrame.size() == QSize(160,96),
          "all 17 Volume 2 runtime resources resolve through Qt");
    const auto titleInk = CathedralSkin::trimTransparent(titleAsset);
    const auto railInk = CathedralSkin::trimTransparent(QPixmap(":/testament-library/art/rail.png"));
    check(titleInk.size() == QSize(214,72) && railInk.size() == QSize(197,738),
          "title and rail fit their visible artwork without cropping painted pixels");
    CathedralButton sampleButton;
    sampleButton.setProperty("cathedralGraphics",true);
    sampleButton.setFocusPolicy(Qt::NoFocus);
    sampleButton.resize(96,23);
    const auto sampleColor = [&] { return sampleButton.grab().toImage().pixel(48,11); };
    const auto normalColor = sampleColor();
    sampleButton.setDown(true);
    const auto pressedColor = sampleColor();
    sampleButton.setDown(false);
    sampleButton.setEnabled(false);
    const auto disabledColor = sampleColor();
    check(normalColor != pressedColor && normalColor != disabledColor,
          "compact native buttons paint distinct artwork for their states");
    check(route("Library"), "Library reopens");
    window.resize(1280,800);
    themes->setCurrentIndex(themes->findData("cathedral"));
    app.processEvents();
    check(title->isHidden() && !nav->property("cathedralGraphics").toBool() && resources->count() > 0,
          "Modern Cathedral switches back immediately with the same resources");
    grab("library-modern-backup");
    check(route("Media"), "Media opens");
    auto *mute = window.findChild<QToolButton *>("mediaMute");
    QSlider *volume = nullptr;
    for (auto *slider : window.findChildren<QSlider *>())
        if (slider->accessibleName() == "Volume") volume = slider;
    check(mute && volume, "Media volume and mute are available");
    if (mute && volume) {
        volume->setValue(31);
        mute->setChecked(true);
        QSettings().sync();
        MainWindow restored;
        const auto readers = restored.findChildren<QTextBrowser *>("scripturePaper");
        check(readers.size() >= 3 && std::all_of(readers.cbegin(),readers.cend(),[](const QTextBrowser *candidate) {
            return candidate->property("scriptureSurface").toInt() == int(ScriptureSurface::Candlelight);
        }), "primary, parallel and Hebrew readers restore the saved preset");
        auto *restoredMute = restored.findChild<QToolButton *>("mediaMute");
        QSlider *restoredVolume = nullptr;
        for (auto *slider : restored.findChildren<QSlider *>())
            if (slider->accessibleName() == "Volume") restoredVolume = slider;
        check(restoredMute && restoredMute->isChecked() && restoredVolume && restoredVolume->value() == 31,
              "Media volume and mute are restored from the profile");
    }
    return errors ? 1 : 0;
}

int cathedralFixture(QApplication &app) {
    QTemporaryDir root;
    if (!root.isValid()) return 2;
    app.setOrganizationName("Testament Tests");
    app.setApplicationName("Cathedral Review");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root.path());
    qputenv("XDG_DATA_HOME", root.filePath("data").toUtf8());
    qputenv("TESTAMENT_PERSONAL_DB", root.filePath("personal.sqlite").toUtf8());
    qputenv("TESTAMENT_CONNECTIONS_DB", root.filePath("connections.sqlite").toUtf8());
    qputenv("TESTAMENT_MODULE_DIR", root.filePath("modules").toUtf8());
    QSettings().setValue("appearance/courtyardReducedMotion", true);
    QSettings().setValue("reader/surface", "parchment");
    QSettings().setValue("appearance/theme", "illuminated");
    MainWindow window;
    window.resize(1280, 800);
    window.show();
    app.processEvents();
    QTextStream log(stdout);
    int errors = 0;
    const auto check = [&](bool valid, const QString &text) {
        log << (valid ? "PASS " : "FAIL ") << text << Qt::endl;
        errors += !valid;
    };
    const auto pictures = qEnvironmentVariable("TESTAMENT_SCREENSHOTS");
    const auto grab = [&](const QString &name) {
        if (!pictures.isEmpty()) check(window.grab().save(pictures + '/' + name + ".png"), "capture " + name);
    };
    const auto navigate = [&](const QString &route) {
        for (auto *action : window.findChildren<QAction *>()) {
            if (action->property("workspaceRoute").toString() != route) continue;
            action->trigger();
            app.processEvents();
            return true;
        }
        for (auto *button : window.findChildren<QToolButton *>()) {
            if (button->accessibleName() != route) continue;
            button->click();
            app.processEvents();
            return true;
        }
        return false;
    };
    auto *rail = window.findChild<QWidget *>("cathedralGlassRail");
    auto *header = window.findChild<QWidget *>("cathedralHeader");
    auto *themes = window.findChild<QComboBox *>("applicationTheme");
    if (!rail || !header || !themes) return 2;
    check(!rail->isVisible() && !header->isVisible() && themes->currentData() == "illuminated", "saved Cathedral theme on Welcome preserves immersive scene");
    grab("welcome-1280");
    for (const auto &entry : {QStringLiteral("Scriptures"), QStringLiteral("Connections"), QStringLiteral("Study"),
                             QStringLiteral("Library"), QStringLiteral("Media"), QStringLiteral("Fellowship"),
#ifdef TESTAMENT_WEBENGINE
                             QStringLiteral("Browser"),
#endif
                             QStringLiteral("Downloads"), QStringLiteral("Mail"), QStringLiteral("Settings")}) {
        check(navigate(entry) && header->isVisible() && window.size() == QSize(1280,800),
              "Cathedral workspace fits and opens: " + entry);
        grab(entry.toLower()+"-1280");
    }
    window.resize(800,600);
    app.processEvents();
    check(navigate("Scriptures") && !rail->isVisible() && window.size() == QSize(800,600),
          "compact Cathedral keeps navigation and hides decorative glass");
    const auto *paper = window.findChild<QTextBrowser *>("scripturePaper");
    check(paper && paper->property("scriptureSurface").toInt() == int(ScriptureSurface::Parchment),
          "independent Scripture surface survives default theme");
    grab("scriptures-800");
    window.resize(1600,900);
    app.processEvents();
    if (navigate("Study")) grab("study-1600");
    themes->setCurrentIndex(themes->findData("cathedral"));
    app.processEvents();
    check(rail->isHidden() && header->isHidden() && !app.styleSheet().contains("testament-cathedral") &&
          QSettings().value("appearance/theme").toString() == "cathedral",
          "Modern Cathedral switch reverts artwork and persists");
    themes->setCurrentIndex(themes->findData("illuminated"));
    check(rail->isVisible() && header->isVisible(), "switching back restores Cathedral chrome");
    return errors ? 1 : 0;
}

int appearanceWelcomeFixture(QApplication &app) {
    QTemporaryDir root;
    if (!root.isValid()) return 2;
    qputenv("XDG_DATA_HOME", root.filePath("data").toUtf8());
    qputenv("TESTAMENT_PERSONAL_DB", root.filePath("study.sqlite").toUtf8());
    qputenv("TESTAMENT_CONNECTIONS_DB", root.filePath("connections.sqlite").toUtf8());
    qputenv("TESTAMENT_MODULE_DIR", root.filePath("modules").toUtf8());
    qputenv("TESTAMENT_PROFILE_KIND", "offline-review");
    app.setOrganizationName("Testament Tests");
    app.setApplicationName("Appearance and Welcome");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root.path());
    QSettings().setValue("reader/surface", "candlelight");
    QSettings().setValue("fellowship/usenet-directory", writeNetworkDirectory(
        {{"Local fixture", "127.0.0.1", "", "", "", "local", 563, true}}));
    {
        PersonalStore study;
        if (!study.open(root.filePath("study.sqlite")) ||
            !study.save({0, "bookmark", {"engwebp", "JHN", 3, "16"}, "Welcome fixture bookmark"})) return 2;
    }
    QTextStream log(stdout);
    int failures = 0;
    const auto check = [&](bool ok, const char *message) {
        log << (ok ? "PASS " : "FAIL ") << message << Qt::endl;
        if (!ok) ++failures;
    };
    {
        QStringList stages;
        MainWindow window(nullptr, [&](const auto &stage) { stages.append(stage); });
        check(stages == QStringList{"Building workspaces…", "Opening personal Study storage…", "Loading the Scripture index…"},
              "startup reports real work in order");
        auto *groupName = window.findChild<QLineEdit *>("usenetGroupName");
        auto *subscription = window.findChild<QPushButton *>("usenetSubscription");
        if (!groupName || !subscription) return 1;
        groupName->setText("fixture.*");
        check(!subscription->isEnabled(), "Usenet subscription requires an exact group");
        groupName->setText("fixture.discussion");
        subscription->click();
        check(subscription->text() == "Unsubscribe", "Usenet group can be subscribed while offline");
        subscription->click();
        check(subscription->text() == "Subscribe", "Usenet group can be unsubscribed while offline");
        window.show();
        auto *theme = window.findChild<QComboBox *>("applicationTheme");
        auto *splash = window.findChild<QCheckBox *>("startupSplash");
        auto *scene = window.findChild<CourtyardScene *>();
        auto *motion = window.findChild<QCheckBox *>("appearance/courtyardAnimation");
        auto *reduced = window.findChild<QCheckBox *>("appearance/courtyardReducedMotion");
        if (!theme || !splash || !scene || !motion || !reduced) return 1;
        check(scene->isVisible() && scene->running() && !window.findChild<QDialog *>("welcomeDashboard"),
              "Welcome is the live courtyard without a dashboard");
        check(theme->count() == 4 && theme->currentData() == "illuminated" && theme->findData("cathedral") >= 0,
              "Ornate Cathedral is the default and Modern Cathedral remains available");
        theme->setCurrentIndex(theme->findData("cathedral"));
        auto *paper = window.findChild<QTextBrowser *>("scripturePaper");
        const auto scriptureStyle = paper ? paper->styleSheet() : QString{};
        theme->setCurrentIndex(theme->findData("scriptorium"));
        check(app.styleSheet().contains("#e4d5b9"), "Scriptorium applies the parchment palette");
        theme->setCurrentIndex(theme->findData("midnight"));
        check(app.styleSheet().contains("#101725") && paper && paper->styleSheet() == scriptureStyle &&
              QSettings().value("reader/surface").toString() == "candlelight",
              "Midnight Abbey preserves the independent Scripture preset");
        splash->setChecked(false);
        const auto spin = [&](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };
        auto *wordmark = scene->findChild<QLabel *>("courtyardTitle");
        auto *devotional = scene->findChild<WordsOfJesus *>();
        auto *titleEffect = wordmark ? qobject_cast<QGraphicsOpacityEffect *>(wordmark->graphicsEffect()) : nullptr;
        auto *quoteEffect = devotional ? qobject_cast<QGraphicsOpacityEffect *>(devotional->quotationLabel()->graphicsEffect()) : nullptr;
        check(wordmark && wordmark->text() == "TESTAMENT" && devotional && devotional->isVisible() &&
              titleEffect && titleEffect->isEnabled() && quoteEffect && quoteEffect->isEnabled(),
              "title and exact devotional excerpt fade in over the courtyard");
        if (!titleEffect || !quoteEffect || !devotional) return 1;
        const auto before = scene->animationTick();
        spin(550);
        const auto delta = scene->animationTick() - before;
        check(delta >= 2 && delta <= 5, "visible courtyard advances on a low-frequency clock");
        spin(290);
        check(!quoteEffect->isEnabled(), "the short excerpt fade finishes at full opacity");
        const auto initial = devotional->excerpt().citation();
        devotional->refreshButton()->click();
        check(quoteEffect->isEnabled() && devotional->excerpt().citation() != initial,
              "manual refresh selects a new verse and fades only the text");
        const auto currentVerse = devotional->excerpt().citation();
        spin(700);
        check(!titleEffect->isEnabled() && !quoteEffect->isEnabled() &&
              currentVerse == devotional->excerpt().citation(), "title and quote settle without automatic rotation");
        window.showMinimized();
        spin(150);
        check(!scene->running(), "minimizing suspends the courtyard clock");
        window.showNormal();
        app.processEvents();
        check(scene->running(), "restoring resumes the courtyard clock");
        reduced->setChecked(true);
        const auto paused = scene->animationTick();
        spin(300);
        check(!scene->running() && paused == scene->animationTick(), "reduced motion leaves the scene static");
        devotional->refreshButton()->click();
        check(!quoteEffect->isEnabled(), "manual refresh skips the fade in reduced motion");
        auto *shimmer = window.findChild<QCheckBox *>("appearance/titleShimmer");
        if (!shimmer) return 1;
        shimmer->setChecked(true);
        check(QSettings().value("appearance/titleShimmer").toBool() && !titleEffect->isEnabled(),
              "optional startup shimmer persists and respects reduced motion");
        reduced->setChecked(false);
        motion->setChecked(false);
        check(!scene->running(), "animation can be disabled");
        auto *credit = window.findChild<QLabel *>("wordsAttribution");
        check(credit && credit->isVisible() && credit->text() == "World English Bible (WEB)",
              "Words of Jesus remains visible with full translation attribution");
        const QStringList cast{"david","moses","paul","peter"};
        const QString imagePrefix = ":/testament-artwork/welcome/";
        const QPixmap birdSheet(imagePrefix+"scenery/birds.png"), leafSheet(imagePrefix+"scenery/leaves.png");
        check(birdSheet.size() == QSize(64,12) && leafSheet.size() == QSize(32,8) &&
              std::all_of(cast.cbegin(),cast.cend(),[&](const QString &name) {
                  return QPixmap(imagePrefix+"companions/"+name+".png").size() == QSize(128,280);
              }), "all six Volume 4 assets load through Qt");
        CourtyardScene artworkFixture;
        artworkFixture.resize(640,360);
        artworkFixture.configure(true,true,false,false,cast);
        const QImage quiet = artworkFixture.grab().toImage();
        artworkFixture.configure(true,false,false,false,cast);
        for (int i=0; i<4; ++i)
            QMetaObject::invokeMethod(&artworkFixture,"advance",Qt::DirectConnection);
        const QImage animated = artworkFixture.grab().toImage();
        auto matchesFrame = [&](const QRect &target,const QPixmap &sheet,const QRect &frame) {
            QImage expected = quiet.copy(target);
            {
                QPainter painter(&expected);
                painter.drawPixmap(expected.rect(),sheet,frame);
            }
            return expected != quiet.copy(target) && expected == animated.copy(target);
        };
        check(matchesFrame(QRect(326,20,16,12),birdSheet,QRect(32,0,16,12)) &&
              matchesFrame(QRect(55,79,8,8),leafSheet,QRect(8,0,8,8)),
              "courtyard composites the authored bird and leaf frames at master scale");
        artworkFixture.configure(true,true,false,false,cast);
        check(artworkFixture.grab().toImage() == quiet, "reduced motion suppresses scenery at the same tick");

        const auto output = qEnvironmentVariable("TESTAMENT_SCREENSHOTS");
        if (!output.isEmpty()) {
            check(animated.save(output + "/monastery-scenery-640.png"), "capture scenery at canonical scale");
            const QSize prior = window.size();
            const int priorTheme = theme->currentIndex();
            theme->setCurrentIndex(theme->findData("illuminated"));
            window.resize(1280,800);
            for (const auto &name : cast) {
                auto hidden = cast;
                hidden.removeAll(name);
                scene->configure(true,true,true,false,hidden);
                app.processEvents();
                check(window.grab().save(output + "/monastery-"+name+".png"), "capture companion in the courtyard");
            }
            scene->configure(false,false,true,false);
            theme->setCurrentIndex(priorTheme);
            window.resize(prior);
        }
        CourtyardScene first, second;
        QSet<QString> seen;
        int peak = 0;
        bool separated = true;
        bool same = true, safe = true, visitedBench = false, walked = false;
        for (int i = 0; i < 2600; ++i) {
            QMetaObject::invokeMethod(&first, "advance", Qt::DirectConnection);
            QMetaObject::invokeMethod(&second, "advance", Qt::DirectConnection);
            const auto feet = first.buddyPosition();
            same &= feet == second.buddyPosition();
            const auto ids = first.visibleCompanions();
            same &= ids == second.visibleCompanions();
            peak = qMax(peak, int(ids.size()) + 1);
            const QRectF buddyArea(feet - QPointF(14, 31), QSizeF(28, 33));
            QList<QRectF> boxes{buddyArea};
            for (const auto &id : ids) {
                seen.insert(id);
                const auto pos = first.companionPosition(id);
                same &= pos == second.companionPosition(id);
                const QRectF area(pos - QPointF(16, 38), QSizeF(32,40));
                for (const auto &box : boxes) separated &= !box.intersects(area);
                boxes.append(area);
                safe &= (pos.x() >= 525 && pos.x() <= 555 && pos.y() >= 312 && pos.y() <= 316) ||
                        (pos.x() >= 526 && pos.x() <= 607 && pos.y() >= 260 && pos.y() <= 269);
            }
            safe &= feet.y() >= 280 && feet.y() <= 345 && feet.x() >= 134 && feet.x() <= 492 &&
                (feet.x() >= 315 || feet.y() > 315);
            visitedBench |= feet == QPointF(134,328);
            walked |= feet != QPointF(392,286);
        }
        check(same && safe && visitedBench && walked, "deterministic paths stay on paving and reach the bench");
        check(seen.size() == 4, "all four companions rotate through the courtyard");
        check(peak == 3, "the scene displays at most three figures at once");
        check(separated, "independent walking routes keep the figures separated");
        const QList<CompanionPassage> expected{
            {"PSA",23,1,"Psalm 23:1"},{"DEU",6,4,"Deuteronomy 6:4"},
            {"PHP",4,4,"Philippians 4:4"},{"1PE",5,7,"1 Peter 5:7"}
        };
        const QStringList ids{"david","moses","paul","peter"};
        ScriptureEngine referenceEngine;
        if (!referenceEngine.open(app.arguments().value(2))) return 2;
        const auto clickFigure = [scene](const QPointF &feet) {
            const double scale = qMin(scene->width() / 640.0, scene->height() / 360.0);
            const QPointF origin((scene->width() - 640 * scale)/2, (scene->height() - 360 * scale)/2);
            const auto click = origin + (feet - QPointF(0,10)) * scale;
            QMouseEvent release(QEvent::MouseButtonRelease, click, scene->mapToGlobal(click.toPoint()),
                                Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(scene, &release);
        };
        for (int i = 0; i < ids.size(); ++i) {
            auto hidden = ids;
            hidden.removeAll(ids.at(i));
            scene->configure(false, true, true, false, hidden);
            check(scene->visibleCompanions() == QStringList{ids.at(i)}, "visibility settings select one companion");
            clickFigure(scene->companionPosition(ids.at(i)));
            const auto &passage = expected.at(i);
            QString text;
            for (const auto &[number, wording] : referenceEngine.readChapter("engwebp", {passage.book, {}, {}, 0, passage.chapter}))
                if (number == QString::number(passage.verse)) text = wording.simplified();
            const auto bubble = scene->accessibleDescription();
            check(!text.isEmpty() && bubble.contains(text) && bubble.contains(passage.citation) &&
                  bubble.contains("World English Bible (WEB)"), "companion quotes the exact local verse with attribution");
        }
        scene->configure(false, false, true, false);
        auto *peter = window.findChild<QAction *>("courtyard-peter");
        if (!peter) return 1;
        peter->setChecked(false);
        check(QSettings().value("appearance/hiddenCompanions").toStringList().contains("peter"),
              "companion preference is persisted locally");

        const double scale = qMin(scene->width() / 640.0, scene->height() / 360.0);
        const QPointF origin((scene->width() - 640 * scale)/2, (scene->height() - 360 * scale)/2);
        const auto click = origin + (scene->buddyPosition() - QPointF(0, 10)) * scale;
        QMouseEvent release(QEvent::MouseButtonRelease, click, scene->mapToGlobal(click.toPoint()),
                            Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(scene, &release);
        check(!scene->accessibleDescription().isEmpty(), "clicking the sprite opens a contextual speech bubble");
        QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QApplication::sendEvent(scene, &enter);
        check(scene->accessibleDescription().isEmpty(), "the keyboard can dismiss the static bubble");
        motion->setChecked(true);
        for (auto *button : window.findChildren<QToolButton *>())
            if (button->accessibleName() == "Scriptures") { button->click(); break; }
        app.processEvents();
        check(!scene->isVisible() && !scene->running(), "leaving Welcome suspends animation");
        bool plan = false;
        for (auto *menu : window.findChildren<QMenu *>())
            if (menu->title() == "Daily reading plan") {
                menu->actions().first()->trigger();
                plan = QSettings().value("welcome/johnPlanStart").toDate().isValid();
                menu->actions().at(1)->trigger();
                plan = plan && QSettings().value("reader/johnPlanCompleted").toStringList() == QStringList{"1"};
                menu->actions().first()->trigger();
                menu->actions().at(1)->trigger();
                plan = plan && QSettings().value("reader/johnPlanCompleted").toStringList() == QStringList{"1","2"};
                break;
            }
        check(plan, "the reading plan persists marked chapters and resumes at the next unread one");
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", "native-mail-fixture");
            db.setDatabaseName(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/mail/mail.sqlite");
            if (!db.open()) return 2;
            QSqlQuery seed(db);
            if (!seed.exec("INSERT INTO messages(folder,sender,recipient,subject,body,raw,unread,account) VALUES"
                           "(0,'','','local inbox','',X'',1,''),(0,'','','other inbox','',X'',1,'fixture'),"
                           "(5,'','','sent','',X'',1,'')") ||
                !seed.exec("INSERT INTO imap_item VALUES('fixture',9,42,1,0)")) return 2;
        }
        QSqlDatabase::removeDatabase("native-mail-fixture");
        for (auto *list : window.findChildren<QListWidget *>()) {
            if (list->accessibleName() != "Local mail folders") continue;
            list->setCurrentRow(1);
            list->setCurrentRow(0);
            break;
        }
        const auto *unread = window.findChild<QLabel *>("mailInboxStatus");
        check(unread && unread->text() == "1 unread in Inbox", "Mail keeps an account-scoped unread Inbox count");
        for (auto *list : window.findChildren<QListWidget *>())
            if (list->accessibleName() == "Messages") { list->setCurrentRow(0); break; }
        bool seenQueued = false;
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", "mail-seen-fixture");
            db.setDatabaseName(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/mail/mail.sqlite");
            if (!db.open()) return 2;
            QSqlQuery pending(db);
            seenQueued = pending.exec("SELECT enabled FROM imap_pending WHERE uid=42 AND flagged=0") &&
                         pending.next() && pending.value(0).toBool();
        }
        QSqlDatabase::removeDatabase("mail-seen-fixture");
        check(!seenQueued && unread && unread->text() == "0 unread in Inbox",
              "reading locally updates unread count without queuing a flag to a stale IMAP scope");


        LibraryWorkspace *library = nullptr;
        for (auto *widget : window.findChildren<QWidget *>()) {
            library = dynamic_cast<LibraryWorkspace *>(widget);
            if (library) break;
        }
        check(library && library->openRecentResource("native:web-lineages-06i") && !library->recentResources().isEmpty(),
              "Library keeps native recent resources");
        motion->setChecked(false);
        window.close();
    }
    {
        MainWindow window;
        auto *theme = window.findChild<QComboBox *>("applicationTheme");
        auto *splash = window.findChild<QCheckBox *>("startupSplash");
        const auto *scene = window.findChild<CourtyardScene *>();
        window.show();
        check(theme && theme->currentData() == "midnight" && splash && !splash->isChecked() &&
              scene && !scene->running(), "theme, motion and splash preferences survive a new window");
    }
    return failures ? 1 : 0;
}

int bbsCancellationFixture(QApplication &app) {
    QTemporaryDir root;
    if (!root.isValid()) return 2;
    app.setAttribute(Qt::AA_DontUseNativeDialogs);
    app.setOrganizationName("Testament 09E");
    app.setApplicationName("BBS cancellation fixture");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root.path());
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost, 0)) return 2;
    QSettings().setValue("bbs/directory", writeNetworkDirectory(
        {{"Fixture", "127.0.0.1", "", "", "", "local", server.serverPort(), false}}));
    const auto filename = root.filePath("fixture.bin");
    QFile payload(filename);
    if (!payload.open(QIODevice::WriteOnly) || payload.write(QByteArray(4096, 'a')) != 4096) return 2;
    payload.close();
    BbsWorkspace board(nullptr);
    board.resize(800, 600);
    board.show();
    app.processEvents();
    const auto findButton = [&](const QString &text) {
        for (auto *control : board.findChildren<QPushButton *>())
            if (control->text() == text) return control;
        return static_cast<QPushButton *>(nullptr);
    };
    const auto findAction = [&](const QString &text) {
        for (auto *control : board.findChildren<QAction *>())
            if (control->text() == text) return control;
        return static_cast<QAction *>(nullptr);
    };
    auto *connectButton = findButton("Connect");
    auto *send = findAction("Send file…");
    auto *cancel = findAction("Cancel transfer");
    auto *modem = board.findChild<ModemTransfer *>();
    TerminalView *terminal = nullptr;
    for (auto *child : board.findChildren<QWidget *>())
        if (auto *view = dynamic_cast<TerminalView *>(child)) terminal = view;
    if (!connectButton || !send || !cancel || !modem || !terminal) {
        QTextStream(stderr) << "BBS controls: " << bool(connectButton) << bool(send) << bool(cancel)
                            << bool(modem) << bool(terminal) << Qt::endl;
        return 2;
    }

    const auto waitFor = [&](auto condition) {
        QElapsedTimer timer;
        timer.start();
        do {
            app.processEvents();
            if (condition()) return true;
            QThread::msleep(10);
        } while (timer.elapsed() < 5000);
        return false;
    };
    QTimer dialogs;
    QString protocol;
    QObject::connect(&dialogs, &QTimer::timeout, &board, [&] {
        auto *active = QApplication::activeModalWidget();
        if (auto *box = qobject_cast<QMessageBox *>(active)) {
            if (auto *yes = box->button(QMessageBox::Yes)) yes->click();
        } else if (auto *item = qobject_cast<QInputDialog *>(active)) {
            if (auto *choices = item->findChild<QComboBox *>()) choices->setCurrentText(protocol);
            item->accept();
        } else if (auto *file = qobject_cast<QFileDialog *>(active)) {
            if (auto *edit = file->findChild<QLineEdit *>("fileNameEdit")) edit->setText(filename);
            QMetaObject::invokeMethod(file, "accept", Qt::QueuedConnection);
        }
    });
    dialogs.start(20);
    const auto connectLoopback = [&]() -> QTcpSocket * {
        connectButton->click();
        return waitFor([&] { return server.hasPendingConnections(); }) ? server.nextPendingConnection() : nullptr;
    };
    auto *peer = connectLoopback();
    if (!peer) {
        QTextStream(stderr) << "BBS loopback connection did not open" << Qt::endl;
        return 1;
    }
    const QStringList protocols{"XMODEM", "YMODEM", "ZMODEM", "XMODEM", "XMODEM"};
    for (int scenario = 0; scenario < protocols.size(); ++scenario) {
        protocol = protocols.at(scenario);
        const bool disconnect = scenario == 3;
        const bool complete = scenario == 4;
        QTextStream(stdout) << "BBS scenario " << protocol
                            << (complete ? " success" : disconnect ? " disconnect" : " cancel") << Qt::endl;
        send->trigger();
        QByteArray negotiation;
        if (!waitFor([&] {
            negotiation += peer->readAll();
            return negotiation.toHex().contains("fffb00fffd00");
        })) { QTextStream(stderr) << "No Telnet BINARY request: " << negotiation.toHex() << Qt::endl; return 1; }
        peer->write(QByteArray::fromHex("fffd00fffb00"));
        peer->flush();
        if (!waitFor([&] {
            for (auto *label : board.findChildren<QLabel *>())
                if (label->text().startsWith("Telnet BINARY ready")) return true;
            return false;
        })) { QTextStream(stderr) << "No Telnet BINARY readiness" << Qt::endl; return 1; }
        send->trigger();
        if (!waitFor([&]{ return cancel->isEnabled() && modem->active(); })) {
            QTextStream(stderr) << "Modem did not start" << Qt::endl; return 1;
        }
        TelnetDecoder remote;
        ModemTransfer receiver;
        const auto received = root.filePath("incoming/received.bin");
        bool receivedOk = false;
        if (complete) {
            if (!QDir(root.path()).mkdir("incoming")) return 1;
            remote.requestBinary(true);
            remote.ingest(QByteArray::fromHex("fffb00fffd00"));
            QObject::connect(peer, &QTcpSocket::readyRead, &receiver, [&] {
                receiver.receive(remote.ingest(peer->readAll()).display);
            });
            QObject::connect(&receiver, &ModemTransfer::transmit, peer, [&](const QByteArray &bytes) {
                peer->write(TelnetDecoder::escape(bytes));
            });
            QObject::connect(&receiver, &ModemTransfer::finished, &board, [&](bool ok, const QString &detail) {
                receivedOk = ok;
                QTextStream(stdout) << "Synthetic receiver: " << detail << Qt::endl;
            });
            if (!receiver.start(protocol, true, received)) {
                QTextStream(stderr) << "Synthetic receiver did not start" << Qt::endl;
                return 1;
            }
            receiver.receive(remote.ingest(peer->readAll()).display);
        } else if (disconnect) {
            peer->disconnectFromHost();
        } else {
            cancel->trigger();
        }
        if (!waitFor([&] {
            return !cancel->isEnabled() && !modem->active() && board.focusWidget()==terminal &&
                   (complete ? receivedOk : peer->state() == QAbstractSocket::UnconnectedState);
        })) {
            QTextStream(stderr) << "Modem cancel outcomes: " << bool(cancel->isEnabled()) << bool(modem->active())
                                << int(peer->state()) << bool(board.focusWidget()==terminal) << Qt::endl;
            return 1;
        }
        if (complete) {
            QFile output(received);
            if (!output.open(QIODevice::ReadOnly) || output.readAll() != QByteArray(4096, 'a')) {
                QTextStream(stderr) << "Synthetic received payload mismatch, length " << output.size() << Qt::endl;
                return 1;
            }
            QObject::disconnect(peer, nullptr, &receiver, nullptr);
        } else {
            peer->deleteLater();
            peer = connectLoopback();
            if (!peer) return 1;
        }
        QKeyEvent key(QEvent::KeyPress, Qt::Key_K, Qt::NoModifier, "k");
        QApplication::sendEvent(terminal, &key);
        if (!waitFor([&]{ return peer->readAll().contains("k"); })) {
            QTextStream(stderr) << "Terminal key did not reach peer after transfer" << Qt::endl;
            return 1;
        }
        QTextStream(stdout) << "PASS " << protocol
                            << (complete ? " exact payload and restored terminal"
                                         : disconnect ? " UI disconnect, helper exit and terminal input after reconnect"
                                                      : " UI cancellation, helper exit and terminal input after reconnect")
                            << Qt::endl;
    }
    findButton("Disconnect")->click();
    return waitFor([&]{ return peer->state() == QAbstractSocket::UnconnectedState; }) ? 0 : 1;
}
int torrentPanelRestartFixture(QApplication &app, bool seed) {
    const auto root = app.arguments().value(2);
    if (!root.startsWith("/work/09e/torrent-panels.") || !QFileInfo(root).isDir()) return 2;
    app.setOrganizationName("Testament 09E");
    app.setApplicationName("Torrent panel fixture");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root);
    if (seed) {
        QFile torrent("/work/06jc/fixtures/torrent-complete/fixture.torrent");
        if (!torrent.open(QIODevice::ReadOnly)) return 2;
        auto first = torrent.readAll();
        auto second = first;
        second.replace("alpha.bin", "gamma.bin");
        if (first == second) return 2;
        QSettings settings;
        settings.setValue("torrent/panelIds", QStringList{"original", "second"});
        settings.setValue("torrent/metadataBytes", first);
        settings.setValue("torrent/panels/second/metadataBytes", second);
        settings.setValue("torrent/panels/second/paused", true);
    }
    QWidget window;
    auto *layout = new QVBoxLayout(&window);
    auto *workspace = createTorrentWorkspace(root, &window);
    layout->addWidget(workspace);
    auto *tabs = workspace->findChild<QTabWidget *>();
    if (!tabs || tabs->count() != 2) return 1;
    for (int panel = 0; panel < tabs->count(); ++panel) {
        auto *page = tabs->widget(panel);
        auto *files = page->findChild<QListWidget *>();
        auto *port = page->findChild<QSpinBox *>();
        if (!files || !port || files->count() != 2) return 1;
        if (seed) {
            files->item(1 - panel)->setCheckState(Qt::Unchecked);
            port->setValue(43000 + panel);
        }
        bool inactive = false;
        const auto expected = panel == 0 ? "Restored queued job" : "Restored paused job";
        for (auto *label : page->findChildren<QLabel *>()) inactive |= label->text().startsWith(expected);
        if (!inactive || port->value() != 43000 + panel || files->item(panel)->checkState() != Qt::Checked ||
            files->item(1 - panel)->checkState() != Qt::Unchecked) return 1;
    }
    QTextStream(stdout) << "PASS " << (seed ? "persisted" : "restored")
                        << " independent queued and paused torrent selections and ports without auto-start" << Qt::endl;
    return 0;
}
int recoveryAssociationFixture(QApplication &app, bool seed) {
    const auto root = app.arguments().value(2);
    const auto archive = root + "/payload.par2";
    if (!root.startsWith("/work/09e/recovery.") || !QFileInfo(archive).isFile()) return 2;
    app.setAttribute(Qt::AA_DontUseNativeDialogs);
    app.setOrganizationName("Testament 09E");
    app.setApplicationName("Recovery association fixture");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root);
    QWidget window;
    auto *layout = new QVBoxLayout(&window);
    const auto job = QStringLiteral("fixture-download");
    auto *panel = createRecoveryWorkspace(root + "/stage", &window, [=]{ return job; },
                                         [=](const QString &) { return root + "/payload.bin"; });
    layout->addWidget(panel);
    window.show();
    app.processEvents();
    const auto button = [&](const QString &prefix) {
        for (auto *control : panel->findChildren<QPushButton *>())
            if (control->text().startsWith(prefix)) return control;
        return static_cast<QPushButton *>(nullptr);
    };
    if (seed) {
        QTimer choose;
        choose.setInterval(20);
        QObject::connect(&choose, &QTimer::timeout, &window, [&] {
            auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto *edit = dialog->findChild<QLineEdit *>("fileNameEdit");
            if (!edit) return;
            edit->setText(archive);
            choose.stop();
            QMetaObject::invokeMethod(dialog, "accept", Qt::QueuedConnection);
        });
        QTimer::singleShot(2000, &choose, [] {
            if (auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget())) dialog->reject();
        });
        choose.start();
        button("Verify recovery set")->click();
        QElapsedTimer elapsed;
        elapsed.start();
        while (!button("Verify recovery set")->isEnabled() && elapsed.elapsed() < 15000) {
            app.processEvents();
            QThread::msleep(10);
        }
    }
    button("Show selected download")->click();
    const auto heading = panel->findChild<QLabel *>()->text();
    const auto displayed = panel->findChild<QPlainTextEdit *>()->toPlainText();
    const bool valid = displayed == archive && heading.contains("verified", Qt::CaseInsensitive);
    QTextStream(stdout) << (valid ? "PASS " : "FAIL ") << (seed ? "saved " : "restored ")
                        << "PAR2 association and outcome. " << heading << " · " << displayed << Qt::endl;
    return valid ? 0 : 1;
}
int offlineRestartFixture(QApplication &app, const QString &phase) {
    const auto root = app.arguments().value(2);
    if (!root.startsWith("/work/09d/") || !QFileInfo(root).isDir() ||
        (phase != "seed" && phase != "reopen")) return 2;
    const auto path = [&](const QString &file) { return root + '/' + file; };
    app.setOrganizationName("Testament 09D");
    app.setApplicationName("Offline restart fixture");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root);
    qputenv("TESTAMENT_PERSONAL_DB", path("personal.sqlite").toUtf8());
    qputenv("TESTAMENT_CONNECTIONS_DB", path("connections.sqlite").toUtf8());
    qputenv("TESTAMENT_ATLAS_DB", path("atlas.sqlite").toUtf8());
    qputenv("TESTAMENT_MODULE_DIR", path("modules").toUtf8());
    QTextStream out(stdout);
    bool success = true;
    auto check = [&](bool valid, const char *label) {
        out << (valid ? "PASS " : "FAIL ") << label << Qt::endl;
        success &= valid;
    };

    {
        PersonalStore personal;
        check(personal.open(path("personal.sqlite")), "disposable personal store opens");
        ModuleStore modules(path("modules"));
        if (phase == "seed") {
            const StudyPassage john{"engwebp", "JHN", 3, "16"};
            check(personal.save({0, "note", john, "09D offline fixture note"}) &&
                  personal.save({0, "bookmark", john, {}}), "save fixture note and bookmark");
            check(personal.createCollection("09D fixture"), "save fixture collection");
            const auto collections = personal.collections();
            check(!collections.isEmpty() && personal.saveResearch(collections.first().first,
                  {"atlas-place", "fixture", "09D source reference", "Synthetic fixture"}), "save collection reference");
            QString error;
            check(installReviewedGlossary(modules, app.arguments().value(3), error),
                  "install exact reviewed offline glossary");
            QSettings settings;
            settings.setValue("theme/modern", true);
            settings.setValue("theme/resumeWorkspace", true);
            settings.setValue("theme/lastWorkspace", "Scriptures");
            settings.setValue("reader/translation", "engwebp");
            settings.setValue("reader/locations/engwebp/book", "JHN");
            settings.setValue("reader/locations/engwebp/chapter", 3);
            settings.setValue("reader/parallel", true);
            settings.sync();
        } else {
            const auto notes = personal.entries("note");
            check(notes.size() == 1 && notes.first().content == "09D offline fixture note" &&
                  personal.entries("bookmark").size() == 1, "note and bookmark persist across process restart");
            const auto references = personal.research();
            check(references.size() == 1 && references.first().title == "09D source reference",
                  "collection reference persists across process restart");
            const auto titles = modules.installed();
            check(std::any_of(titles.cbegin(), titles.cend(), [](const auto &item) {
                return item.id == "engwebp-glossary-20261124";
            }), "reviewed glossary persists across process restart");
            check(QSettings().contains("window/geometry"), "first process completed window close");
        }
    }

    MainWindow window;
    window.show();
    app.processEvents();
    bool john = false;
    for (auto *reader : window.findChildren<QTextBrowser *>())
        if (reader->accessibleName() == "Scripture reader")
            john = reader->isVisible() && reader->toPlainText().contains("God so loved");
    const auto *dual = window.findChild<QPushButton *>("parallelReadingToggle");
    check(john && dual && dual->isChecked(), "Modern startup restores John 3 and Parallel Reading");
    if (!success) return 1;
    QTimer::singleShot(0, &window, &QWidget::close);
    return app.exec();
}
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    if (app.arguments().value(1) == "--torrent-seed" || app.arguments().value(1) == "--torrent-reopen")
        return torrentPanelRestartFixture(app, app.arguments().value(1) == "--torrent-seed");
    if (app.arguments().value(1) == "--library-flagship") return libraryFlagshipFixture(app);
    if (app.arguments().value(1) == "--cathedral") return cathedralFixture(app);
    if (app.arguments().value(1) == "--appearance-welcome") return appearanceWelcomeFixture(app);
    if (app.arguments().value(1) == "--bbs-ui-cancel") return bbsCancellationFixture(app);
    if (app.arguments().value(1) == "--recovery-seed" || app.arguments().value(1) == "--recovery-reopen")
        return recoveryAssociationFixture(app, app.arguments().value(1) == "--recovery-seed");
    if (app.arguments().value(1).startsWith("--offline-"))
        return offlineRestartFixture(app, app.arguments().value(1).mid(10));
    QTemporaryDir temporary;
    if (!temporary.isValid()) return 1;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    app.setOrganizationName("Testament Tests");
    app.setApplicationName("Workspaces");
    QSettings().setValue("appearance/theme", "cathedral");
    qunsetenv("TESTAMENT_SCRIPTURE_DB");
    const bool missingScripture = qEnvironmentVariableIntValue("TESTAMENT_TEST_MISSING_SCRIPTURE") != 0;
    if (missingScripture)
        qputenv("TESTAMENT_SCRIPTURE_DB", temporary.filePath("nonexistent.sqlite").toUtf8());
    qputenv("TESTAMENT_PERSONAL_DB", temporary.filePath("personal.sqlite").toUtf8());
    qputenv("TESTAMENT_CONNECTIONS_DB", temporary.filePath("connections.sqlite").toUtf8());
    qputenv("TESTAMENT_ATLAS_DB", temporary.filePath("atlas.sqlite").toUtf8());
    qputenv("TESTAMENT_MODULE_DIR", temporary.filePath("modules").toUtf8());
    const bool modern = true;
    QSettings().setValue("theme/modern", false); // Existing Cathedral profile.
    const bool missingBuddy = qEnvironmentVariableIntValue("TESTAMENT_TEST_MISSING_BUDDY") != 0;
    if (missingBuddy) {
        Q_CLEANUP_RESOURCE(buddy);
    }
    const bool missingWelcome = qEnvironmentVariableIntValue("TESTAMENT_TEST_MISSING_WELCOME") != 0;
    if (missingWelcome) {
        Q_CLEANUP_RESOURCE(welcome);
    }
    QElapsedTimer startup;
    startup.start();
    ModuleStore libraryFixture(temporary.filePath("modules"));
    QString glossaryError;
    if (!installReviewedGlossary(libraryFixture,app.arguments().value(2),glossaryError)) return 2;
    MainWindow window;
    window.show();
    app.processEvents();
    QTextStream log(stdout);
    log << "Offscreen first window " << startup.nsecsElapsed() / 1000000.0 << " ms" << Qt::endl;
    int failures = 0;
    auto check = [&](bool condition, const QString &label) {
        log << (condition ? "PASS " : "FAIL ") << label << Qt::endl;
        failures += !condition;
    };
    auto *overflowMenu = window.findChild<QMenu *>("workspaceOverflow");
    auto navigation = [&](const QString &name) {
        if (!overflowMenu) return false;
        for (auto *action : overflowMenu->actions()) {
            if (action->text() != name) continue;
            action->trigger();
            app.processEvents();
            return true;
        }
        return false;
    };
    QTextBrowser *reader = nullptr, *results = nullptr;
    for (auto *browser : window.findChildren<QTextBrowser *>()) {
        if (browser->accessibleName() == "Scripture reader") reader = browser;
        if (browser->accessibleName() == "Scripture search results") results = browser;
    }
    auto *parallel = window.findChild<QPushButton *>("parallelReadingToggle");
    QComboBox *primary = nullptr, *secondary = nullptr;
    QTextBrowser *comparison = nullptr;
    for (auto *box : window.findChildren<QComboBox *>()) {
        if (box->accessibleName() == "Primary translation") primary = box;
        if (box->accessibleName() == "Right translation") secondary = box;
    }
    for (auto *text : window.findChildren<QTextBrowser *>())
        if (text->accessibleName() == "Right Scripture column") comparison = text;
    if (!reader || !results || !parallel || !comparison || !primary || !secondary) return 1;
    auto *home = window.findChild<QWidget *>("monasteryWelcome");
    auto *courtyard = window.findChild<QWidget *>("courtyardArtwork");
    const auto toolbarButton = [](const MainWindow &owner, const QString &name) -> QToolButton * {
        const auto *strip = owner.findChild<QWidget *>("primaryNavigation");
        if (!strip) return nullptr;
        for (auto *button : strip->findChildren<QToolButton *>("navButton"))
            if (button->accessibleName() == name) return button;
        return nullptr;
    };
    auto *welcomeButton = toolbarButton(window, "Welcome");
    auto *homeTabs = window.findChild<QTabBar *>("workspaceRouteTabs");
    if (modern) {
        auto *menuButton = toolbarButton(window, "Menu");
        auto *classicMenu = window.findChild<QToolButton *>("workspaceMenuButton");
        auto *accessibleMenu = QAccessible::queryAccessibleInterface(menuButton);
        check(menuButton && !classicMenu &&
              menuButton->menu() == overflowMenu && !menuButton->icon().isNull() &&
              menuButton->text() == "Menu ⌄" && menuButton->toolTip() == "Menu" &&
              accessibleMenu && accessibleMenu->text(QAccessible::Name) == "Menu",
              "new Menu exposes the shared routes and named icon with chevron");
        if (!menuButton || !welcomeButton || !overflowMenu) return 1;
        const auto *scripturesButton = toolbarButton(window, "Scriptures");
        const auto *strip = menuButton->parentWidget();
        check(scripturesButton && strip->layout()->indexOf(menuButton) == 0 &&
              strip->layout()->indexOf(welcomeButton) == 1 &&
              strip->layout()->indexOf(scripturesButton) == 2 &&
              !window.findChild<QWidget *>("modernMasthead") &&
              window.windowTitle() == "Testament | Iron Gate Labs",
              "Menu and Welcome lead the toolbar, with no upper row and the original title");
        window.activateWindow();
        menuButton->setFocus(Qt::TabFocusReason);
        app.processEvents();
        check(menuButton->hasFocus() && menuButton->nextInFocusChain() == welcomeButton,
              "Menu takes focus before Welcome");

        check(home && home->isVisible() && courtyard && courtyard->isVisible() == !missingWelcome &&
              !reader->isVisible() && homeTabs && homeTabs->isHidden(), "fresh Modern starts at Home with contextual tabs hidden");
        check(welcomeButton && welcomeButton->isVisible() && welcomeButton->accessibleName() == "Welcome" && !welcomeButton->icon().isNull(),
              "Welcome is a named toolbar action for Home");
        if (!home || !welcomeButton || !courtyard || !homeTabs) return 1;
        auto *devotional = home->findChild<WordsOfJesus *>();
        auto *quotation = home->findChild<QLabel *>("wordsQuotation");
        check(devotional && quotation && !home->findChild<QLabel *>("wordsEdition") &&
              !devotional->excerpt().text.isEmpty() && quotation->text() == devotional->excerpt().text,
              "Home presents the exact excerpt separately from attribution");
        if (!devotional || !quotation) return 1;
        auto *reference = devotional->referenceButton();
        check(reference->toolTip().contains("excerpt") && reference->toolTip().contains("engwebp") &&
              reference->accessibleName().contains("engwebp"),
              "reference tooltip and accessible name retain attribution");
        auto *refresh = devotional->refreshButton();
        const auto opensExcerpt = [&] {
            const auto expected = devotional->excerpt();
            reference->setFocus(Qt::TabFocusReason);
            QKeyEvent press(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
            QKeyEvent release(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
            QApplication::sendEvent(reference, &press);
            QApplication::sendEvent(reference, &release);
            app.processEvents();
            const auto *title = window.findChild<QLabel *>("workspaceTitle");
            return !home->isVisible() && reader->isVisible() && primary->currentData() == "engwebp" &&
                   title && title->text() == expected.citation().section(':', 0, 0) &&
                   reader->toPlainText().simplified().contains(expected.text.left(18));
        };
        const auto enabledControls = QAccessible::queryAccessibleInterface(refresh);
        check(enabledControls && enabledControls->text(QAccessible::Name) == "Show another passage" &&
              reference->accessibleName().contains(devotional->excerpt().citation()),
              "refresh and passage reference expose meaningful accessible names");
        if (missingBuddy) {
            check(!QFile::exists(":/testament-artwork/buddy/welcome.png") && navigation("Study Buddy"),
                  "missing Buddy assets still allow the Home assistant");
            auto *card = window.findChild<QWidget *>("homeStudyBuddy");
            auto *art = card ? card->findChild<QLabel *>("embeddedBuddyPortrait") : nullptr;
            check(card && card->isVisible() && art && art->property("buddyPose") == "fallback" &&
                  !art->pixmap().isNull() && QFile::exists(":/cathedral/assets/buddy-art.png"),
                  "actual missing sprite resource uses the preserved cross illustration");
            const auto folder = qEnvironmentVariable("TESTAMENT_SCREENSHOTS");
            if (card && !folder.isEmpty()) check(card->grab().save(folder + "/buddy-fallback.png"), "capture illustration fallback");
            return failures ? 1 : 0;
        }
        if (missingScripture) {
            check(primary->count() == 0 && !quotation->toolTip().isEmpty(),
                  "missing Scripture module uses embedded licensed wording");
            check(opensExcerpt(), "fallback reference opens the bundled WEB chapter in Scriptures");
            return failures ? 1 : 0;
        }
        check(quotation->toolTip().isEmpty(), "installed corpus supplies the devotional excerpt");
        if (missingWelcome) {
            check(!QFile::exists(":/testament-artwork/welcome/welcome_640x360.png") &&
                  devotional->isVisible(), "Words of Jesus survives actual missing artwork");
            check(opensExcerpt(), "reference works without the courtyard artwork");
            return failures ? 1 : 0;
        }
        const auto beforeRefresh = reference->text();
        refresh->setFocus(Qt::TabFocusReason);
        app.processEvents();
        check(refresh->hasFocus(), "devotional refresh accepts keyboard focus");
        QKeyEvent refreshPress(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
        QKeyEvent refreshRelease(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
        QApplication::sendEvent(refresh, &refreshPress);
        QApplication::sendEvent(refresh, &refreshRelease);
        app.processEvents();
        check(reference->text() != beforeRefresh && refresh->hasFocus(), "Space refreshes without repeating or losing focus");
        QElapsedTimer refreshTime;
        refreshTime.start();
        bool repeats = false;
        for (int i = 0; i < 100; ++i) {
            const auto preceding = reference->text();
            refresh->click();
            repeats |= reference->text() == preceding;
        }
        check(!repeats, QString("100 local refreshes in %1 ms without immediate repeats").arg(refreshTime.elapsed()));
        const auto beforeLeaving = reference->text();
        check(opensExcerpt(), "keyboard reference opens the matching WEB passage");
        welcomeButton->click();
        app.processEvents();
        check(home->isVisible() && reference->text() == beforeLeaving, "returning Home retains the selected passage");
        const auto whileAlreadyHome = reference->text();
        welcomeButton->click();
        check(reference->text() == whileAlreadyHome, "Welcome on Home keeps the current passage");

        const auto directory = qEnvironmentVariable("TESTAMENT_SCREENSHOTS");
        QFile excerpts(":/testament-scripture/words-of-jesus.json");
        if (!excerpts.open(QIODevice::ReadOnly)) return 1;
        const auto entries = QJsonDocument::fromJson(excerpts.readAll()).object().value("passages").toArray();
        const auto selectedText = quotation->text();
        QString tallest;
        int tallestHeight = 0;
        window.resize(800, 600);
        app.processEvents();
        const int quotationWidth = quotation->width();
        for (const auto &entry : entries) {
            const auto text = entry.toObject().value("text").toString();
            quotation->setText(text);
            const auto height = quotation->heightForWidth(quotationWidth);
            if (height > tallestHeight) {
                tallest = text;
                tallestHeight = height;
            }
        }
        devotional->setQuotationText(selectedText);
        for (const auto size : {QSize(800, 600), QSize(1024, 768), QSize(1280, 720), QSize(1920, 1080)}) {
            window.resize(size);
            app.processEvents();
            const auto actual = quotation->text();
            devotional->setQuotationText(tallest);
            devotional->layout()->invalidate();
            home->layout()->invalidate();
            home->layout()->activate();
            devotional->layout()->activate();
            app.processEvents();
            const double artScale = qMin(courtyard->width() / 640.0, courtyard->height() / 360.0);
            const QPointF artOrigin((courtyard->width() - 640 * artScale) / 2,
                                    (courtyard->height() - 360 * artScale) / 2);
            const QRectF nearPath(artOrigin + QPointF(118, 278) * artScale, QSizeF(244, 76) * artScale);
            const QRectF eastPath(artOrigin + QPointF(378, 222) * artScale, QSizeF(245, 110) * artScale);
            const QRectF panelRect(devotional->geometry());
            check(!panelRect.intersects(nearPath) && !panelRect.intersects(eastPath),
                  QString("The longest devotional leaves the walking paths clear at %1x%2")
                      .arg(size.width()).arg(size.height()));
            check(window.size() == size && home->rect().contains(QRect(devotional->mapTo(home, QPoint()), devotional->size())) &&
                  devotional->rect().contains(refresh->geometry()) &&
                  quotation->height() >= quotation->heightForWidth(quotation->width()) &&
                  courtyard->width() > home->width() / 2,
                  QString("courtyard and long devotional text fit %1x%2 (text %3/%4 px, panel %5/%6 px)")
                      .arg(size.width()).arg(size.height()).arg(quotation->height())
                      .arg(quotation->heightForWidth(quotation->width())).arg(devotional->height()).arg(home->height()));
            devotional->setQuotationText(actual);
            devotional->layout()->invalidate();
            home->layout()->invalidate();
            home->layout()->activate();
            devotional->layout()->activate();
            app.processEvents();
            auto *sceneTitle = courtyard->findChild<QLabel *>("courtyardTitle");
            const auto *credit = courtyard->findChild<QLabel *>("courtyardAttribution");
            check(sceneTitle && credit && sceneTitle->isVisible() && credit->isVisible() &&
                  devotional->parentWidget() == courtyard && courtyard->width() == home->width() &&
                  !devotional->geometry().intersects(sceneTitle->geometry()) &&
                  !devotional->geometry().intersects(credit->geometry()),
                  QString("Full-width scene and overlays fit at %1x%2").arg(size.width()).arg(size.height()));
            check(scripturesButton && menuButton->size() == scripturesButton->size() &&
                  welcomeButton->size() == scripturesButton->size() &&
                  welcomeButton->geometry().center().y() == scripturesButton->geometry().center().y() &&
                  menuButton->geometry().right() < welcomeButton->geometry().left() &&
                  qAbs(menuButton->geometry().center().y() - welcomeButton->geometry().center().y()) <= 1,
                  "Menu and Welcome match the workspace tiles at this window size");
            if (!directory.isEmpty() && size == QSize(1280, 720))
                check(window.grab(QRect(0, 0, window.width(), menuButton->mapTo(&window, menuButton->rect().bottomRight()).y() + 5))
                      .save(directory + "/header.png"), "capture header");
            if (!directory.isEmpty()) check(window.grab().save(
                QString("%1/welcome-%2x%3.png").arg(directory).arg(size.width()).arg(size.height())), "capture Home");
        }
        const QList<QPair<int, QString>> shortcuts{
            {Qt::Key_1, "Scriptures"}, {Qt::Key_2, "Connections"}, {Qt::Key_3, "Study"},
            {Qt::Key_4, "Library"}, {Qt::Key_5, "Media"}, {Qt::Key_6, "Fellowship"}, {Qt::Key_8, "Downloads"}
        };
        const auto *title = window.findChild<QLabel *>("workspaceTitle");
        for (const auto &[key, route] : shortcuts) {
            welcomeButton->setFocus(Qt::TabFocusReason);
            QKeyEvent press(QEvent::KeyPress, key, Qt::AltModifier, QString(QChar(key)));
            QApplication::sendEvent(welcomeButton, &press);
            app.processEvents();
            check(!home->isVisible() && (route == "Scriptures" ? reader->isVisible() : title && title->text() == route),
                  "native shortcut opens " + route);
            welcomeButton->click();
            check(home->isVisible() && homeTabs->isHidden(), "Welcome returns to Home");
        }
#ifndef TESTAMENT_WEBENGINE
        QKeyEvent browserKey(QEvent::KeyPress, Qt::Key_7, Qt::AltModifier, "7");
        QApplication::sendEvent(welcomeButton, &browserKey);
        check(home->isVisible(), "Browser shortcut is unavailable in disabled build");
#endif
        check(navigation("Settings"), "welcome appearance settings are reachable");
        auto *artOption = window.findChild<QCheckBox *>("theme/welcomeArtwork");
        check(artOption && artOption->isVisible(), "decorative artwork setting is visible");
        if (artOption) {
            artOption->click();
            welcomeButton->click();
            window.resize(800, 600);
            app.processEvents();
            const auto *panel = home->findChild<QWidget *>("wordsOfJesus");
            check(home->isVisible() && !window.findChild<CourtyardScene *>()->artworkVisible() && panel &&
                  qAbs(panel->mapTo(home, panel->rect().center()).x() - home->rect().center().x()) < 8 &&
                  !QSettings().value("theme/welcomeArtwork").toBool(), "artwork-disabled Home centers the devotional panel");
            if (!directory.isEmpty()) check(window.grab().save(directory + "/welcome-without-art.png"),
                                            "capture native artwork fallback");
            check(navigation("Settings"), "return to welcome appearance settings");
            artOption->click();
        }
        check(navigation("Scriptures"), "Reader is reachable from Home");
        auto *tree = window.findChild<QTreeWidget *>("scriptureLibraryTree");
        auto *genesis = tree->topLevelItem(0)->child(0)->child(0);
        emit tree->itemActivated(genesis, 0);
        app.processEvents();
    } else {
        check(home && home->isHidden() && welcomeButton && welcomeButton->isHidden(), "Cathedral starts in its original Reader");
    }
    check(parallel->isVisible() && !parallel->isChecked() && !comparison->isVisible(),
          "new profiles default to single-column Scripture");
    QToolButton *overflowButton = nullptr;
    for (auto *button : window.findChildren<QToolButton *>())
        if (button->accessibleName() == (modern ? "Menu" : "All workspaces")) overflowButton = button;
    const QStringList menuOrder{"Scriptures","Reader","Search","Hebrew Scripture","Research","Connections","Atlas",
                                "Genealogies","Chronicles","Lexicon","Commentary","Dictionary","Study","Library",
                                "Media","Media Player","Gallery","Fellowship","Channels","Bulletin Boards",
#ifdef TESTAMENT_WEBENGINE
                                "Browser",
#endif
                                "Downloads","Mail","---","Settings","Help","Study Buddy","---","Quit Testament"};
    QStringList actualOrder;
    if (overflowMenu) for (auto *item:overflowMenu->actions())
        actualOrder.append(item->isSeparator() ? "---" : item->text());
    check(actualOrder==menuOrder && overflowButton,"Menu hierarchy, capability gating and utility separators");
    QList<QToolButton *> mainButtons;
    for (auto *button : window.findChildren<QToolButton *>("navButton"))
        if (button->isCheckable()) mainButtons << button;
    QStringList primaryNames;
    for (auto *button : mainButtons) primaryNames << button->text();
    const QStringList approved{"Scriptures", "Research", "Study", "Library", "Media", "Fellowship",
#ifdef TESTAMENT_WEBENGINE
        "Browser",
#endif
        "Downloads", "Mail"};
    check(primaryNames == approved, "only approved primary workspaces, in order");
    if (modern) {
        if (qEnvironmentVariableIntValue("TESTAMENT_TEST_MISSING_ART") != 0) {
            const QString path = ":/testament-artwork/modern/icons/nav.downloads/38x32.png";
            const auto slot = QSize(38, 32);
            const auto expected = QIcon(":/cathedral/assets/library.png").pixmap(slot).toImage();
            check(!QFile::exists(path) && !expected.isNull() &&
                  toolbarButton(window, "Downloads")->icon().pixmap(slot).toImage() == expected,
                  "actual missing Downloads resource uses Cathedral artwork");
            for (const auto *action : overflowMenu->actions())
                if (action->text() == "Downloads")
                    check(action->icon().pixmap(slot).toImage() == expected, "overflow shares missing-art fallback");
            return failures ? 1 : 0;
        }
        check(window.property("modernAppearance").toBool() && !window.findChild<QFrame *>("masthead"),
              "existing Cathedral preference opens Modern without the masthead");
        check(app.styleSheet().contains("#121418") && !app.styleSheet().contains("masthead.png"),
              "Modern color tokens replace decorative Cathedral stylesheet");
        for (auto *button : mainButtons) {
            check(button->size() == mainButtons.first()->size(), "uniform navigation slot for " + button->text());
            check(button->accessibleName() == button->text() && button->iconSize() == QSize(38, 32),
                  "primary accessible name and logical icon slot for " + button->text());
            for (qreal scale : {1.0, 1.25, 2.0}) {
                const auto pixmap = button->icon().pixmap(QSize(38, 32), scale);
                check(!pixmap.isNull() && qAbs(pixmap.width() - qRound(38 * scale)) <= 1 &&
                      qAbs(pixmap.height() - qRound(32 * scale)) <= 1,
                      QString("render %1 at %2×").arg(button->text()).arg(scale));
            }
        }
    }
    QToolButton *sections = nullptr;
    for (auto *button : window.findChildren<QToolButton *>())
        if (button->accessibleName() == "Current workspace sections") sections = button;
    check(!sections, "legacy contextual selector is absent");
    auto *routeTabs = window.findChild<QTabBar *>("workspaceRouteTabs");
    if (modern) {
        check(routeTabs && routeTabs->isVisible() && !sections &&
              routeTabs->accessibleName() == "Current workspace sections",
              "Modern exposes accessible contextual tabs in place of Sections");
        if (!routeTabs) return 1;
        const auto selectPrimary = [&](const QString &name) {
            for (auto *button : mainButtons) {
                if (button->text() != name) continue;
                button->click();
                app.processEvents();
                return button->isChecked();
            }
            return false;
        };
        const auto *title = window.findChild<QLabel *>("workspaceTitle");
        check(title, "workspace heading exposes the displayed route");
        if (!title) return 1;
        for (const auto *action : overflowMenu->actions()) {
            const auto name = action->text();
            if (action->isSeparator() || name=="Browser" || name=="Study Buddy" || name=="Quit Testament") continue;
            const auto route=name=="Research" ? QStringLiteral("Connections") : name=="Reader" ? QStringLiteral("Scriptures") :
                name=="Media Player" ? QStringLiteral("Media") : name=="Channels" ? QStringLiteral("Fellowship") : name;
            check(navigation(name) && (route == "Scriptures" ? reader->isVisible() : title->text() == route),
                  "direct Menu route opens " + name);
        }
        check(navigation("Atlas"),"Atlas route selected before opening the hierarchy");
        const auto findMenuAction=[&](const QString &name)->QAction *{
            for (auto *action:overflowMenu->actions()) if (action->text()==name) return action;
            return nullptr;
        };
        overflowMenu->popup(QPoint(0,0));
        app.processEvents();
        auto *atlasMenu=findMenuAction("Atlas");
        auto *connectionsMenu=findMenuAction("Connections");
        auto *researchMenu=findMenuAction("Research");
        auto *quitMenu=findMenuAction("Quit Testament");
        check(atlasMenu && atlasMenu->property("workspaceChild").toBool() && atlasMenu->isChecked() &&
              researchMenu && researchMenu->property("workspaceHasChildren").toBool() &&
              !researchMenu->isCheckable() && !researchMenu->icon().isNull() &&
              quitMenu && quitMenu->shortcut()==QKeySequence("Ctrl+Q"),
              "Menu exposes the active child, group icon and distinct Quit shortcut");
        check(overflowMenu->isVisible() && overflowMenu->geometry().height()<=app.primaryScreen()->availableGeometry().height() &&
              overflowMenu->style()->styleHint(QStyle::SH_Menu_Scrollable,nullptr,overflowMenu),
              "Menu popup stays within the available display and permits scrolling");
        overflowMenu->setActiveAction(connectionsMenu);
        QKeyEvent down(QEvent::KeyPress,Qt::Key_Down,Qt::NoModifier);
        QApplication::sendEvent(overflowMenu,&down);
        check(overflowMenu->activeAction()==atlasMenu,"Down moves to the adjacent child in the same menu");
        QKeyEvent enter(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);
        QApplication::sendEvent(overflowMenu,&enter);
        app.processEvents();
        check(!overflowMenu->isVisible() && title->text()=="Atlas","Enter activates a child and dismisses the menu");
        overflowMenu->popup(QPoint(0,0));
        app.processEvents();
        const auto capture=qEnvironmentVariable("TESTAMENT_MENU_CAPTURE");
        if (!capture.isEmpty()) check(overflowMenu->grab().save(capture),"Capture hierarchy at this display scale");
        overflowMenu->setActiveAction(findMenuAction("Reader"));
        for (int i=0;i<menuOrder.size() && overflowMenu->activeAction()!=quitMenu;++i)
            QApplication::sendEvent(overflowMenu,&down);
        const auto quitRow=overflowMenu->actionGeometry(quitMenu);
        check(overflowMenu->activeAction()==quitMenu && overflowMenu->rect().intersects(quitRow),
              "Keyboard can scroll to the bottom Quit action");
        QKeyEvent escapeMenu(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);
        QApplication::sendEvent(overflowMenu,&escapeMenu);
        check(!overflowMenu->isVisible(),"Escape closes the scrolled hierarchy");
        if (app.arguments().contains("--hierarchy-only")) return failures ? 1 : 0;
        check(navigation("Scriptures"), "Menu returns to Scriptures after all direct routes");
        for (auto *button : window.findChildren<QPushButton *>()) {
            if (button->text() != "Hide Study Buddy") continue;
            button->click();
            check(!QSettings().value("buddy/visible").toBool() && navigation("Study Buddy") &&
                  QSettings().value("buddy/visible").toBool(), "Menu restores the hidden Study Buddy");
            break;
        }
        const QList<QPair<QString, QStringList>> expected{
            {"Scriptures", {"Scriptures", "Search", "Hebrew Scripture"}},
            {"Research", {"Connections", "Atlas", "Genealogies", "Chronicles", "Lexicon", "Commentary", "Dictionary"}},
            {"Study", {}}, {"Library", {}}, {"Media", {"Media", "Gallery"}},
            {"Fellowship", {"Fellowship", "Bulletin Boards"}},
#ifdef TESTAMENT_WEBENGINE
            {"Browser", {}},
#endif
            {"Downloads", {}}, {"Mail", {}},
        };
        for (const auto &[group, routes] : expected) {
            if (group == "Browser") continue; // Browser's separate fixture qualifies activation.
            check(selectPrimary(group), "primary route opens " + group);
            check(routeTabs->isVisible() == !routes.isEmpty() && !sections,
                  "contextual strip visibility for " + group);
            if (routes.isEmpty()) {
                check(title->text() == group, "singleton route displays " + group);
                continue;
            }
            check(routeTabs->count() == routes.size(), "retains route count for " + group);
            if (routeTabs->count() != routes.size()) continue;
            for (int index = 0; index < routes.size(); ++index) {
                const auto &route = routes.at(index);
                const auto label = route == "Scriptures" ? QStringLiteral("Reader") : route;
                check(routeTabs->tabText(index) == label && routeTabs->accessibleTabName(index) == label &&
                      routeTabs->tabData(index).toString() == route, "preserved route and accessible name for " + label);
                routeTabs->setCurrentIndex(index);
                app.processEvents();
                check(routeTabs->currentIndex() == index &&
                      (route == "Scriptures" ? reader->isVisible() : title->text() == route),
                      "contextual tab opens " + route);
            }
        }
        for (const auto &[group, routes] : expected) {
            if (routes.isEmpty()) continue;
            check(selectPrimary(group) && routeTabs->tabData(routeTabs->currentIndex()).toString() == routes.last() &&
                  title->text() == routes.last(), "primary restores last contextual route for " + group);
        }
        check(navigation("Settings") && routeTabs->isHidden(), "global Settings has no contextual strip");
        check(navigation("Help") && routeTabs->isHidden(), "global Help has no contextual strip");
        check(navigation("Scriptures"), "global Menu explicitly navigates to Reader");
        auto *accessible = QAccessible::queryAccessibleInterface(routeTabs);
        check(accessible && accessible->role() == QAccessible::PageTabList, "native accessibility exposes a tab list");
        routeTabs->setFocus(Qt::TabFocusReason);
        QKeyEvent right(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
        QApplication::sendEvent(routeTabs, &right);
        app.processEvents();
        check(title->text() == "Search" && routeTabs->hasFocus(),
              "Right arrow opens Search and preserves tab keyboard focus");
        QKeyEvent left(QEvent::KeyPress, Qt::Key_Left, Qt::NoModifier);
        QApplication::sendEvent(routeTabs, &left);
        app.processEvents();
        check(reader->isVisible() && routeTabs->currentIndex() == 0, "Left arrow returns to Reader");
        check(navigation("Connections"), "overflow preserves direct Connections route");
        window.resize(800, 600);
        routeTabs->setMaximumWidth(200);
        routeTabs->setFocus(Qt::TabFocusReason);
        app.processEvents();
        bool scrollButtonVisible = false;
        for (const auto *button : routeTabs->findChildren<QToolButton *>())
            scrollButtonVisible |= button->isVisible();
        check(scrollButtonVisible && routeTabs->elideMode() == Qt::ElideNone,
              "constrained strip uses scroll buttons and keeps full labels");
        for (int index = 1; index < routeTabs->count(); ++index) {
            QKeyEvent next(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
            QApplication::sendEvent(routeTabs, &next);
        }
        const auto lastTab = routeTabs->tabRect(routeTabs->currentIndex());
        check(title->text() == "Dictionary" && routeTabs->hasFocus() &&
              lastTab.isValid() && routeTabs->rect().contains(lastTab.center()),
              "keyboard can activate and reveal the last overflowed route");
        routeTabs->setMaximumWidth(QWIDGETSIZE_MAX);
    }
    check(navigation("Scriptures"), "route back to Scripture after contextual switching");
    check(!navigation("Parallel"), "Parallel is not a navigation workspace");
    check(reader->isVisible() && reader->toPlainText().contains("In the beginning"), "initial Scripture view");
    for (const QSize &size : {QSize(800, 600), QSize(1024, 768), QSize(1280, 720),
                              QSize(1440, 900), QSize(1920, 1080)}) {
        window.resize(size);
        app.processEvents();
        check(overflowButton && overflowButton->isVisible() &&
              window.rect().contains(overflowButton->mapTo(&window,overflowButton->rect().bottomRight())),
              QString("workspace menu reachable at %1×%2").arg(size.width()).arg(size.height()));
        auto *navigationScroll = qobject_cast<QScrollArea *>(mainButtons.first()->parentWidget()->parentWidget()->parentWidget());
        for (auto *button : mainButtons) {
            if (navigationScroll) navigationScroll->ensureWidgetVisible(button, 0, 0);
            check(button->isVisibleTo(&window) &&
                (window.childAt(button->mapTo(&window, button->rect().center())) == button),
                QString("%1 primary button hit-test at %2×%3").arg(button->text()).arg(size.width()).arg(size.height()));
        }
        if (navigationScroll) navigationScroll->horizontalScrollBar()->setValue(0);
        check(window.size() == size && reader->viewport()->width() >= 140 &&
              reader->viewport()->height() >= 70,
              QString("reader layout at %1×%2 (%3×%4 viewport)").arg(size.width()).arg(size.height())
              .arg(reader->viewport()->width()).arg(reader->viewport()->height()));
        auto directory = qEnvironmentVariable("TESTAMENT_SCREENSHOTS");
        if (!directory.isEmpty() && size == QSize(1440, 900))
            check(window.grab().save(directory + "/reader.png"), "capture reader");
    }
    auto buttonNamed = [&](const QString &text) -> QPushButton * {
        for (auto *button : window.findChildren<QPushButton *>())
            if (button->text() == text) return button;
        return nullptr;
    };
    auto *historyBack = buttonNamed("Back");
    auto *historyForward = buttonNamed("Forward");
    if (!historyBack || !historyForward) return 1;
    const int initialScroll = reader->verticalScrollBar()->maximum() / 2;
    reader->verticalScrollBar()->setValue(initialScroll);
    check(navigation("Search") && results->isVisible() && !reader->isVisible(), "Search workspace opens");
    historyBack->click();
    app.processEvents();
    check(reader->isVisible() && initialScroll > 0 && reader->verticalScrollBar()->value() == initialScroll,
          "research back restores Scripture position");
    historyForward->click();
    app.processEvents();
    check(results->isVisible(), "research forward restores workspace");
    window.resize(800, 600);
    app.processEvents();
    check(results->viewport()->width() >= 140 && results->viewport()->height() >= 70,
          QString("Search result viewport at 800×600 (%1×%2)").arg(results->viewport()->width())
          .arg(results->viewport()->height()));
    window.resize(1440, 900);
    app.processEvents();
    QComboBox *input = nullptr, *editionFilter = nullptr;
    QPushButton *submit = nullptr, *clear = nullptr;
    for (auto *box : window.findChildren<QComboBox *>())
        if (box->accessibleName() == "Scripture search") input = box;
        else if (box->accessibleName() == "Translation filter") editionFilter = box;
    for (auto *button : window.findChildren<QPushButton *>()) {
        if (button->text() == "Search") submit = button;
        if (button->text() == "Clear history") clear = button;
    }
    if (!input || !submit || !clear || !editionFilter) return 1;
    editionFilter->setCurrentIndex(editionFilter->findData("eng-asv"));
    input->setEditText("John 3:16");
    submit->click();
    QElapsedTimer time;
    time.start();
    while (!submit->isEnabled() && time.elapsed() < 3000) {
        app.processEvents();
        QThread::msleep(5);
    }
    check(results->toPlainText().contains("John 3:16") && results->toPlainText().contains("God so loved"),
          "async reference search displays original verse");
    emit results->anchorClicked(QUrl("cite:0"));
    check(app.clipboard()->text().contains("John 3:16"), "copy with citation");
    auto directory = qEnvironmentVariable("TESTAMENT_SCREENSHOTS");
    if (!directory.isEmpty()) check(window.grab().save(directory + "/search.png"), "capture search");
    check(QSettings().value("search/history").toStringList().contains("John 3:16"), "search history written");
    clear->click();
    check(QSettings().value("search/history").toStringList().isEmpty(), "search history cleared");
    emit results->anchorClicked(QUrl("read:0"));
    app.processEvents();
    check(reader->isVisible() && !results->isVisible() && reader->toPlainText().contains("God so loved")
          && !reader->extraSelections().isEmpty(), "result opens verse with temporary emphasis");
    check(navigation("Study") && !reader->isVisible(), "Study workspace opens");
    for (auto *box : window.findChildren<QComboBox *>())
        if (box->findData("history") >= 0) box->setCurrentIndex(box->findData("history"));
    bool hasHistory = false;
    for (auto *list : window.findChildren<QListWidget *>()) {
        for (int index = 0; index < list->count(); ++index) {
            if (list->item(index)->text().contains("John 3")) hasHistory = true;
        }
    }
    check(hasHistory, "recent passage visible in Study");
    check(navigation("Scriptures") && reader->isVisible(), "reader remains available after workspace switches");
    check(navigation("Library"), "Library workspace opens");
    bool webListed = false, asvListed = false;
    for (auto *list : window.findChildren<QListWidget *>()) {
        if (list->accessibleName() != "Installed modules") continue;
        webListed = !list->findItems("World English Bible", Qt::MatchExactly).isEmpty();
        asvListed = !list->findItems("American Standard Version", Qt::MatchExactly).isEmpty();
    }
    check(webListed && asvListed, "registered WEB and ASV shown in Library");
    bool catalogEntry = false;
    for (auto *category : window.findChildren<QListWidget *>()) {
        if (!category->isVisible() || category->accessibleName() != "Resource categories") continue;
        const auto matches = category->findItems("Geographic datasets", Qt::MatchExactly);
        if (!matches.isEmpty()) category->setCurrentItem(matches.first());
    }
    for (auto *modules : window.findChildren<QListWidget *>())
        if (modules->isVisible() && modules->accessibleName() == "Installed modules")
            catalogEntry = !modules->findItems("OpenBible.info Bible Geocoding", Qt::MatchExactly).isEmpty();
    check(catalogEntry, "verified local catalog includes qualified atlas dataset");
    check(navigation("Scriptures"), "return to Scripture before changing reading mode");
    const auto passage = reader->toPlainText();
    const int singleWidth = reader->viewport()->width();
    parallel->click();
    app.processEvents();
    check(parallel->isChecked() && comparison->isVisible() && primary->isVisible() && secondary->isVisible()
          && reader->toPlainText() == passage && comparison->toPlainText().contains("God so loved")
          && primary->currentData() != secondary->currentData(), "parallel retains chapter and uses distinct editions");
    auto *nextChapter = [&]() -> QPushButton * {
        for (auto *button : window.findChildren<QPushButton *>())
            if (button->text() == "Next") return button;
        return nullptr;
    }();
    if (!nextChapter) return 1;
    nextChapter->click();
    app.processEvents();
    check(reader->toPlainText().contains("Samaria") && comparison->toPlainText().contains("Samaria"),
          "next chapter moves both columns from John 3 to John 4");
    parallel->click();
    app.processEvents();
    check(!comparison->isVisible() && reader->viewport()->width() >= singleWidth &&
          reader->toPlainText().contains("Samaria"), "return to full-width primary at the advanced chapter");
    parallel->click();
    app.processEvents();
    const auto previousEdition = primary->currentData();
    primary->setCurrentIndex(primary->findData(secondary->currentData()));
    app.processEvents();
    check(primary->currentData() != previousEdition && secondary->currentData() == previousEdition &&
          reader->toPlainText().contains("Samaria") && comparison->toPlainText().contains("Samaria"),
          "primary edition change preserves passage and keeps the comparison distinct");
    check(QSettings().value("reader/parallel").toBool(), "reading mode saved");

    const auto secondaryId = secondary->currentData().toString();
    const auto secondaryName = secondary->currentText();
    const auto verseCursor = comparison->document()->find("Therefore", 0, QTextDocument::FindFlags{});
    const auto position = comparison->cursorRect(verseCursor).center();
    auto chooseVerseAction = [&](const QString &title) {
        bool invoked = false;
        QTimer::singleShot(0, &window, [&] {
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            if (!menu) return;
            for (auto *action : menu->actions()) {
                if (action->text() == title) {
                    action->trigger();
                    invoked = true;
                    break;
                }
            }
            menu->close();
        });
        emit comparison->customContextMenuRequested(position);
        return invoked;
    };
    check(chooseVerseAction("Copy verse with reference") &&
          app.clipboard()->text().contains("John 4:1 (" + secondaryName + ')'),
          "comparison copy cites its own translation and verse");
    PersonalStore studyProbe;
    const StudyPassage rightVerse{secondaryId, "JHN", 4, "1"};
    check(chooseVerseAction("Bookmark verse") &&
          studyProbe.open(temporary.filePath("personal.sqlite")) &&
          studyProbe.entries("bookmark").value(0).passage.translation == secondaryId &&
          studyProbe.entries("bookmark").value(0).passage.firstVerse == "1",
          "comparison bookmark uses its own translation and verse");
    check(studyProbe.save({0, "highlight", rightVerse, "sage"}), "seed comparison highlight");
    parallel->click();
    parallel->click();
    app.processEvents();
    bool colored = false;
    for (auto block = comparison->document()->begin(); block.isValid(); block = block.next())
        for (auto part = block.begin(); !part.atEnd(); ++part)
            colored |= part.fragment().charFormat().background().color() == QColor("#cbd5a8");
    check(colored, "comparison renders its saved highlight after switching");
    auto fontAtVerse = [](QTextBrowser *browser) {
        auto cursor = browser->document()->find("Samaria");
        return QFontInfo(cursor.charFormat().font());
    };
    auto matchesFont = [&] {
        const auto left = fontAtVerse(reader), right = fontAtVerse(comparison);
        return left.family() == right.family() && left.pointSizeF() == right.pointSizeF() &&
               left.weight() == right.weight() && left.pointSizeF() > 0;
    };
    check(matchesFont() && reader->document()->documentMargin() == comparison->document()->documentMargin(),
          "effective document fonts and margins match");
    const auto initialSize = fontAtVerse(reader).pointSizeF();
    for (auto *menu : window.findChildren<QMenu *>())
        for (auto *action : menu->actions())
            if (action->text() == "Increase Scripture size") action->trigger();
    check(matchesFont() && fontAtVerse(reader).pointSizeF() > initialSize, "size control changes rendered size on both");
    const auto leftVerse = reader->document()->find("Samaria");
    const auto rightVerseText = comparison->document()->find("Samaria");
    check(leftVerse.blockFormat().lineHeight() == rightVerseText.blockFormat().lineHeight() &&
          leftVerse.blockFormat().lineHeight() == 140 &&
          leftVerse.blockFormat().bottomMargin() == rightVerseText.blockFormat().bottomMargin(),
          "shared rendered line and paragraph spacing");
    for (auto *menu : window.findChildren<QMenu *>()) {
        for (auto *action : menu->actions()) {
            if (action->text() != "Line spacing…") continue;
            QTimer::singleShot(0, &window, [] {
                if (auto *dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget())) {
                    dialog->setIntValue(165);
                    dialog->accept();
                }
            });
            action->trigger();
        }
    }
    check(reader->document()->find("Samaria").blockFormat().lineHeight() == 165 &&
          comparison->document()->find("Samaria").blockFormat().lineHeight() == 165,
          "line-spacing control updates both rendered documents");
    auto *leftScroll = reader->verticalScrollBar();
    auto *rightScroll = comparison->verticalScrollBar();
    QCheckBox *linkScroll = nullptr;
    for (auto *option : window.findChildren<QCheckBox *>())
        if (option->text().startsWith("Link scroll")) linkScroll = option;
    if (!linkScroll) return 1;
    rightScroll->setValue(0);
    leftScroll->setValue(leftScroll->maximum() / 2);
    check(rightScroll->maximum() > 0 && rightScroll->value() == 0, "scroll is independent by default");
    linkScroll->setChecked(true);
    check(qAbs(rightScroll->value() - rightScroll->maximum() / 2) <= 2,
          "optional scroll link follows chapter fraction");
    leftScroll->setValue(leftScroll->maximum());
    nextChapter->click();
    check(leftScroll->value() == 0 && rightScroll->value() == 0, "new chapter resets both linked scroll positions");
    linkScroll->setChecked(false);
    for (const QSize &size : {QSize(800, 600), QSize(1024, 768), QSize(1280, 720),
                              QSize(1440, 900), QSize(1920, 1080)}) {
        window.resize(size);
        app.processEvents();
        check(overflowButton && overflowButton->isVisible() &&
              window.rect().contains(overflowButton->mapTo(&window,overflowButton->rect().bottomRight())),
              QString("workspace menu reachable at %1×%2").arg(size.width()).arg(size.height()));
        check(window.size() == size && reader->viewport()->width() >= 140 &&
              comparison->viewport()->width() >= 140 && reader->viewport()->height() >= 70 &&
              comparison->viewport()->height() >= 70 && parallel->isVisible() && secondary->isVisible(),
              QString("parallel at %1×%2 (%3×%4 and %5×%6 viewports)").arg(size.width()).arg(size.height())
              .arg(reader->viewport()->width()).arg(reader->viewport()->height())
              .arg(comparison->viewport()->width()).arg(comparison->viewport()->height()));
        if (!directory.isEmpty() && size == QSize(1440, 900))
            check(window.grab().save(directory + "/parallel.png"), "capture integrated parallel");
    }
    check(navigation("Search"), "search remains available from parallel mode");
    input->setEditText("John 3:16");
    submit->click();
    time.restart();
    while (!submit->isEnabled() && time.elapsed() < 3000) {
        app.processEvents();
        QThread::msleep(5);
    }
    emit results->anchorClicked(QUrl("read:0"));
    app.processEvents();
    check(parallel->isChecked() && comparison->isVisible() && reader->toPlainText().contains("God so loved") &&
          comparison->toPlainText().contains("God so loved") && !reader->extraSelections().isEmpty(),
          "search opens the requested verse inside the persisted parallel mode");
    check(navigation("Connections") && window.statusBar(), "Connections workspace opens");
    bool emptyConnections = false;
    for (auto *label : window.findChildren<QLabel *>())
        if (label->isVisible() && label->text().contains("No connections for this passage")) emptyConnections = true;
    check(emptyConnections, "Connections shows personal-data empty state");
    for (auto *tabs : window.findChildren<QTabWidget *>())
        if (tabs->tabText(1) == "Sourced cross-references") tabs->setCurrentIndex(1);
    bool sourced = false;
    for (auto *list : window.findChildren<QListWidget *>())
        if (list->isVisible() && list->accessibleName() == "Sourced cross-references" && list->count()) sourced = true;
    check(sourced, "Connections shows sourced links for the current chapter");
    if (!directory.isEmpty()) check(window.grab().save(directory + "/connections.png"), "capture sourced connections");
    if (auto *button=buttonNamed("Graph")) button->click();
    QGraphicsView *links=nullptr;
    QListWidget *linkRows=nullptr;
    for (auto *view : window.findChildren<QGraphicsView *>())
        if (view->accessibleName()=="Cross-reference relationship graph") links=view;
    for (auto *items : window.findChildren<QListWidget *>())
        if (items->accessibleName()=="Sourced cross-references") linkRows=items;
    auto countNodes=[&] {
        int count=0;
        if (links) for (auto *item : links->scene()->items()) if (item->flags() & QGraphicsItem::ItemIsSelectable) ++count;
        return count;
    };
    const auto roots=countNodes();
    const auto initialLinks=linkRows ? linkRows->count() : 0;
    auto *expand=buttonNamed("Expand node");
    QElapsedTimer graphTimer;
    graphTimer.start();
    if (linkRows && expand) {
        for (int index=0; index<qMin(12,initialLinks) && linkRows->count()==initialLinks; ++index) {
            linkRows->setCurrentRow(index);
            expand->click();
        }
    }
    log << "Graph expansion fixture " << graphTimer.nsecsElapsed()/1000000.0 << " ms" << Qt::endl;
    const bool expanded=links && links->isVisible() && roots>0 && roots<=12 && countNodes()>roots && countNodes()<=18;
    check(expanded,"connections graph adds a bounded branch");
    if (expanded && !qEnvironmentVariable("TESTAMENT_SCREENSHOTS").isEmpty()) check(window.grab().save(qEnvironmentVariable("TESTAMENT_SCREENSHOTS")+"/connections-branch.png"),"capture expanded Connections");
    if (auto *collapse=buttonNamed("Collapse branch")) collapse->click();
    check(countNodes()==roots,"collapse restores the initial graph");
    check(navigation("Atlas") && !reader->isVisible() && !comparison->isVisible(), "Atlas is separate from Scripture");
    bool hasAtlas = false;
    for (auto *list : window.findChildren<QListWidget *>())
        if (list->isVisible() && list->accessibleName() == "Atlas places" && list->count() > 1000) hasAtlas = true;
    check(hasAtlas, "Atlas loads qualified publisher gazetteer");
    bool canSavePlace = false;
    for (auto *button : window.findChildren<QPushButton *>())
        if (button->isVisible() && button->text() == "Save place to Study") canSavePlace = button->isEnabled();
    check(canSavePlace, "selected atlas place can be saved");
    for (auto *map : window.findChildren<QGraphicsView *>()) {
        if (map->accessibleName() != "Offline geography map") continue;
        bool coastline = false;
        for (auto *item : map->scene()->items())
            coastline |= item->data(1).toString() == "basemap";
        check(coastline, "Atlas renders qualified modern coastline layer");
        window.resize(800, 600);
        app.processEvents();
        check(map->isVisible() && map->viewport()->width() >= 110 && map->viewport()->height() >= 100,
              QString("map usable at 800×600 (%1×%2)").arg(map->viewport()->width()).arg(map->viewport()->height()));
    }
    window.resize(1440, 900);
    app.processEvents();
    if (!directory.isEmpty()) check(window.grab().save(directory + "/atlas.png"), "capture Atlas");
    check(navigation("Lexicon"), "lexicon workspace opens");
    for (auto *entry : window.findChildren<QLineEdit *>()) {
        if (entry->accessibleName() != "Lexicon search") continue;
        entry->setText("H7225");
        emit entry->returnPressed();
    }
    bool rightToLeft = false;
    for (auto *label : window.findChildren<QLabel *>()) {
        if (label->isVisible() && label->accessibleName() == "Original script")
            rightToLeft = label->layoutDirection() == Qt::RightToLeft && label->text() == "רֵאשִׁית";
    }
    check(rightToLeft, "Hebrew lemma is rendered with combining marks and RTL direction");
    if (!directory.isEmpty()) check(window.grab().save(directory + "/lexicon.png"), "capture Lexicon");
    check(navigation("Scriptures"), "return to Scripture before original-language reading");
    for (auto *menu : window.findChildren<QMenu *>())
        for (auto *action : menu->actions())
            if (action->text() == "Read Hebrew Scripture") action->trigger();
    app.processEvents();
    bool hebrewRendered = false;
    for (auto *browser : window.findChildren<QTextBrowser *>())
        if (browser->isVisible() && browser->accessibleName() == "Hebrew source text")
            hebrewRendered = browser->layoutDirection() == Qt::RightToLeft &&
                             browser->toPlainText().contains("וַ/יְהִ֗י");
    check(hebrewRendered, "Hebrew Ruth displays real source and RTL orientation");
    if (!directory.isEmpty()) check(window.grab().save(directory + "/hebrew-ruth.png"), "capture Hebrew Ruth");
    check(navigation("Library"), "return to Library for reference works");
    if (!directory.isEmpty()) check(window.grab().save(directory + "/library.png"), "capture Library");
    if (auto *dictionary = buttonNamed("Bible Dictionary")) dictionary->click();
    else return 1;
    // Held review dictionaries stay closed unless a managed collection was installed.
    const bool eastonOffered = !managedCollectionPath("easton").isEmpty() || !managedCollectionPath("smith").isEmpty();
    int dictionaryRows = -1;
    for (auto *list : window.findChildren<QListWidget *>())
        if (list->isVisible() && list->accessibleName() == "Reference works results") dictionaryRows = list->count();
    bool honestAbsence = false;
    for (auto *label : window.findChildren<QLabel *>())
        honestAbsence |= label->isVisible() && label->text().startsWith("No Bible dictionary is installed");
    if (eastonOffered)
        check(dictionaryRows > 0 && !honestAbsence, "Library opens an installed dictionary");
    else
        check(dictionaryRows == 0 && honestAbsence, "Library reports that no dictionary is installed instead of an empty list");
    if (!directory.isEmpty()) check(window.grab().save(directory + "/dictionary.png"), "capture Dictionary");
    historyBack->click();
    if (auto *commentary = buttonNamed("Matthew Henry")) commentary->click();
    else return 1;
    app.processEvents();
    bool commentaryLoaded = false;
    for (auto *label : window.findChildren<QLabel *>())
        commentaryLoaded |= label->isVisible() && label->text().contains("Traditional commentary");
    check(commentaryLoaded, "Library opens attributed commentary");
    if (!directory.isEmpty()) check(window.grab().save(directory + "/commentary.png"), "capture Commentary");
    const QList<QPair<QString, QString>> researchWorkspaces{
        {"Genealogies", "Textual family tree"}, {"Chronicles", "Narrative timeline"}};
    for (const auto &entry : researchWorkspaces) {
        check(navigation(entry.first), entry.first + " opens");
        bool populated = false;
        for (auto *tree : window.findChildren<QTreeWidget *>())
            if (tree->isVisible() && tree->accessibleName() == entry.second) populated = tree->topLevelItemCount() > 0;
        check(populated, entry.first + " shows source-linked records");
        if (!directory.isEmpty())
            check(window.grab().save(directory + '/' + entry.first.toLower() + ".png"), "capture " + entry.first);
    }
    if (auto *plot=buttonNamed("Timeline")) plot->click();
    app.processEvents();
    bool relativeGraph=false;
    for (auto *view : window.findChildren<QGraphicsView *>()) {
        if (view->accessibleName()!="Relative chronology graph" || !view->isVisible()) continue;
        int nodes=0;
        for (auto *item : view->scene()->items()) if (item->flags() & QGraphicsItem::ItemIsSelectable) ++nodes;
        relativeGraph=nodes==20;
    }
    check(relativeGraph,"Chronicles visualizes twenty source-backed relative events");
    if (relativeGraph && !directory.isEmpty())
        check(window.grab().save(directory+"/chronicles-timeline.png"),"capture Chronicles timeline");
    const auto fixturePath = QFileInfo(temporary.filePath("artwork.png")).absoluteFilePath();
    QImage artwork(120, 80, QImage::Format_RGB32);
    artwork.fill(QColor("#b69863"));
    check(artwork.save(fixturePath) && readGalleryImage(fixturePath).size() == artwork.size(),
          "Gallery decodes bounded local PNG");
    check(readGalleryImage("https://example.invalid/artwork.png").isNull() &&
          readGalleryImage(temporary.filePath("unknown.png")).isNull(),
          "Gallery rejects remote and missing images");
    QFile svgFixture(temporary.filePath("bounded.svg"));
    check(svgFixture.open(QIODevice::WriteOnly) &&
        svgFixture.write("<svg xmlns='http://www.w3.org/2000/svg' width='16' height='12'><rect width='16' height='12' fill='red'/></svg>") > 0,
        "create bounded SVG fixture");
    svgFixture.close();
    check(readGalleryImage(svgFixture.fileName()).size() == QSize(16,12), "Gallery renders bounded SVG");
    check(svgFixture.open(QIODevice::WriteOnly|QIODevice::Truncate) &&
        svgFixture.write("<svg xmlns='http://www.w3.org/2000/svg' width='16' height='12'><image href='file:///etc/passwd'/></svg>") > 0,
        "create unsupported SVG fixture");
    svgFixture.close();
    check(readGalleryImage(svgFixture.fileName()).isNull(), "Gallery rejects external SVG references");

    QSettings().setValue("gallery/catalog", QVariantMap{{"fixture", QVariantMap{
        {"id", "fixture"}, {"title", "Disposable artwork fixture"}, {"path", fixturePath},
        {"credit", "<b>Fixture credit</b>"}}}});
    GalleryWorkspace galleryFixture(nullptr);
    check(galleryFixture.openItem("fixture"), "Gallery opens stored artwork by ID");
    bool plainAttribution = false;
    for (auto *label : galleryFixture.findChildren<QLabel *>())
        plainAttribution |= label->text().contains("<b>Fixture credit</b>") && label->textFormat() == Qt::PlainText;
    check(plainAttribution, "Gallery keeps imported attribution as plain text");
    QSettings().remove("gallery/catalog");
    check(navigation("Gallery"), "Gallery workspace opens");
    if (!directory.isEmpty()) check(window.grab().save(directory + "/gallery.png"), "capture Gallery");
    check(navigation("Media"), "Media workspace opens");
    if (!directory.isEmpty()) check(window.grab().save(directory + "/media.png"), "capture Media");
    auto overflow=[&](const QString &name){
        if (!overflowMenu) return false;
        for(auto *action:overflowMenu->actions()) if(action->text()==name){action->trigger();app.processEvents();return true;}
        return false;
    };
    auto *downloadPage=dynamic_cast<DownloadsWorkspace *>(window.findChild<QWidget *>("downloadsWorkspace"));
    QFile downloadFixture(temporary.filePath("Offline study example.txt"));
    if (downloadFixture.open(QIODevice::WriteOnly)) { downloadFixture.write("A local test resource."); downloadFixture.close(); }
    const auto stagedId=downloadPage ? downloadPage->queue.addLocal(downloadFixture.fileName()) : QString{};
    check(!stagedId.isEmpty() && downloadPage->queue.start(stagedId),"Downloads shares the explicit local acquisition queue");
    QElapsedTimer acquisition;
    acquisition.start();
    while (downloadPage && downloadPage->queue.activeCount() && acquisition.elapsed()<1000) {
        app.processEvents(); QThread::msleep(1);
    }
    check(downloadPage && !downloadPage->queue.verifiedPath(stagedId).isEmpty() && downloadPage->openJob(stagedId),
          "staged example survives verification");
    const auto picker=[&](const QString &name) -> QComboBox * {
        for (auto *box : window.findChildren<QComboBox *>())
            if (box->accessibleName()==name) return box;
        return nullptr;
    };
    auto *networks=picker("IRC network directory");
    auto *channels=picker("Suggested IRC channels");
    auto *providers=picker("Usenet server directory");
    auto *feeds=picker("Feed directory");
    auto *boards=picker("BBS directory");
    check(networks && networks->findData("irc-oftc")>=0 && networks->findData("irc-rizon")>=0,
          "Documented and unverified networks are listed");
    if (networks) networks->setCurrentIndex(networks->findData("irc-rizon"));
    if (auto *ircDirectory = static_cast<EndpointDirectory *>(window.findChild<QWidget *>("ircEndpointDirectory")))
        check(ircDirectory->selected().host.isEmpty(), "Unverified network endpoints cannot be connected");
    if (networks) networks->setCurrentIndex(networks->findData("irc-oftc"));
    check(channels && channels->findText("#christian-fellowship")>=0 && channels->currentIndex()<0,
          "Network selection offers channels without joining");
    if (networks) networks->setCurrentIndex(-1);
    check(providers && providers->findData("phreaknet")>=0 && providers->findData("usenet-farm")>=0,
          "Provider selector includes documented endpoints and metadata-only providers");
    check(feeds && feeds->findText("Bible Gateway Verse of the Day · suggested")>=0,
          "Bible Gateway appears alongside local feeds");
    check(boards && boards->findData("bible-bbs")>=0 && boards->findData("christian-fellowship-bbs")>=0,
          "Historical boards are selectable directly");
    check(navigation("Search"),"Search opens for installed Library text");
    auto *scope=picker("Search scope");
    auto *query=picker("Scripture search");
    QPushButton *submitLibrary=nullptr;
    for (auto *button : window.findChildren<QPushButton *>())
        if (button->isVisible() && button->text()=="Search") submitLibrary=button;
    QElapsedTimer librarySearch;
    librarySearch.start();
    if (scope && query && submitLibrary) {
        scope->setCurrentText("Library");
        query->setEditText("Ezekiel");
        submitLibrary->click();
    }
    check(results && results->toPlainText().contains("World English Bible Glossary") &&
          results->toHtml().contains("library:"),"Library FTS result is labeled and linked inline");
    log << "Inline Library search " << librarySearch.nsecsElapsed()/1000000.0 << " ms" << Qt::endl;
    if (scope) scope->setCurrentText("Scriptures");
    const QList<QSize> sizes{{800,600},{1024,768},{1280,720},{1440,900},{1920,1080}};
    for(const auto &size:sizes){
        window.resize(size);app.processEvents();
        check(navigation("Media"),QString("Media reachable at %1×%2").arg(size.width()).arg(size.height()));
        for (auto *tab : window.findChildren<QTabWidget *>()) {
            if (!tab->isVisible() || tab->tabText(0)!="Audio") continue;
            check(tab->count()==4 && tab->width()>=200 && tab->height()>=90 && window.size()==size,
                  "Four Media tabs fit the workspace");
            tab->setCurrentIndex(2);
            app.processEvents();
            auto *podcast=picker("Podcast directory");
            check(podcast && podcast->isVisible() && podcast->findText("Truth For Life Sermons · suggested")>=0,
                  "Documented podcast selector is accessible");
            tab->setCurrentIndex(0);
        }
        check(navigation("Study"),QString("Study reachable at %1×%2").arg(size.width()).arg(size.height()));
        bool studyTabs=false;
        for (auto *tab : window.findChildren<QTabBar *>())
            if (tab->accessibleName()=="Study sections" && tab->isVisible())
                studyTabs=tab->count()==4 && tab->rect().contains(tab->tabRect(3));
        check(studyTabs,"Study sections remain accessible");
        check(navigation("Search") && results->isVisible() && results->viewport()->width()>=120 &&
              results->viewport()->height()>=60 && window.size()==size,
              QString("Search usable at %1×%2").arg(size.width()).arg(size.height()));
        check(navigation("Library"),QString("Library reachable at %1×%2").arg(size.width()).arg(size.height()));
        bool libraryDetails=false;
        for (auto *pane:window.findChildren<QPlainTextEdit *>())
            if (pane->accessibleName()=="Module information" && pane->isVisible())
                libraryDetails=pane->viewport()->width()>=100 && pane->viewport()->height()>=70;
        check(libraryDetails && window.size()==size,"Library details remain usable");
        check(overflow("Downloads"),QString("Downloads reachable at %1×%2").arg(size.width()).arg(size.height()));
        auto *downloadTable=downloadPage ? downloadPage->findChild<QTableWidget *>() : nullptr;
        check(downloadTable && downloadTable->isVisible() && downloadTable->viewport()->height()>=60 &&
              window.size()==size && downloadTable->rowCount()==1,
              QString("Downloads table usable (%1×%2, window %3×%4, %5 rows)")
                  .arg(downloadTable ? downloadTable->viewport()->width() : -1)
                  .arg(downloadTable ? downloadTable->viewport()->height() : -1)
                  .arg(window.width()).arg(window.height()).arg(downloadTable ? downloadTable->rowCount() : -1));
        if (!directory.isEmpty() && size==QSize(1440,900))
            check(window.grab().save(directory+"/downloads.png"),"capture staged Downloads example");
        check(overflow("Fellowship"),QString("Fellowship reachable at %1×%2").arg(size.width()).arg(size.height()));
        bool chat=false;
        for(auto *widget:window.findChildren<QPlainTextEdit *>())
            if(widget->accessibleName()=="IRC message history"&&widget->isVisible())chat=widget->viewport()->height()>=60;
        check(chat && window.size()==size,"Fellowship history usable");
        if (size == QSize(800, 600)) {
            for (auto *box : window.findChildren<QComboBox *>())
                if (box->isVisible() && box->accessibleName() == "Suggested IRC channels") {
                    QStyleOptionComboBox option;
                    option.initFrom(box);
                    option.frame = true;
                    const auto edit = box->style()->subControlRect(QStyle::CC_ComboBox, &option,
                                                                  QStyle::SC_ComboBoxEditField, box);
                    check(box->fontMetrics().horizontalAdvance(box->placeholderText()) <= edit.width() &&
                          box->toolTip() == (box->currentIndex() < 0 ? QStringLiteral("Suggested channels") : box->currentText()),
                          "compact Fellowship fits Channels and exposes the full suggested-channel tooltip");
                }
        }
        if(!directory.isEmpty()&&size==QSize(1440,900))
            check(window.grab().save(directory+"/fellowship.png"),"capture Fellowship");
        for (auto *tabs : window.findChildren<QTabWidget *>()) {
            for (int tab=0;tab<tabs->count();++tab) {
                if (tabs->tabText(tab)!="Usenet" || !tabs->isVisible()) continue;
                tabs->setCurrentIndex(tab);
                QApplication::processEvents();
                int readerHeight=-1;
                for (auto *widget:tabs->currentWidget()->findChildren<QPlainTextEdit *>())
                    if (widget->accessibleName()=="Usenet article text") readerHeight=widget->isVisible() ? widget->viewport()->height() : -1;
                check(readerHeight>=28 && window.size()==size,QString("Usenet reader usable at %1×%2 (%3 px, window %4×%5)")
                      .arg(size.width()).arg(size.height()).arg(readerHeight).arg(window.width()).arg(window.height()));
                tabs->setCurrentIndex(0);
            }
        }
        check(overflow("Bulletin Boards"),QString("BBS reachable at %1×%2").arg(size.width()).arg(size.height()));
        bool screen=false;
        for(auto *widget:window.findChildren<QWidget *>())
            if(widget->accessibleName()=="BBS character terminal")screen=widget->isVisible();
        check(screen && window.size()==size,"BBS terminal visible");
        if(!directory.isEmpty()&&size==QSize(1440,900)){
            check(window.grab().save(directory+"/bbs-ansi.png"),"capture ANSI terminal");
            for(auto *selector:window.findChildren<QComboBox *>())
                if(selector->accessibleName()=="Terminal palette")selector->setCurrentIndex(1);
            app.processEvents();
            check(window.grab().save(directory+"/bbs-amber.png"),"capture amber terminal");
            for (auto *selector : window.findChildren<QComboBox *>()) {
                if (selector->accessibleName()!="Board transport") continue;
                selector->setCurrentIndex(1);
                app.processEvents();
                check(window.grab().save(directory+"/bbs-ssh-directory.png"),"capture offline SSH directory");
                selector->setCurrentIndex(0);
            }
        }
    }
    window.resize(800,600);
    auto visibleControl = [&](const QString &text) {
        for (auto *button : window.findChildren<QPushButton *>())
            if (button->text() == text && button->isVisible())
                return window.rect().contains(button->mapTo(&window,button->rect().bottomRight()));
        return false;
    };
    check(overflow("Downloads"), "06K Downloads reachable");
    if (auto *sections = window.findChild<QTabBar *>("downloadsSections")) {
        for (int index = 0; index < sections->count(); ++index) {
            if (sections->tabText(index) == "Verification and Repair") {
                sections->setCurrentIndex(index);
                app.processEvents();
                check(visibleControl("Verify recovery set…") && visibleControl("Repair recovery set…"),
                      "06K recovery controls at 800×600");
            }
#ifdef TESTAMENT_TORRENT
            if (sections->tabText(index) == "Torrent") {
                sections->setCurrentIndex(index);
                app.processEvents();
                check(visibleControl("Start"), "06K torrent controls at 800×600");
            }
#endif
        }
        sections->setCurrentIndex(0);
    } else check(false, "06K Downloads sections present");
#ifdef TESTAMENT_XMPP
    check(overflow("Fellowship"), "06K Fellowship reachable");
    bool xmppVisible = false;
    for (auto *widget : window.findChildren<QTabWidget *>()) {
        for (int i = 0; i < widget->count(); ++i) {
            if (widget->tabText(i) != "XMPP") continue;
            widget->setCurrentIndex(i);
            app.processEvents();
            xmppVisible = visibleControl("Connect") && visibleControl("Send");
            widget->setCurrentIndex(0);
        }
    }
    check(xmppVisible, "06K XMPP account and message controls at 800×600");
#endif
    if (modern) {
        const auto folder = qEnvironmentVariable("TESTAMENT_SCREENSHOTS");
        auto *art = window.findChild<QLabel *>("buddyIcon");
        auto *tip = window.findChild<QLabel *>("buddyMessage");
        auto *dismiss = window.findChild<QPushButton *>("dismissStudyBuddyTip");
        if (!art || !tip || !dismiss) return 1;
        auto *panel = art->parentWidget();
        window.resize(1280, 720);
        const QList<QStringList> scenarios{
            {"Scriptures", "read", "Parallel Reading"}, {"Study", "write", "Journal"},
            {"Search", "think", "edition"}, {"Atlas", "explain", "certainty"}
        };
        for (const auto &caseData : scenarios) {
            const auto route = caseData[0];
            const auto pose = caseData[1];
            check(navigation(route) && panel->isVisible() && art->property("buddyPose") == pose &&
                  tip->text().contains(caseData[2], Qt::CaseInsensitive) && !art->pixmap().isNull(),
                  "Study Buddy shows accurate " + pose + " assistance in " + route);
            if (!folder.isEmpty())
                check(window.grab().save(folder + "/buddy-" + pose + ".png"), "capture Study Buddy " + pose);
        }
        window.activateWindow();
        dismiss->setFocus(Qt::TabFocusReason);
        app.processEvents();
        QKeyEvent press(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
        QKeyEvent release(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
        QApplication::sendEvent(dismiss, &press);
        QApplication::sendEvent(dismiss, &release);
        check(dismiss->hasFocus() && tip->text().isEmpty() && art->property("buddyPose") == "idle",
              "Space dismisses the tip without hiding the panel or moving focus");

        window.resize(800, 600);
        welcomeButton->click();
        check(navigation("Study Buddy"), "Home Menu greets Study Buddy in the courtyard");
        auto *scene = home->findChild<CourtyardScene *>();
        check(scene && scene->isVisible() && scene->accessibleDescription().contains("refresh"),
              "the courtyard speech bubble uses deterministic Welcome assistance");
        if (scene && !folder.isEmpty()) check(window.grab().save(folder + "/buddy-welcome.png"), "capture courtyard greeting");
        auto *title = window.findChild<QLabel *>("workspaceTitle");
        auto *compact = window.findChild<QWidget *>("compactStudyBuddy");
        check(navigation("Fellowship") && panel->isHidden() && navigation("Study Buddy") &&
              compact && compact->isVisible() && !compact->isWindow() &&
              compact->findChild<QLabel *>("embeddedBuddyTip")->text().contains("suggested channels") &&
              title && title->text() == "Fellowship" && window.size() == QSize(800, 600),
              "compact Fellowship expands embedded contextual assistance");
        if (compact) compact->findChild<QToolButton *>("embeddedBuddyToggle")->setChecked(false);
        window.activateWindow();
        app.processEvents();
    }
    check(overflow("Help"),"Help reachable from overflow");
    check(navigation("Settings"), "Settings workspace opens");
    QCheckBox *enableBuddy = nullptr;
    for (auto *option : window.findChildren<QCheckBox *>())
        if (option->text() == "Enable Study Buddy") enableBuddy = option;
    check(enableBuddy && enableBuddy->isChecked(), "Study Buddy enabled by default");
    if (modern) {
        auto *art = window.findChild<QLabel *>("buddyIcon");
        auto *buddyFrame = art ? art->parentWidget() : nullptr;
        if (!buddyFrame) return 1;
        for (auto *button : buddyFrame->findChildren<QPushButton *>())
            if (button->text() == "Hide Study Buddy") button->click();
        check(buddyFrame->isHidden() && !QSettings().value("buddy/visible").toBool(),
              "hiding Study Buddy stores the visibility preference");
        MainWindow hiddenBuddy;
        hiddenBuddy.resize(1280, 720);
        hiddenBuddy.show();
        auto *hiddenArt = hiddenBuddy.findChild<QLabel *>("buddyIcon");
        auto *hiddenScripture = toolbarButton(hiddenBuddy, "Scriptures");
        if (hiddenScripture) hiddenScripture->click();
        app.processEvents();
        check(hiddenArt && hiddenArt->parentWidget()->isHidden(), "hidden visibility persists in a new window");
        hiddenBuddy.close();
        check(navigation("Study Buddy") && QSettings().value("buddy/visible").toBool(),
              "Menu restores Study Buddy visibility");
    }
    if (enableBuddy) enableBuddy->setChecked(false);
    check(!QSettings().value("buddy/enabled", true).toBool(), "Study Buddy disable persists");
    for (auto *action : overflowMenu->actions())
        if (action->text() == "Study Buddy") check(!action->isEnabled(), "disabling Study Buddy also disables its Menu entry");
    window.close();
    MainWindow reopened;
    bool restored = false;
    for (auto *browser : reopened.findChildren<QTextBrowser *>())
        if (browser->accessibleName() == "Scripture reader") restored = browser->toPlainText().contains("God so loved");
    check(restored, "last reading location restored");
    reopened.show();
    app.processEvents();
    auto *restoredMode = reopened.findChild<QPushButton *>("parallelReadingToggle");
    check(restoredMode && restoredMode->isChecked(), "parallel mode restored on reopen");
    window.show();
    app.processEvents();
    check(navigation("Scriptures"), "Scriptures open for original-language comparisons");
    check(primary->findData("sblgnt") >= 0 && secondary->findData("sblgnt") >= 0 &&
          primary->findData("oshb") >= 0 && secondary->findData("oshb") >= 0,
          "Greek and Hebrew are offered in both Scripture selectors");
    if (secondary->findData("sblgnt") >= 0) {
        secondary->setCurrentIndex(secondary->findData("sblgnt"));
        check(comparison->toPlainText().contains(QString::fromUtf8("οὕτως"), Qt::CaseInsensitive),
              "Greek reads beside English in John 3");
        if (modern) {
            const auto editorial = comparison->document()->find(QString(QChar(0x2e00)));
            const auto font = editorial.charFormat().font();
            const auto raw = QRawFont::fromFont(font);
            check(!editorial.isNull() && raw.isValid() && raw.familyName() == "Testament Editorial Marks" &&
                  raw.supportsCharacter(0x2e00U) && raw.supportsCharacter(0x2e02U) && raw.supportsCharacter(0x2e03U),
                  "Modern Greek uses the bundled font for the three editorial marks");
            check(comparison->document()->defaultFont().family() != raw.familyName(),
                  "editorial glyph fallback leaves the Scripture body font independent");
        }
        if (!directory.isEmpty()) check(window.grab().save(directory + "/greek-parallel.png"), "capture Greek comparison");
    }
    QTextBrowser arabicScript;
    renderScripture(arabicScript, {QFont("serif", 12)}, "OSHB",
                    {{"1", QString::fromUtf8("בְּ/רֵאשִׁ֖ית")}}, {}, true);
    const auto hebrewBlock = arabicScript.document()->lastBlock();
    check(hebrewBlock.blockFormat().layoutDirection() == Qt::RightToLeft &&
          hebrewBlock.text().contains(QString::fromUtf8("בְּ/רֵאשִׁ֖ית")), "OSHB parallel renderer keeps RTL and source combining order");
    check(navigation("Atlas"), "Atlas is available for the journey browser");
    QComboBox *journeyPicker = nullptr;
    for (auto *box : window.findChildren<QComboBox *>())
        if (box->accessibleName() == "Atlas journey") journeyPicker = box;
    if (journeyPicker) journeyPicker->setCurrentIndex(1);
    app.processEvents();
    bool journeyList = false;
    for (auto *items : window.findChildren<QListWidget *>())
        if (items->isVisible() && items->accessibleName() == "Atlas places")
            journeyList = items->count() == 11 && items->item(0)->text() == "1. Sidon";
    check(journeyList, "Atlas displays the selected journey in narrative order");
    if (journeyList && !directory.isEmpty()) check(window.grab().save(directory + "/atlas-journey.png"), "capture Atlas journey");
    QGraphicsView *atlasMap=nullptr;
    for (auto *candidate : window.findChildren<QGraphicsView *>())
        if (candidate->accessibleName()=="Offline geography map") atlasMap=candidate;
    auto *land=window.findChild<QAction *>("basemap");
    if (land) land->setChecked(false);
    bool atlasLand=false, hiddenLand=false;
    if (atlasMap) for (auto *layer : atlasMap->scene()->items()) if (layer->data(1)=="basemap") {
        atlasLand=dynamic_cast<QGraphicsPathItem *>(layer)!=nullptr;
        hiddenLand=!layer->isVisible();
    }
    check(land && atlasLand && hiddenLand,"offline land geometry and independent layer toggle");
    if (land) land->setChecked(true);
    QFile invalidGeometry(temporary.filePath("invalid-geometry.json"));
    if (invalidGeometry.open(QIODevice::WriteOnly)) {
        invalidGeometry.write(R"({"type":"FeatureCollection","features":[{"geometry":{"type":"LineString","coordinates":[[181,5],[10,15]]}}]})");
        invalidGeometry.close();
    }
    check(readAtlasGeometry(invalidGeometry.fileName(),false).isEmpty(),"out-of-range basemap coordinate rejected");
    const auto web = app.arguments().value(1);
    if (!web.isEmpty()) {
        qputenv("TESTAMENT_SCRIPTURE_DB", web.toUtf8());
        MainWindow fallback;
        fallback.show();
        if (modern) {
            for (auto *button : fallback.findChildren<QToolButton *>("navButton"))
                if (button->text() == "Scriptures") button->click();
        }
        app.processEvents();
        bool invitation = false, blank = false;
        for (auto *label : fallback.findChildren<QLabel *>())
            if (label->isVisible() && label->text().contains("Install a qualified second translation")) invitation = true;
        for (auto *panel : fallback.findChildren<QTextBrowser *>())
            if (panel->accessibleName() == "Right Scripture column") blank = panel->toPlainText().isEmpty();
        check(invitation && blank, "WEB-only parallel fallback has one column and guidance");
    }
    if (modern)
        for (const auto &landing : {"Scriptures", "Connections", "Media", "Fellowship"}) navigation(landing);
    for (const auto size : {QSize(800, 600), QSize(1024, 768), QSize(1280, 720), QSize(1920, 1080)}) {
        window.resize(size);
        for (auto *button : mainButtons) {
            if (button->text() == "Browser") continue; // The isolated Browser fixture qualifies its own layouts.
            QElapsedTimer activation;
            activation.start();
            button->setFocus(Qt::TabFocusReason);
            button->click();
            app.processEvents();
            check(button->isChecked() && window.size() == size,
                QString("%1 activates at %2×%3 in %4 ms")
                    .arg(button->text()).arg(size.width()).arg(size.height()).arg(activation.elapsed()));
            const auto directory = qEnvironmentVariable("TESTAMENT_SCREENSHOTS");
            if (!directory.isEmpty() && size == QSize(800, 600))
                check(window.grab().save(directory + "/" + button->text().toLower() + "-800x600.png"),
                      "capture " + button->text());
        }
    }
    if (modern) {
        check(navigation("Settings"), "appearance setting accessible through workspace menu");
        check(!window.findChild<QCheckBox *>("modernThemeToggle"), "legacy appearance selector is absent");
        {
            const auto readerFont = reader->document()->defaultFont();
            window.activateWindow();
            mainButtons.first()->setFocus(Qt::TabFocusReason);
            app.processEvents();
            check(mainButtons.first()->hasFocus(), "primary navigation accepts keyboard focus");
            auto *surface = window.findChild<QMenu *>("scriptureAppearanceMenu");
            auto *reading = window.findChild<QPushButton *>("scriptureReadingButton");
            check(surface && reading && reading->menu()->actions().contains(surface->menuAction()) &&
                  surface->actions().size() == 4 && surface->actions().first()->isChecked(),
                  "Reading offers all four appearances with Ivory selected by default");
            if (surface) {
                QSettings preferences;
                preferences.setValue("reader/darkSurface", false);
                check(modernScriptureSurface(preferences) == ScriptureSurface::Parchment, "legacy explicit false maps to Parchment");
                preferences.setValue("reader/darkSurface", true);
                check(modernScriptureSurface(preferences) == ScriptureSurface::Charcoal, "legacy explicit true maps to Charcoal");
                {
                    MainWindow legacy;
                    const auto *legacyReader = legacy.findChild<QTextBrowser *>("scripturePaper");
                    check(legacyReader && legacyReader->property("scriptureSurface").toInt() == int(ScriptureSurface::Charcoal),
                          "legacy profile opens with the saved dark appearance");
                }
                preferences.remove("reader/darkSurface");
                navigation("Scriptures");
                if (parallel->isChecked()) parallel->click();
                window.resize(1280, 720);
                app.processEvents();
                const auto originalText = reader->toPlainText();
                const auto screens = qEnvironmentVariable("TESTAMENT_SCREENSHOTS");
                const QStringList bases{"#f4f0e5", "#f1e1b8", "#1c1f24", "#30271e"};
                const QStringList accents{"#8c3025", "#79251a", "#f4c542", "#d9a54b"};
                const QStringList links{"#235478", "#0000ff", "#a0d3ff", "#f1c883"};
                QTextBrowser linkSample;
                styleScriptureBrowser(linkSample);
                linkSample.setHtml("<a href='read:0'>Follow</a>");
                for (int index = 0; index < surface->actions().size(); ++index) {
                    auto *choice = surface->actions().at(index);
                    choice->trigger();
                    if (index == 0) {
                        preferences.setValue("reader/darkSurface", true);
                        check(modernScriptureSurface(preferences) == ScriptureSurface::Ivory,
                              "explicit new choice takes precedence over the legacy key");
                        preferences.remove("reader/darkSurface");
                    }
                    app.processEvents();
                    const auto key = choice->text().toLower();
                    check(preferences.value("reader/surface").toString() == key && choice->isChecked() &&
                          reader->viewport()->grab().toImage().pixelColor(2, 2) == QColor(bases.at(index)) &&
                          reader->document()->defaultFont() == readerFont && reader->toPlainText() == originalText,
                          choice->text() + " applies and saves with Scripture text and font intact");
                    const auto *document = reader->document();
                    QTextCursor verseCursor(reader->document());
                    int numberedVerses = 0;
                    bool fullVerseAccents = true;
                    for (auto block = document->begin(); block.isValid(); block = block.next()) {
                        for (auto it = block.begin(); !it.atEnd(); ++it) {
                            const auto fragment = it.fragment();
                            if (fragment.charFormat().anchorNames().isEmpty()) continue;
                            int digits = 0;
                            for (int position = fragment.position(); document->characterAt(position).isDigit(); ++position) {
                                verseCursor.setPosition(position + 1);
                                fullVerseAccents &= verseCursor.charFormat().foreground().color() == QColor(accents.at(index));
                                ++digits;
                            }
                            if (digits > 1) ++numberedVerses;
                        }
                    }
                    check(numberedVerses > 0 && fullVerseAccents, choice->text() + " colors every digit of each verse number");
                    setScriptureSurface(linkSample, static_cast<ScriptureSurface>(choice->data().toInt()));
                    const auto verifyLink = [&] {
                        const auto format = linkSample.document()->begin().begin().fragment().charFormat();
                        return format.anchorHref() == "read:0" && format.foreground().color() == QColor(links.at(index));
                    };
                    check(verifyLink(), choice->text() + " recolors existing links without changing destinations");
                    linkSample.setHtml("<a href='read:0'>Follow</a>");
                    check(verifyLink(), choice->text() + " colors newly rendered links");
                    if (!screens.isEmpty())
                        check(window.grab().save(screens + "/scripture-" + key + ".png"), "capture " + choice->text());
                }
                parallel->click();
                app.processEvents();
                reader->verticalScrollBar()->setValue(reader->verticalScrollBar()->maximum() / 3);
                comparison->verticalScrollBar()->setValue(comparison->verticalScrollBar()->maximum() / 2);
                const auto primaryPosition = reader->verticalScrollBar()->value();
                const auto secondaryPosition = comparison->verticalScrollBar()->value();
                surface->actions().at(2)->trigger();
                app.processEvents();
                if (reader->verticalScrollBar()->value() != primaryPosition ||
                    comparison->verticalScrollBar()->value() != secondaryPosition)
                    std::cerr << "surface positions primary " << primaryPosition << "->" << reader->verticalScrollBar()->value()
                              << " (max " << reader->verticalScrollBar()->maximum() << ") comparison " << secondaryPosition
                              << "->" << comparison->verticalScrollBar()->value() << " (max "
                              << comparison->verticalScrollBar()->maximum() << ")" << std::endl;
                check(primaryPosition > 0 && secondaryPosition > 0 &&
                      reader->verticalScrollBar()->value() == primaryPosition &&
                      comparison->verticalScrollBar()->value() == secondaryPosition &&
                      comparison->palette().color(QPalette::Base) == QColor("#1c1f24"),
                      "surface change preserves nonzero independent positions in the parallel reader");
                if (!screens.isEmpty())
                    check(window.grab().save(screens + "/scripture-parallel.png"), "capture parallel reader");
                linkScroll->setChecked(true);
                surface->actions().at(3)->trigger();
                leftScroll->setValue(leftScroll->maximum() / 2);
                check(qAbs(rightScroll->value() - rightScroll->maximum() / 2) <= 2,
                      "appearance changes leave linked scrolling active");
                linkScroll->setChecked(false);
                surface->actions().at(2)->trigger();
                check(surface->actions().at(2)->isChecked() &&
                      reader->property("scriptureSurface").toInt() == int(ScriptureSurface::Charcoal) &&
                      comparison->property("scriptureSurface").toInt() == int(ScriptureSurface::Charcoal),
                      "Charcoal applies to both Scripture columns");
                check(navigation("Settings"), "resume preference is reachable");
                auto *resume = window.findChild<QCheckBox *>("theme/resumeWorkspace");
                check(resume && resume->isVisible(), "resume preference uses a native checkbox");
                if (resume) resume->click();
                check(navigation("Atlas"), "Atlas is selected for startup resume");
                welcomeButton->click();
                check(QSettings().value("theme/lastWorkspace").toString() == "Atlas",
                      "Home leaves the last workspace preference intact");
                auto *menuButton = toolbarButton(window, "Menu");
                window.activateWindow();
                menuButton->setFocus(Qt::TabFocusReason);
                app.processEvents();
                bool keyboardPopup = false;
                QTimer::singleShot(0, overflowMenu, [&] {
                    keyboardPopup = overflowMenu->isVisible();
                    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
                    QApplication::sendEvent(overflowMenu, &escape);
                    overflowMenu->hide();
                });
                QKeyEvent openMenu(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
                QApplication::sendEvent(menuButton, &openMenu);
                QKeyEvent releaseMenu(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
                QApplication::sendEvent(menuButton, &releaseMenu);
                app.processEvents();
                check(keyboardPopup, "Space opens the Menu and Escape dismisses it");
                window.close();
                const auto previousExcerpt = QSettings().value("theme/lastJesusExcerpt");
                MainWindow reopened;
                check(QSettings().value("theme/lastJesusExcerpt") == previousExcerpt,
                      "a resumed Modern startup retains the explicitly selected excerpt");
                reopened.show();
                app.processEvents();
                const auto *reopenedReader = reopened.findChild<QTextBrowser *>("scripturePaper");
                check(reopened.property("modernAppearance").toBool() && reopenedReader &&
                      reopenedReader->property("scriptureSurface").toInt() == int(ScriptureSurface::Charcoal),
                      "fresh window restores saved Modern Charcoal reading");
                const auto *sections = reopened.findChild<QTabBar *>("workspaceRouteTabs");
                check(sections && sections->isVisible() && sections->tabData(sections->currentIndex()) == "Atlas",
                      "startup resume reopens last workspace and subcategory");
                reopened.activateWindow();
                auto *reopenedWelcome = toolbarButton(reopened, "Welcome");
                reopenedWelcome->setFocus(Qt::TabFocusReason);
                app.processEvents();
                QKeyEvent quit(QEvent::KeyPress, Qt::Key_Q, Qt::ControlModifier, "q");
                QApplication::sendEvent(reopenedWelcome, &quit);
                app.processEvents();
                check(!reopened.isVisible(), "Ctrl+Q closes Modern through the normal window close path");
            }

        }
    }
    return failures ? 1 : 0;
}
