#include "searchworkspace.h"
#include "libraryworkspace.h"
#include "scriptureengine.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QTextBrowser>
#include <QTimer>
#include <QUrl>
#include <chrono>

SearchWorkspace::SearchWorkspace(const QString &path, QWidget *parent)
    : QWidget(parent), databasePath(path) {
    auto *layout = new QGridLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    input = new QComboBox;
    input->setEditable(true);
    input->setInsertPolicy(QComboBox::NoInsert);
    input->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    input->setAccessibleName("Scripture search");
    input->lineEdit()->setMaxLength(256);
    input->lineEdit()->setPlaceholderText("Words, phrase, or reference");
    input->addItems(QSettings().value("search/history").toStringList());
    input->clearEditText();
    submit = new QPushButton("Search");
    auto *clear = new QPushButton("Clear history");
    auto *scope=new QComboBox;
    scope->addItems({"Scriptures","Library"});
    scope->setAccessibleName("Search scope");
    layout->addWidget(scope,0,0);
    layout->addWidget(input, 0, 1);
    layout->addWidget(submit, 0, 2);
    layout->addWidget(clear, 0, 3);

    translation = new QComboBox;
    testament = new QComboBox;
    book = new QComboBox;
    order = new QComboBox;
    translation->setAccessibleName("Translation filter");
    testament->setAccessibleName("Testament filter");
    book->setAccessibleName("Book filter");
    order->setAccessibleName("Result order");
    translation->addItem("All translations", "");
    testament->addItem("Both Testaments", "");
    testament->addItem("Old Testament", "OT");
    testament->addItem("New Testament", "NT");
    book->addItem("All books", "");
    order->addItems({"Canonical", "Relevance"});
    int column = 0;
    for (auto *filter : {translation, testament, book, order}) {
        filter->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        filter->setMinimumContentsLength(7);
        layout->addWidget(filter, 1, column++);
    }

    status = new QLabel("Enter words, a quoted phrase, or a reference.");
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    results = new QTextBrowser;
    results->setObjectName("parchment");
    results->setAccessibleName("Scripture search results");
    QPalette paper = results->palette();
    paper.setBrush(QPalette::Base, QBrush(QPixmap(":/cathedral/assets/paper-soft.png")));
    results->setPalette(paper);
    results->setOpenLinks(false);
    results->setOpenExternalLinks(false);
    back = new QPushButton("Previous page");
    forward = new QPushButton("Next page");
    back->setEnabled(false);
    forward->setEnabled(false);
    layout->addWidget(status, 2, 0, 1, 4);
    layout->addWidget(results, 3, 0, 1, 4);
    layout->addWidget(back, 4, 0, 1, 2);
    layout->addWidget(forward, 4, 2, 1, 2);

    poll = new QTimer(this);
    poll->setInterval(15);
    connect(poll, &QTimer::timeout, this, [this,scope] {
        if (pending.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        poll->stop();
        page = pending.get();
        if (scope->currentIndex()==0) showResults();
        else submit->setEnabled(true);
    });
    connect(scope,&QComboBox::currentIndexChanged,this,[this,scope] {
        const bool scriptures=scope->currentIndex()==0;
        for (auto *filter : {translation,testament,book,order}) filter->setVisible(scriptures);
        results->clear();
        if (scriptures && !pending.valid() && !request.query.isEmpty()) showResults();
        else status->setText(scriptures ? "Enter words, a quoted phrase, or a reference." :
                                         "Search the text of enabled Library resources.");
        back->setVisible(scriptures);
        forward->setVisible(scriptures);
        input->lineEdit()->setPlaceholderText(scriptures ? "Words, phrase, or reference" : "Library word or phrase");
    });
    connect(submit, &QPushButton::clicked, this, [this,scope] {
        if (scope->currentIndex()==1) {
            const auto text=input->currentText().trimmed();
            if (text.isEmpty() || !searchLibrary) return;
            const auto library=searchLibrary(text);
            status->setText(library.message);
            QString html;
            for (const auto &hit : library.hits)
                html += "<p><a href='library:"+hit.id.toHtmlEscaped()+"'><b>"+hit.title.toHtmlEscaped()+
                        "</b></a><br>"+QString("%1 · %2 · %3").arg(hit.category,hit.publisher,hit.edition).toHtmlEscaped()+
                        "<br>"+hit.extract.toHtmlEscaped()+"</p><hr>";
            results->setHtml(html);
            return;
        }
        if (pending.valid()) return;
        request = {input->currentText().trimmed(), translation->currentData().toString(),
                   testament->currentData().toString(), book->currentData().toString(),
                   order->currentIndex() == 1, 0};
        if (!request.query.isEmpty()) {
            auto history = QSettings().value("search/history").toStringList();
            history.removeAll(request.query);
            history.prepend(request.query);
            history = history.mid(0, 20);
            QSettings().setValue("search/history", history);
            input->clear();
            input->addItems(history);
            input->setEditText(request.query);
        }
        load(0);
    });
    connect(input->lineEdit(), &QLineEdit::returnPressed, submit, &QPushButton::click);
    connect(clear, &QPushButton::clicked, this, [this] {
        QSettings().remove("search/history");
        const auto query = input->currentText();
        input->clear();
        input->setEditText(query);
    });
    connect(back, &QPushButton::clicked, this, [this] { load(request.page - 1); });
    connect(forward, &QPushButton::clicked, this, [this] { load(request.page + 1); });
    connect(results, &QTextBrowser::anchorClicked, this, [this,scope](const QUrl &url) {
        if (scope->currentIndex()==1) {
            if (url.scheme()=="library" && openLibraryText) openLibraryText(url.path());
            return;
        }
        bool ok;
        const int index = url.path().toInt(&ok);
        if (!ok || index < 0 || index >= page.hits.size() || pending.valid()) return;
        const auto &hit = page.hits.at(index);
        if (url.scheme() == "read" && openHit) openHit(hit);
        if (url.scheme() == "copy") QApplication::clipboard()->setText(hit.text);
        if (url.scheme() == "cite") QApplication::clipboard()->setText(hit.text + "\n" + hit.citation());
    });
    setScriptureDatabase(path);
}

void SearchWorkspace::setScriptureDatabase(const QString &path)
{
    if (busy()) return;
    databasePath=path;
    const auto oldTranslation=translation->currentData();
    const auto oldBook=book->currentData();
    translation->clear();
    book->clear();
    translation->addItem("All translations","");
    book->addItem("All books","");
    ScriptureEngine engine;
    if (engine.open(path)) {
        for (const auto &item : engine.translations()) translation->addItem(item.second,item.first);
        for (const auto &item : engine.books()) book->addItem(item.name,item.book);
    }
    translation->setCurrentIndex(qMax(0,translation->findData(oldTranslation)));
    book->setCurrentIndex(qMax(0,book->findData(oldBook)));
    page={};
    results->clear();
    back->setEnabled(false);
    forward->setEnabled(false);
    status->setText("Enter words, a quoted phrase, or a reference.");
}

void SearchWorkspace::focusQuery() {
    input->lineEdit()->setFocus();
    input->lineEdit()->selectAll();
}

void SearchWorkspace::load(int number) {
    if (pending.valid()) return;
    request.page = number;
    status->setText("Searching…");
    results->clear();
    submit->setEnabled(false);
    forward->setEnabled(false);
    back->setEnabled(false);
    pending = std::async(std::launch::async, [path = databasePath, query = request] {
        ScriptureEngine engine;
        engine.open(path);
        return engine.search(query);
    });
    poll->start();
}

void SearchWorkspace::showResults() {
    submit->setEnabled(true);
    const int start = request.page * SearchRequest::pageSize;
    if (!page.error.isEmpty()) status->setText(page.error);
    else if (request.query.isEmpty()) status->setText("Enter a Scripture search.");
    else if (!page.total) status->setText("No results.");
    else status->setText(QString("%1–%2 of %3 results%4").arg(start + 1)
                         .arg(start + page.hits.size()).arg(page.total)
                         .arg(page.total > SearchRequest::maxPages * SearchRequest::pageSize
                              ? " (showing up to 10,000)" : ""));
    back->setEnabled(request.page > 0);
    forward->setEnabled(start + page.hits.size() < page.total &&
                        request.page + 1 < SearchRequest::maxPages);
    QString html = "<style>a { color:#79251a; } p { margin-bottom:8px; }</style>";
    for (int i = 0; i < page.hits.size(); ++i) {
        const auto &hit = page.hits.at(i);
        auto index = QString::number(i);
        html += "<p><a href='read:" + index + "'><b>" + hit.citation().toHtmlEscaped() +
                "</b></a><br><span style='white-space:pre-wrap'>" + hit.html() + "</span><br><a href='copy:" + index +
                "'>Copy verse</a> &nbsp; <a href='cite:" + index +
                "'>Copy with reference</a></p><hr>";
    }
    results->setHtml(html);
    if (searched && request.page == 0 && !request.query.isEmpty() && page.error.isEmpty()) searched(request.query);
}
