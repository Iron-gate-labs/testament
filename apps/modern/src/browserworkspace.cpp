#include "browserworkspace.h"
#include "browserdownloads.h"
#include "transferqueue.h"
#include <QCompleter>
#include <QStandardItemModel>
#include <QAbstractItemView>
#include <QWebEngineLoadingInfo>
#include <QHostAddress>
#include <QDebug>
#include <QCryptographicHash>
#include <QSaveFile>
#include <QHostAddress>
#include <QDebug>
#include <QAction>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSet>
#include <QShortcut>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QUuid>
#include <QVBoxLayout>
#include <QWebEngineCertificateError>
#include <QWebEngineContextMenuRequest>
#include <QWebEngineCookieStore>
#include <QWebEngineDownloadRequest>
#include <QWebEngineFullScreenRequest>
#include <QWebEnginePage>
#include <QWebEngineHistory>
#include <QWebEngineUrlRequestInfo>
#include <QWebEnginePermission>
#include <QWebEngineProfile>
#include <QWebEngineSettings>
#include <QWebEngineUrlRequestInterceptor>
#include <QWebEngineView>
#include <QClipboard>
#include <QApplication>
#include <QContextMenuEvent>

namespace {
constexpr qint64 downloadLimit = 128LL * 1024 * 1024;
bool webUrl(const QUrl &url) {
    return url.isValid() && (url.scheme() == "http" || url.scheme() == "https") &&
        !url.host().isEmpty() && url.userInfo().isEmpty() && url.toEncoded().size() <= 8192;
}
class AddressCompleter final : public QCompleter {
public:
    using QCompleter::QCompleter;
    QString pathFromIndex(const QModelIndex &index) const override {
        return index.data(Qt::UserRole).toString();
    }
};
QString searchProvider() {
    return QSettings().value("browser/search", "https://www.google.com/search?q=%1").toString();
}
QString profileRoot() {
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/testament-browser";
}
bool privateDirectory(const QString &path) {
    const QFileInfo info(path);
    if (!QDir().mkpath(path) || info.canonicalFilePath() != QDir::cleanPath(info.absoluteFilePath())) return false;
    return QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
}
class RequestPolicy final : public QWebEngineUrlRequestInterceptor {
public:
    using QWebEngineUrlRequestInterceptor::QWebEngineUrlRequestInterceptor;
    void interceptRequest(QWebEngineUrlRequestInfo &info) override {
        const auto url = info.requestUrl();
        const auto scheme = url.scheme();
        const bool network = webUrl(url) || scheme == "ws" || scheme == "wss";
        if (!network) {
            if (scheme != "data" && scheme != "blob" && scheme != "about") info.block(true);
            return;
        }
        if (!qEnvironmentVariableIsSet("TESTAMENT_NAVIGATION_GRANTS")) return;
        using Request = QWebEngineUrlRequestInfo;
        const auto type = info.resourceType();
        switch (type) {
        case Request::ResourceTypePrefetch:
        case Request::ResourceTypePing:
        case Request::ResourceTypeServiceWorker:
        case Request::ResourceTypeCspReport:
        case Request::ResourceTypeNavigationPreloadMainFrame:
        case Request::ResourceTypeNavigationPreloadSubFrame:
            info.block(true);
            return;
        default: break;
        }
        if (url.host().isEmpty() || !url.userInfo().isEmpty() ||
            (type != Request::ResourceTypeMainFrame && !webUrl(info.firstPartyUrl()) &&
             !webUrl(info.initiator()))) {
            if (qEnvironmentVariableIsSet("TESTAMENT_BROWSER_DIAGNOSTICS"))
                qInfo().noquote()<<"POLICY request context rejected"<<url.host()<<type;
            info.block(true);
            return;
        }
        const int port = url.port((scheme == "https" || scheme == "wss") ? 443 : 80);
        if (port != 80 && port != 443) {
            info.block(true);
            return;
        }
        auto host = url.host().toLower();
        QHostAddress address;
        if (address.setAddress(host)) host = address.toString().toLower();
        else host = QString::fromLatin1(QUrl::toAce(host));
        if (host.endsWith('.')) host.chop(1);
        const auto authority = host.toLatin1() + ':' + QByteArray::number(port);
        const auto key = QCryptographicHash::hash(authority,QCryptographicHash::Sha256).toHex();
        QSaveFile grant(qEnvironmentVariable("TESTAMENT_NAVIGATION_GRANTS") + '/' + QString::fromLatin1(key));
        if (!grant.open(QIODevice::WriteOnly) || grant.write(authority) != authority.size() || !grant.commit())
            info.block(true);
    }
};
class Page final : public QWebEnginePage {
public:
    Page(QWebEngineProfile *profile, QWidget *owner) : QWebEnginePage(profile, owner), widget(owner) {}
protected:
    void javaScriptConsoleMessage(JavaScriptConsoleMessageLevel level,const QString &message,
                                  int line,const QString &source) override {
        if (qEnvironmentVariableIsSet("TESTAMENT_BROWSER_DIAGNOSTICS")) {
            qInfo().noquote()<<"JS"<<int(level)<<QUrl(source).host()<<line<<message.left(180);
        } else QWebEnginePage::javaScriptConsoleMessage(level,message,line,source);
    }
    bool acceptNavigationRequest(const QUrl &url, NavigationType, bool) override {
        return webUrl(url) || url.scheme() == "data" || url == QUrl("about:blank") || url.scheme() == "blob";
    }
    QStringList chooseFiles(FileSelectionMode mode, const QStringList &, const QStringList &) override {
        if (mode != FileSelectOpen && mode != FileSelectOpenMultiple) return {};
        const auto paths = QFileDialog::getOpenFileNames(widget, "Explicitly choose files to upload");
        if (paths.size() > (mode == FileSelectOpen ? 1 : 4)) return {};
        qint64 total = 0;
        for (const auto &path : paths) {
            const QFileInfo file(path);
            if (!file.isFile() || file.isSymLink() || file.canonicalFilePath() != file.absoluteFilePath()) return {};
            total += file.size();
            if (total > 16 * 1024 * 1024) return {};
        }
        return paths;
    }
private:
    QWidget *widget;
};
class View final : public QWebEngineView {
public:
    using QWebEngineView::QWebEngineView;
    std::function<void(const QUrl &)> openTab;
    std::function<void(const QUrl &)> queueRecoverableLink;
protected:
    void contextMenuEvent(QContextMenuEvent *event) override {
        QMenu menu(this);
        auto *request = lastContextMenuRequest();
        if (request && webUrl(request->linkUrl())) {
            const auto url = request->linkUrl();
            menu.addAction("Copy link", [url] { QApplication::clipboard()->setText(url.toString()); });
            menu.addAction("Open link in new tab", [this, url] { if (openTab) openTab(url); });
            if (queueRecoverableLink && url.scheme() == "https" && TransferQueue::mayRememberUrl(url))
                menu.addAction("Queue as recoverable download…", [this,url] { queueRecoverableLink(url); });
        }
        menu.addAction(page()->action(QWebEnginePage::Copy));
        menu.addAction(page()->action(QWebEnginePage::Back));
        menu.addAction(page()->action(QWebEnginePage::Forward));
        menu.addAction(page()->action(QWebEnginePage::Reload));
        menu.exec(event->globalPos());
    }
};
class Browser final : public QWidget {
public:
    Browser(BrowserDownloads *downloads, const QString &directory, std::function<void()> close, QWidget *parent)
        : QWidget(parent), downloads(downloads), closeBrowser(std::move(close)) {
        setObjectName("testamentBrowser");
        readDirectory(directory);
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        auto *bar = new QHBoxLayout;
        bar->setSpacing(4);
        auto button = [&](const QString &text, const QString &name, const std::function<void()> &action) {
            auto *control = new QToolButton;
            control->setText(text);
            control->setAccessibleName(name);
            control->setToolTip(name);
            control->setStyleSheet("QToolButton { min-width: 20px; padding: 4px; }");
            connect(control, &QToolButton::clicked, this, action);
            bar->addWidget(control);
        };
        button("←", "Browser back", [this] { if (auto *v = current()) v->back(); });
        button("→", "Browser forward", [this] { if (auto *v = current()) v->forward(); });
        button("↻", "Browser reload", [this] { if (auto *v = current()) v->reload(); });
        button("×", "Browser stop", [this] { if (auto *v = current()) v->stop(); });
        button("Home", "Browser home", [this] { if (auto *v = current()) home(v); });
        address = new QLineEdit;
        address->setAccessibleName("Browser address");
        address->setObjectName("browserAddress");
        address->setMaxLength(8192);
        address->setMinimumWidth(140);
        address->setPlaceholderText("Address or search");
        suggestions = new QStandardItemModel(this);
        completer = new AddressCompleter(suggestions,this);
        completer->setCaseSensitivity(Qt::CaseInsensitive);
        completer->setFilterMode(Qt::MatchContains);
        completer->setCompletionMode(QCompleter::PopupCompletion);
        completer->setMaxVisibleItems(8);
        connect(completer,qOverload<const QModelIndex &>(&QCompleter::activated),this,
                [this](const QModelIndex &index) {
            if (!isPrivate()) navigate(index.data(Qt::UserRole).toString());
        });
        connect(address,&QLineEdit::textEdited,this,[this](const QString &) { refreshSuggestions(); });
        bar->addWidget(address, 1);
        button("+", "New browser tab", [this] { addTab(false); });
        auto *options = new QToolButton;
        options->setText("Browser");
        options->setPopupMode(QToolButton::InstantPopup);
        auto *menu = new QMenu(options);
        options->setMenu(menu);
        bar->addWidget(options);
        layout->addLayout(bar);
        progress = new QProgressBar;
        progress->setTextVisible(false);
        progress->setMaximumHeight(5);
        progress->hide();
        layout->addWidget(progress);
        tabs = new QTabWidget;
        tabs->setTabsClosable(true);
        tabs->setMovable(true);
        tabs->setElideMode(Qt::ElideRight);
        layout->addWidget(tabs, 1);
        status = new QLabel;
        status->setTextFormat(Qt::PlainText);
        status->setWordWrap(true);
        layout->addWidget(status);
        connect(address, &QLineEdit::returnPressed, this, [this] { navigate(address->text()); });
        connect(tabs, &QTabWidget::currentChanged, this, [this] { updateAddress(); });
        connect(tabs, &QTabWidget::tabCloseRequested, this, [this](int index) { closeTab(index); });
        menu->addAction("New private tab", [this] { addTab(true); });
        auto *find = menu->addAction("Find on page…", [this] {
            if (auto *v = current()) v->findText(QInputDialog::getText(this, "Find on page", "Text").left(256));
        });
        auto scoped = [this](const QKeySequence &key, auto action) {
            auto *binding = new QShortcut(key, this);
            binding->setContext(Qt::WidgetWithChildrenShortcut);
            connect(binding, &QShortcut::activated, this, action);
        };
        scoped(QKeySequence::Find, [find] { find->trigger(); });
        scoped(QKeySequence("Ctrl+T"), [this] { addTab(false); });
        scoped(QKeySequence("Ctrl+W"), [this] { closeTab(tabs->currentIndex()); });
        menu->addAction("Zoom in", [this] { if (auto *v = current()) v->setZoomFactor(qMin(2.0, v->zoomFactor() + .1)); });
        menu->addAction("Zoom out", [this] { if (auto *v = current()) v->setZoomFactor(qMax(.5, v->zoomFactor() - .1)); });
        menu->addAction("Reset zoom", [this] { if (auto *v = current()) v->setZoomFactor(1); });
        menu->addAction("Toggle window fullscreen", [this] {
            if (window()->isFullScreen()) window()->showNormal(); else window()->showFullScreen();
        });
        menu->addAction("Bookmark page…", [this] { bookmark(); });
        menu->addAction("Bookmarks…", [this] { chooseSaved("bookmarks"); });
        menu->addAction("Import bookmarks…", [this] { transferBookmarks(true); });
        menu->addAction("Export bookmarks…", [this] { transferBookmarks(false); });
        menu->addAction("History…", [this] { chooseSaved("history"); });
        menu->addAction("Start page links…", [this] { chooseSaved("startLinks"); });
        auto *blankStart = menu->addAction("Blank start page");
        blankStart->setCheckable(true);
        blankStart->setChecked(QSettings().value("browser/blankStart", false).toBool());
        connect(blankStart, &QAction::toggled, this, [this](bool enabled) {
            QSettings().setValue("browser/blankStart", enabled);
            if (auto *view = current(); view && !webUrl(view->url())) home(view);
        });
        menu->addAction("Clear history…", [this] {
            if (isPrivate()) { status->setText("Normal history is managed outside private tabs."); return; }
            if (QMessageBox::question(this, "Clear browser history", "Delete local browser history?") != QMessageBox::Yes) return;
            QSettings().remove("browser/history");
            if (normal) normal->clearAllVisitedLinks();
            for (int index = 0; index < tabs->count(); ++index)
                static_cast<View *>(tabs->widget(index))->history()->clear();
        });
        menu->addAction("Clear cookies and cache…", [this] {
            if (normal && QMessageBox::question(this, "Browser privacy", "Clear normal-profile cookies and HTTP cache?") == QMessageBox::Yes) {
                normal->cookieStore()->deleteAllCookies();
                normal->clearHttpCache();
            }
        });
        menu->addAction("Reset normal site data…", [this] { resetNormalSiteData(); });
        menu->addAction("Site permissions…", [this] { managePermissions(); });
        menu->addAction("Search provider…", [this] {
            bool ok = false;
            const auto value = QInputDialog::getText(this, "Search provider", "HTTPS template containing %1, or blank",
                QLineEdit::Normal, searchProvider(), &ok).trimmed();
            auto test = value;
            test.replace("%1", "test");
            if (!ok) return;
            if (value.isEmpty() || (value.contains("%1") && webUrl(QUrl(test)) && QUrl(test).scheme() == "https")) {
                QSettings().setValue("browser/search", value);
                status->setText(value.isEmpty() ? "Address-bar search disabled." : "Search provider saved.");
            } else status->setText("Search provider must be an HTTPS URL containing %1.");
        });
        menu->addAction("Choose download staging…", [this] {
            const auto dir = QFileDialog::getExistingDirectory(this, "Select browser download staging parent");
            if (!dir.isEmpty() && QFileInfo(dir).canonicalFilePath() == dir) QSettings().setValue("browser/downloadParent", dir);
        });
        menu->addAction("Close browser", [this] {
            if (closeBrowser) QTimer::singleShot(0, parentWidget(), closeBrowser);
        });
        addTab(false);
    }
    ~Browser() override {
        for (const auto &entry : active) {
            const auto &request = entry.request;
            if (!request || request->isFinished()) continue;
            if (downloads) {
                request->disconnect(downloads);
                downloads->update(entry.row, request->isPaused() ? "Paused" : "Interrupted",
                                  request->receivedBytes(), request->totalBytes(), true, false);
            }
            request->cancel();
        }
        delete tabs;
        delete privateProfile;
        delete normal;
    }
private:
    QPointer<BrowserDownloads> downloads;
    struct ActiveDownload {
        QPointer<QWebEngineDownloadRequest> request;
        QListWidgetItem *row;
    };
    QList<ActiveDownload> active;
    std::function<void()> closeBrowser;
    QLineEdit *address = nullptr;
    QStandardItemModel *suggestions = nullptr;
    AddressCompleter *completer = nullptr;
    QTabWidget *tabs = nullptr;
    QProgressBar *progress = nullptr;
    QLabel *status = nullptr;
    QWebEngineProfile *normal = nullptr;
    QWebEngineProfile *privateProfile = nullptr;
    QVariantList defaults;
    View *current() const { return static_cast<View *>(tabs->currentWidget()); }
    bool isPrivate() const { return current() && current()->page()->profile()->isOffTheRecord(); }
    void refreshSuggestions() {
        if (isPrivate() || !current()) return;
        suggestions->clear();
        QSet<QString> existing;
        for (const auto &kind : {QString("bookmarks"),QString("history")}) {
            for (const auto &entry : entries(kind).mid(0,128)) {
                const auto row=entry.toMap();
                const QUrl url(row.value("url").toString(),QUrl::StrictMode);
                if (!webUrl(url) || existing.contains(url.toString())) continue;
                existing.insert(url.toString());
                auto *item=new QStandardItem(row.value("title").toString()+" · "+url.toDisplayString());
                item->setData(url.toString(),Qt::UserRole);
                suggestions->appendRow(item);
            }
        }
    }
    void managePermissions() {
        auto *view = current();
        const QUrl url = view ? view->url() : QUrl{};
        const auto origin = url.adjusted(QUrl::RemovePath | QUrl::RemoveQuery | QUrl::RemoveFragment);
        const auto saved = webUrl(origin)
            ? view->page()->profile()->listPermissionsForOrigin(origin) : QList<QWebEnginePermission>{};
        QString notifications = "Ask";
        for (const auto &permission : saved) {
            if (permission.permissionType() != QWebEnginePermission::PermissionType::Notifications) continue;
            if (permission.state() == QWebEnginePermission::State::Granted) notifications = "Allowed";
            if (permission.state() == QWebEnginePermission::State::Denied) notifications = "Blocked";
        }
        QMessageBox box(QMessageBox::Information, "Site permissions",
            "%1\nNotifications: %2\n\nCamera, microphone, location, clipboard and site fullscreen are denied. "
            "File selection requires your approval. Scripted popups and external protocols are blocked.",
            QMessageBox::Ok, this);
        box.setTextFormat(Qt::PlainText);
        box.setText(box.text().arg(webUrl(origin) ? origin.toDisplayString() : QStringLiteral("Offline page"), notifications));
        auto *revoke = saved.isEmpty() ? nullptr : box.addButton("Reset site decisions", QMessageBox::ResetRole);
        box.exec();
        if (revoke && box.clickedButton() == revoke) {
            for (const auto &permission : saved) permission.reset();
            status->setText("Site permission decisions reset.");
        }
    }
    void resetNormalSiteData() {
        if (!normal) return;
        for (const auto &entry : active) {
            if (entry.request && !entry.request->isFinished()) {
                QMessageBox::information(this, "Browser privacy", "Finish or cancel browser downloads before resetting site data.");
                return;
            }
        }
        if (QMessageBox::question(this, "Reset normal site data",
                "Close normal tabs and delete their cookies, cache and local site storage? Private tabs and Testament records are kept.")
                != QMessageBox::Yes) return;
        const QString root = profileRoot();
        if (QFileInfo(root).canonicalFilePath() != root) {
            status->setText("Cannot verify the browser profile location.");
            return;
        }
        const QStringList paths{root + "/sites", root + "/cache"};
        for (const auto &path : paths) {
            const QFileInfo info(path);
            if (info.isSymLink() || (info.exists() && (!info.isDir() || info.canonicalFilePath() != path))) {
                status->setText("Cannot verify the browser storage location.");
                return;
            }
        }
        for (int index = tabs->count() - 1; index >= 0; --index) {
            auto *view = static_cast<View *>(tabs->widget(index));
            if (view->page()->profile() != normal) continue;
            tabs->removeTab(index);
            delete view;
        }
        delete normal;
        normal = nullptr;
        bool removed = true;
        for (const auto &path : paths) {
            QDir storage(path);
            if (storage.exists() && !storage.removeRecursively()) removed = false;
        }
        if (tabs->count() == 0) addTab(false);
        status->setText(removed ? "Normal browser site data reset." : "Some browser site data could not be removed.");
    }
    void readDirectory(const QString &path) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly) || file.size() > 512 * 1024) return;
        const auto entries = QJsonDocument::fromJson(file.readAll()).object().value("entries").toArray();
        for (const auto &entry : entries) {
            const auto object = entry.toObject();
            const auto protocol = object.value("protocol").toString();
            const auto classification = object.value("status").toString();
            if ((protocol != "Atom" && protocol != "RSS") || classification != "Officially documented") continue;
            const auto path = object.value("target").toString();
            if (!path.startsWith('/')) continue;
            const QUrl url("https://" + object.value("host").toString() + path);
            if (!webUrl(url)) continue;
            defaults << QVariantMap{{"title",object.value("name").toString()},
                {"url",url.toString()}, {"status", classification}, {"source",object.value("source").toString()}};
        }
    }
    QWebEngineProfile *profile(bool incognito) {
        auto *&p = incognito ? privateProfile : normal;
        if (p) return p;
        if (!incognito && !privateDirectory(profileRoot())) return nullptr;
        p = incognito ? new QWebEngineProfile(this) : new QWebEngineProfile("TestamentBrowser", this);
        if (!incognito) {
            p->setPersistentStoragePath(profileRoot() + "/sites");
            p->setCachePath(profileRoot() + "/cache");
        } else p->setHttpCacheType(QWebEngineProfile::MemoryHttpCache);
        p->setPersistentPermissionsPolicy(incognito ? QWebEngineProfile::PersistentPermissionsPolicy::StoreInMemory :
            QWebEngineProfile::PersistentPermissionsPolicy::StoreOnDisk);
        p->setUrlRequestInterceptor(new RequestPolicy(p));
        auto *settings = p->settings();
        for (const auto attr : {QWebEngineSettings::LocalContentCanAccessRemoteUrls,
             QWebEngineSettings::LocalContentCanAccessFileUrls, QWebEngineSettings::JavascriptCanOpenWindows,
             QWebEngineSettings::JavascriptCanAccessClipboard, QWebEngineSettings::JavascriptCanPaste,
             QWebEngineSettings::DnsPrefetchEnabled, QWebEngineSettings::ScreenCaptureEnabled,
             QWebEngineSettings::HyperlinkAuditingEnabled})
            settings->setAttribute(attr, false);
        settings->setAttribute(QWebEngineSettings::PlaybackRequiresUserGesture, true);
        settings->setAttribute(QWebEngineSettings::FullScreenSupportEnabled, true);
        settings->setUnknownUrlSchemePolicy(QWebEngineSettings::DisallowUnknownUrlSchemes);
        connect(p, &QWebEngineProfile::downloadRequested, this, [this, incognito](QWebEngineDownloadRequest *request) { download(request, incognito); });
        return p;
    }
    void addTab(bool incognito, const QUrl &url = {}) {
        if (tabs->count() >= 12) { status->setText("Browser tab limit reached."); return; }
        auto *p = profile(incognito);
        if (!p) { status->setText("Cannot create the browser profile directory."); return; }
        auto *view = new View;
        view->setPage(new Page(p, view));
        view->openTab = [this, incognito](const QUrl &target) { addTab(incognito, target); };
        if (!incognito && downloads && downloads->queueRecoverableLink)
            view->queueRecoverableLink = [this](const QUrl &target) {
                if (!downloads || !downloads->queueRecoverableLink) return;
                QMessageBox confirm(QMessageBox::Question, "Queue recoverable download",
                    tr("Save this HTTPS address in the Downloads queue? Start it there. Browser cookies and credentials will not be shared. Do not use a secret or expiring link.\n\n%1").arg(target.toDisplayString()),
                    QMessageBox::Yes | QMessageBox::No,this);
                confirm.setTextFormat(Qt::PlainText);
                confirm.setDefaultButton(QMessageBox::No);
                if (confirm.exec() == QMessageBox::Yes && downloads && !downloads->queueRecoverableLink(target))
                    status->setText("Could not add the recoverable download.");
            };
        tabs->setCurrentIndex(tabs->addTab(view, incognito ? "Private" : "Home"));
        connect(view->page(), &QWebEnginePage::certificateError, view, [this,view](QWebEngineCertificateError error) {
            const auto message="Certificate rejected for "+error.url().host()+": "+error.description().left(240);
            view->setProperty("navigationError",message);
            if (view==current()) status->setText(message);
            error.rejectCertificate();
        });
        connect(view->page(),&QWebEnginePage::loadingChanged,view,[this,view](const QWebEngineLoadingInfo &info) {
            if (info.status()!=QWebEngineLoadingInfo::LoadFailedStatus ||
                !view->property("navigationError").toString().isEmpty()) return;
            const auto message="Could not load "+info.url().host()+" ("+QString::number(info.errorCode())+"). "
                               +info.errorString().left(200);
            view->setProperty("navigationError",message);
            if (view==current()) status->setText(message);
        });
        connect(view->page(), &QWebEnginePage::permissionRequested, view, [view](QWebEnginePermission permission) {
            if (permission.permissionType() != QWebEnginePermission::PermissionType::Notifications ||
                permission.origin().scheme() != "https" || !webUrl(permission.origin())) {
                permission.deny();
                return;
            }
            if (view->findChild<QMessageBox *>("notificationConsent")) {
                permission.deny();
                return;
            }
            auto *box = new QMessageBox(QMessageBox::Question, "Website notifications",
                QString("Allow notifications from %1?").arg(permission.origin().toDisplayString()),
                QMessageBox::Yes | QMessageBox::No, view);
            box->setObjectName("notificationConsent");
            box->setTextFormat(Qt::PlainText);
            box->setDefaultButton(QMessageBox::No);
            box->setAttribute(Qt::WA_DeleteOnClose);
            connect(box, &QMessageBox::finished, view, [view, permission](int result) {
                if (!permission.isValid()) return;
                const auto strip = QUrl::RemovePath | QUrl::RemoveQuery | QUrl::RemoveFragment;
                if (result == QMessageBox::Yes &&
                    view->url().adjusted(strip) == permission.origin().adjusted(strip)) permission.grant();
                else permission.deny();
            });
            box->open();
        });
        connect(view->page(), &QWebEnginePage::fullScreenRequested, view, [this](QWebEngineFullScreenRequest request) {
            request.reject();
            status->setText("Website fullscreen denied. Use the Browser menu to control the window.");
        });
        connect(view, &QWebEngineView::renderProcessTerminated, view, [this, view](auto, int) {
            if (view == current()) {
                progress->hide();
                status->setText("Page renderer stopped. Reload to reopen the page.");
            }
        });
        connect(view, &QWebEngineView::urlChanged, view, [this, view] { if (view == current()) updateAddress(); });
        connect(view, &QWebEngineView::titleChanged, view, [this, view, incognito](const QString &title) {
            const int i = tabs->indexOf(view);
            if (i >= 0) tabs->setTabText(i, (incognito ? QString("Private · ") : QString{}) + title.left(48));
        });
        connect(view, &QWebEngineView::loadStarted, view, [this, view] {
            view->setProperty("navigationError",QString{});
            if (view == current()) { progress->setValue(0); progress->show(); status->clear(); }
        });
        connect(view, &QWebEngineView::loadProgress, view, [this, view](int value) {
            if (view == current()) progress->setValue(value);
        });
        connect(view, &QWebEngineView::loadFinished, view, [this, view, incognito](bool ok) {
            if (view == current()) {
                progress->hide();
                if (!ok && status->text().isEmpty()) status->setText("Page did not load.");
            }
            if (ok && !incognito && webUrl(view->url())) saveEntry("history", view->title(), view->url());
        });
        if (webUrl(url)) view->setUrl(url); else home(view);
    }
    void closeTab(int index) {
        auto *view = static_cast<View *>(tabs->widget(index));
        if (!view) return;
        tabs->removeTab(index);
        delete view;
        if (privateProfile) {
            bool open = false;
            for (int i = 0; i < tabs->count(); ++i)
                open |= static_cast<View *>(tabs->widget(i))->page()->profile() == privateProfile;
            if (!open) { delete privateProfile; privateProfile = nullptr; }
        }
        if (tabs->count() == 0) addTab(false);
    }
    void updateAddress() {
        completer->popup()->hide();
        address->setCompleter(isPrivate() || !current() ? nullptr : completer);
        if (isPrivate()) suggestions->clear();
        status->setText(current() ? current()->property("navigationError").toString() : QString{});
        address->setText(current() && webUrl(current()->url()) ? current()->url().toDisplayString() : QString{});
        progress->hide();
    }
    void home(View *view) {
        if (QSettings().value("browser/blankStart", false).toBool()) {
            view->setUrl(QUrl("about:blank"));
            return;
        }
        const auto theme = QSettings().value("appearance/theme", "illuminated").toString();
        const bool parchment = theme.isEmpty() || theme == "illuminated" || theme == "scriptorium";
        QString html = "<!doctype html><meta name='viewport' content='width=device-width'>"
            "<meta http-equiv='Content-Security-Policy' content=\"default-src 'none'; style-src 'unsafe-inline'\">"
            "<title>Testament Browser</title><style>body{margin:2em;font:18px Georgia,serif}"
            "h1{font-size:1.6em}h2{font-size:1.15em}li{margin:.35em 0}</style>";
        html += parchment
            ? "<style>body{background:#f1e1b8;color:#39291a}a{color:#674815}</style>"
            : "<style>body{background:#1c1f24;color:#f1efe8}a{color:#f4c542}</style>";
        html += "<h1>Testament Browser</h1>";
        html += searchProvider().isEmpty()
            ? "<p>Enter an address or configure a search provider in the Browser menu.</p>"
            : "<p>Use the address bar to visit a site or search.</p>";
        html += "<p>These links open only when you choose them. Testament does not connect at startup.</p>";
        const auto appendLinks = [&html](const QString &heading, const QVariantList &rows) {
            QString items;
            for (const auto &entry : rows.mid(0, 128)) {
                const auto row = entry.toMap();
                const QUrl url(row.value("url").toString(), QUrl::StrictMode);
                if (!webUrl(url)) continue;
                items += "<li><a href=\"" + url.toString(QUrl::FullyEncoded).toHtmlEscaped() + "\">"
                    + row.value("title").toString().toHtmlEscaped() + "</a></li>";
            }
            if (!items.isEmpty()) html += "<h2>" + heading + "</h2><ul>" + items + "</ul>";
        };
        if (!view->page()->profile()->isOffTheRecord()) {
            appendLinks("Scripture, research and archives", entries("startLinks"));
            appendLinks("Bookmarks", entries("bookmarks"));
        }
        view->setHtml(html);
    }
    void navigate(const QString &text) {
        auto *view = current();
        if (!view) return;
        const auto entry=text.trimmed();
        QUrl url(entry,QUrl::StrictMode);
        static const QRegularExpression space(R"(\s)");
        static const QRegularExpression dns(
            R"(^(?:[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\.)+(?:[a-z](?:[a-z0-9-]{0,61}[a-z0-9])?)\.?$)");
        static const QRegularExpression explicitScheme(R"(^[A-Za-z][A-Za-z0-9+.-]*:)");
        if (!webUrl(url) && !entry.contains(space) && !entry.contains("://") && !entry.startsWith('/')) {
            const QUrl secure("https://"+entry,QUrl::StrictMode);
            QHostAddress literal;
            if (webUrl(secure) && (dns.match(QString::fromLatin1(QUrl::toAce(secure.host())).toLower()).hasMatch()
                                   || literal.setAddress(secure.host())))
                url=secure;
        }
        if (webUrl(url)) { view->setUrl(url); return; }
        if (entry.contains("://") || explicitScheme.match(entry).hasMatch()) {
            status->setText("Invalid address. Use an HTTP or HTTPS URL without credentials.");
            return;
        }
        auto provider=searchProvider();
        if (!entry.isEmpty() && provider.contains("%1")) {
            provider.replace("%1",QString::fromLatin1(QUrl::toPercentEncoding(entry)));
            url=QUrl(provider,QUrl::StrictMode);
            if (webUrl(url) && url.scheme()=="https") { view->setUrl(url); return; }
        }
        status->setText("Enter a web address or configure an HTTPS search provider in the Browser menu.");
    }
    QVariantList entries(const QString &kind) {
        const QVariantList startLinks{
            QVariantMap{{"title", "Scripture · eBible"}, {"url", "https://ebible.org/"}},
            QVariantMap{{"title", "Research · STEP Bible"}, {"url", "https://www.stepbible.org/"}},
            QVariantMap{{"title", "Research · Christian Classics Ethereal Library"}, {"url", "https://ccel.org/"}},
            QVariantMap{{"title", "Historical archives · Library of Congress Maps"}, {"url", "https://www.loc.gov/maps/"}}
        };
        return QSettings().value("browser/" + kind,
            kind == "bookmarks" ? defaults : kind == "startLinks" ? startLinks : QVariantList{}).toList();
    }
    void saveEntry(const QString &kind, const QString &title, const QUrl &url) {
        auto sanitized = url;
        sanitized.setFragment(QString{});
        if (kind == "history") sanitized.setQuery(QString{});
        auto rows = entries(kind);
        QVariantMap saved;
        for (int i = rows.size() - 1; i >= 0; --i) {
            const auto row = rows[i].toMap();
            if (row.value("url").toString() != sanitized.toString()) continue;
            saved = row;
            rows.removeAt(i);
        }
        saved["title"] = title.left(160);
        saved["url"] = sanitized.toString();
        rows.prepend(saved);
        QSettings().setValue("browser/" + kind, rows.mid(0,128));
    }
    void bookmark() {
        auto *v = current();
        if (!v || !webUrl(v->url()) || v->page()->profile()->isOffTheRecord()) return;
        bool ok;
        const auto title = QInputDialog::getText(this, "Bookmark page", "Title", QLineEdit::Normal, v->title(), &ok);
        if (ok) saveEntry("bookmarks", title, v->url());
    }
    void transferBookmarks(bool importing) {
        if (isPrivate()) { status->setText("Bookmarks are hidden in private tabs."); return; }
        constexpr qint64 maxBytes = 2 * 1024 * 1024;
        constexpr int maxEntries = 128;
        const auto format = QStringLiteral("testament-browser-bookmarks");
        const auto filter = QStringLiteral("Testament bookmarks (*.json)");
        auto rows = entries("bookmarks").mid(0,maxEntries);
        if (!importing) {
            const auto path = QFileDialog::getSaveFileName(this,"Export bookmarks","testament-bookmarks.json",filter);
            if (path.isEmpty() || isPrivate()) return;
            const auto bytes = QJsonDocument(QJsonObject{
                {"format",format},{"version",1},{"bookmarks",QJsonArray::fromVariantList(rows)}
            }).toJson(QJsonDocument::Compact);
            QSaveFile file(path);
            const bool saved = bytes.size() <= maxBytes && file.open(QIODevice::WriteOnly) &&
                               file.write(bytes) == bytes.size() && file.commit();
            status->setText(saved ? "Bookmarks exported." : "Could not export bookmarks.");
            return;
        }

        const auto path = QFileDialog::getOpenFileName(this,"Import bookmarks",{},filter);
        if (path.isEmpty() || isPrivate()) return;
        QFile file(path);
        if (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly)) {
            status->setText("Could not read the bookmark file.");
            return;
        }
        const auto bytes = file.read(maxBytes+1);
        const auto manifest = bytes.size() <= maxBytes ? QJsonDocument::fromJson(bytes).object() : QJsonObject{};
        const auto bookmarks = manifest.value("bookmarks").toArray();
        if (manifest.value("format").toString() != format || manifest.value("version") != QJsonValue(1) ||
            !manifest.value("bookmarks").isArray() || bookmarks.size() > maxEntries) {
            status->setText("This is not a supported Testament bookmark file.");
            return;
        }
        QSet<QUrl> seen;
        for (const auto &row : rows) seen.insert(QUrl(row.toMap().value("url").toString(),QUrl::StrictMode));
        const auto original = rows.size();
        for (const auto &bookmark : bookmarks) {
            const auto row = bookmark.toObject();
            const QUrl url(row.value("url").toString(),QUrl::StrictMode);
            if (!webUrl(url) || seen.contains(url) || rows.size() >= maxEntries) continue;
            seen.insert(url);
            rows.append(QVariantMap{{"title",row.value("title").toString().left(160)},{"url",url.toString()}});
        }
        if (rows.size() > original) {
            QSettings settings;
            settings.setValue("browser/bookmarks",rows);
            settings.sync();
            if (settings.status() != QSettings::NoError) {
                status->setText("Could not save imported bookmarks.");
                return;
            }
            if (auto *view = current(); view && !webUrl(view->url())) home(view);
        }
        status->setText(QString("Imported %1 bookmarks. Skipped %2 duplicate, invalid or excess links.")
                        .arg(rows.size()-original).arg(bookmarks.size()-(rows.size()-original)));
    }
    void chooseSaved(const QString &kind) {
        if (isPrivate()) { status->setText("Saved pages are hidden in private tabs."); return; }
        auto rows = entries(kind).mid(0,128);
        const bool editable = kind != "history";
        if (rows.isEmpty() && !editable) { status->setText("Nothing saved yet."); return; }
        QStringList labels;
        for (int i = 0; i < rows.size(); ++i) {
            const auto row = rows[i].toMap();
            auto label = QString("%1. %2 · %3").arg(i+1).arg(row.value("title").toString(), row.value("url").toString());
            if (!row.value("status").toString().isEmpty())
                label += " · " + row.value("status").toString();
            labels << label;
        }
        if (editable && rows.size() < 128) labels << "Add link…";
        bool ok;
        const auto text = QInputDialog::getItem(this, kind == "startLinks" ? "Start page links" : "Browser " + kind, "Saved pages", labels, 0, false, &ok);
        const int index = labels.indexOf(text);
        if (!ok || index < 0 || !current()) return;
        if (!editable) {
            const auto action = QInputDialog::getItem(this,"History entry","Action",{"Open","Remove from history"},0,false,&ok);
            if (!ok || isPrivate()) return;
            if (action == "Remove from history") {
                const auto address = rows.at(index).toMap().value("url");
                auto latest = entries(kind);
                latest.removeIf([&](const auto &item) { return item.toMap().value("url") == address; });
                QSettings settings;
                settings.setValue("browser/history",latest);
                settings.sync();
                status->setText(settings.status() == QSettings::NoError ?
                    "History entry removed." : "Could not save Browser history.");
                return;
            }
        }
        if (editable) {
            const bool adding = index == rows.size();
            const auto action = adding ? QString("Edit") : QInputDialog::getItem(
                this, "Saved link", "Action", {"Open", "Edit", "Remove"}, 0, false, &ok);
            if (!ok) return;
            if (action == "Remove") rows.removeAt(index);
            if (action == "Edit") {
                auto row = adding ? QVariantMap{} : rows[index].toMap();
                const auto title = QInputDialog::getText(this, "Saved link", "Title", QLineEdit::Normal,
                    row.value("title").toString(), &ok).trimmed();
                if (!ok || title.isEmpty()) return;
                const auto addressText = QInputDialog::getText(this, "Saved link", "HTTP or HTTPS address",
                    QLineEdit::Normal, row.value("url").toString(), &ok).trimmed();
                if (!ok) return;
                const QUrl url(addressText, QUrl::StrictMode);
                if (!webUrl(url)) { status->setText("Enter a valid HTTP or HTTPS address."); return; }
                row["title"] = title.left(160);
                row["url"] = url.toString();
                if (adding) rows.append(row);
                else rows[index] = row;
            }
            if (action != "Open") {
                QSettings().setValue("browser/" + kind, rows);
                if (auto *view = current(); view && !webUrl(view->url())) home(view);
                return;
            }
        }
        navigate(rows[index].toMap().value("url").toString());
    }
    void download(QWebEngineDownloadRequest *request, bool privateDownload) {
        QPointer<QWebEngineDownloadRequest> pending(request);
        const auto name = request->suggestedFileName();
        static const QRegularExpression safe("^[A-Za-z0-9][A-Za-z0-9_. -]{0,119}$");
        if (!downloads || !webUrl(request->url()) || !safe.match(name).hasMatch() ||
            name.endsWith('.') || name.endsWith(' ') || request->totalBytes() > downloadLimit) {
            request->cancel();
            status->setText("Download rejected: unsupported filename, origin, or size.");
            return;
        }
        const auto parent = QSettings().value("browser/downloadParent", profileRoot()).toString();
        const auto root = QDir(parent).filePath("browser-downloads");
        if (!QDir::isAbsolutePath(parent) || !privateDirectory(root)) { request->cancel(); return; }
        // Sequential duplicate filenames always receive a new private directory.
        const auto stage = QDir(root).filePath(QUuid::createUuid().toString(QUuid::WithoutBraces));
        QMessageBox question(QMessageBox::Question, "Accept browser download",
            "Save " + name + " to\n" + stage + "?", QMessageBox::Yes | QMessageBox::No, this);
        question.setTextFormat(Qt::PlainText);
        question.setDefaultButton(QMessageBox::No);
        if (question.exec() != QMessageBox::Yes || !pending || !downloads) {
            if (pending) pending->cancel();
            return;
        }
        if (!QDir().mkdir(stage) || !privateDirectory(stage)) { pending->cancel(); return; }
        auto *row = downloads->add(name, stage, request->url(), privateDownload,
            [pending] { if (pending) pending->cancel(); },
            [pending] {
                if (!pending || pending->state() != QWebEngineDownloadRequest::DownloadInProgress) return;
                if (pending->isPaused()) pending->resume();
                else pending->pause();
            });
        if (!row) {
            pending->cancel();
            QDir().rmdir(stage);
            return;
        }
        auto *queue = downloads.data();
        active.removeIf([](const auto &entry) { return !entry.request || entry.request->isFinished(); });
        active.append({pending, row});
        pending->setDownloadDirectory(stage);
        pending->setDownloadFileName(name);
        const auto refresh = [queue, pending, row] {
            if (!pending) return;
            if (pending->receivedBytes() > downloadLimit && !pending->isFinished()) pending->cancel();
            const auto state = pending->state();
            const bool finished = pending->isFinished();
            const bool complete = state == QWebEngineDownloadRequest::DownloadCompleted;
            queue->update(row, complete ? "Completed" : state == QWebEngineDownloadRequest::DownloadCancelled ?
                "Cancelled" : state == QWebEngineDownloadRequest::DownloadInterrupted ? (finished ? "Failed" : "Interrupted") :
                pending->isPaused() ? "Paused" : "Downloading", pending->receivedBytes(), pending->totalBytes(), finished, complete);
            if (finished) pending->disconnect(queue);
        };
        connect(pending, &QWebEngineDownloadRequest::receivedBytesChanged, queue, refresh);
        connect(pending, &QWebEngineDownloadRequest::isFinishedChanged, queue, refresh);
        connect(pending, &QWebEngineDownloadRequest::isPausedChanged, queue, refresh);
        QTimer::singleShot(180000, pending, [pending] { if (pending && !pending->isFinished()) pending->cancel(); });
        pending->accept();
        refresh();
    }
};
}
QWidget *createBrowserWorkspace(BrowserDownloads *downloads, const QString &directory,
                                std::function<void()> close, QWidget *parent) {
    return new Browser(downloads, directory, std::move(close), parent);
}
