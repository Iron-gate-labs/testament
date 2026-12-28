#include "referenceworkspace.h"
#include "reviewedcollections.h"

#include <QGridLayout>
#include <QComboBox>
#include <QSignalBlocker>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>

ReferenceWorkspace::ReferenceWorkspace(QString path, QWidget *parent)
    : QWidget(parent), database(std::move(path)) {
    auto *layout = new QGridLayout(this);
    search = new QLineEdit;
    search->setPlaceholderText("Search title or text");
    search->setMaxLength(120);
    search->setAccessibleName("Reference works search");
    auto *find = new QPushButton("Find");
    list = new QListWidget;
    list->setAccessibleName("Reference works results");
    body = new QPlainTextEdit;
    body->setReadOnly(true);
    references = new QListWidget;
    references->setAccessibleName("Publisher Scripture citations");
    references->setMaximumHeight(95);
    connect(references,&QListWidget::itemActivated,this,[this](const QListWidgetItem *item) {
        if (openCitation && item) openCitation(item->text());
    });
    provenance = new QLabel;
    provenance->setTextFormat(Qt::PlainText);
    provenance->setWordWrap(true);
    back = new QPushButton("Previous page");
    next = new QPushButton("Next page");
    jump = new QPushButton("Open Scripture chapter");
    save = new QPushButton("Save to Study");
    edition=new QComboBox;
    edition->setAccessibleName("Commentary edition");
    edition->hide();
    layout->addWidget(edition,5,0,1,4);
    connect(edition,&QComboBox::currentIndexChanged,this,[this] { setModule(edition->currentData().toString()); });
    layout->addWidget(search,0,0,1,3);
    layout->addWidget(find,0,3);
    layout->addWidget(provenance,1,0,1,4);
    layout->addWidget(list,2,0,2,2);
    layout->addWidget(body,2,2,1,2);
    layout->addWidget(references,3,2,1,2);
    layout->addWidget(back,4,0);
    layout->addWidget(next,4,1);
    layout->addWidget(jump,4,2);
    layout->addWidget(save,4,3);
    layout->setRowStretch(2,1);
    layout->setColumnStretch(2,1);
    layout->setColumnStretch(3,1);
    auto searchNow = [this] { page = 0; refresh(); };
    connect(search,&QLineEdit::returnPressed,this,searchNow);
    connect(find,&QPushButton::clicked,this,searchNow);
    connect(back,&QPushButton::clicked,this,[this] { if (page) { --page; refresh(); } });
    connect(next,&QPushButton::clicked,this,[this] { if (page < 100) { ++page; refresh(); } });
    connect(list,&QListWidget::currentItemChanged,this,[this](QListWidgetItem *item) {
        if (item) openArticle(item->data(Qt::UserRole).toString());
    });
    connect(jump,&QPushButton::clicked,this,[this] {
        if (openChapter && selected.chapter > 0) openChapter(selected.book,selected.chapter);
    });
    connect(save,&QPushButton::clicked,this,[this] {
        if (saveResearch && !selected.id.isEmpty()) saveResearch({
            module == "smith" ? "Dictionary Smith" : module == "wesley" ? "Commentary Wesley" :
            module == "easton" ? "Dictionary" : module=="henry-concise" ? "Commentary Concise" : "Commentary", selected.id, selected.title,
            selected.author + "\n" + selected.edition + "\n" + selected.license + "\n" + selected.url});
    });
}

QString ReferenceWorkspace::databaseFor(const QString &name) const {
    const auto managed = managedCollectionPath(name);
    return managed.isEmpty() ? database : managed;
}

void ReferenceWorkspace::setModule(const QString &requested) {
    QString name = requested;
    const bool dictionary = name == "easton" || name == "smith";
    const QSignalBlocker block(edition);
    edition->clear();
    edition->setAccessibleName(dictionary ? "Dictionary edition" : "Commentary edition");
    if (dictionary) {
        // Offer only dictionaries that are actually installed; a release package may contain none.
        // Held review dictionaries stay closed unless the user installed a managed collection.
        const auto offer = [&](const QString &id, const QString &title, bool held) {
            if (held && managedCollectionPath(id).isEmpty()) return;
            if (!listArticles(databaseFor(id), id).isEmpty()) edition->addItem(title, id);
        };
        offer("easton", "Easton’s Bible Dictionary", true);
        offer("smith", "Smith’s Bible Dictionary", true);
    } else {
        if (!listArticles(databaseFor("henry"), "henry").isEmpty()) edition->addItem("Matthew Henry • Whole Bible", "henry");
        if (!managedCollectionPath("henry-concise").isEmpty() && !listArticles(databaseFor("henry-concise"), "henry-concise").isEmpty())
            edition->addItem("Matthew Henry • Concise", "henry-concise");
        if (!managedCollectionPath("wesley").isEmpty() && !listArticles(databaseFor("wesley"), "wesley").isEmpty())
            edition->addItem("Wesley’s Explanatory Notes", "wesley");
    }
    if (edition->findData(name) < 0 && edition->count()) name = edition->itemData(0).toString();
    edition->setCurrentIndex(edition->findData(name));
    edition->setVisible(edition->count() > 1);
    search->setEnabled(edition->currentIndex() >= 0);
    if (edition->count() == 0) {
        // Honest availability instead of an empty, apparently broken list.
        module.clear();
        currentDatabase.clear();
        list->clear();
        showArticle({});
        back->setEnabled(false);
        next->setEnabled(false);
        provenance->setText(dictionary
            ? "No Bible dictionary is installed. This package does not include one; dictionaries can be added through Library when available."
            : "No commentary is installed. Commentaries can be added through Library when available.");
        return;
    }
    const auto path = databaseFor(name);
    if (module == name && currentDatabase == path) return;
    currentDatabase = path;
    module = name;
    page = 0;
    search->clear();
    refresh();
}

void ReferenceWorkspace::lookup(const QString &word) {
    search->setText(word.left(120));
    page = 0;
    refresh();
}

void ReferenceWorkspace::refresh() {
    list->clear();
    const auto entries = listArticles(databaseFor(module),module,search->text(),{},0,page);
    back->setEnabled(page > 0);
    next->setEnabled(entries.size() == 80 && page < 100);
    showArticle({});
    for (const auto &entry : entries) {
        auto *item = new QListWidgetItem(entry.title,list);
        item->setData(Qt::UserRole,entry.id);
    }
    if (list->count()) list->setCurrentRow(0);
}

bool ReferenceWorkspace::openArticle(const QString &id) {
    const auto article = readArticle(databaseFor(module),module,id);
    showArticle(article);
    return !article.id.isEmpty();
}

void ReferenceWorkspace::showArticle(const ReferenceArticle &article) {
    selected = article;
    jump->setEnabled(selected.chapter > 0);
    save->setEnabled(!selected.id.isEmpty());
    references->setVisible(!selected.refs.isEmpty());
    references->clear();
    references->addItems(selected.refs.split('\n',Qt::SkipEmptyParts).mid(0,300));
    references->setToolTip("Open a publisher Scripture citation with Enter or double-click.");
    if (selected.id.isEmpty()) {
        provenance->setText("No matching local articles.");
        body->clear();
        return;
    }
    provenance->setText(((module == "easton" || module == "smith") ? "Historical dictionary" : "Traditional commentary") +
                        QString(" • ") + selected.author + " • " + selected.edition + " • " + selected.license);
    if (module == "henry" && selected.book == "2CH" && (selected.chapter == 28 || selected.chapter == 29))
        provenance->setText(provenance->text() + "\nChapter follows the printed heading. CCEL’s tagged citations differ.");
    body->setPlainText(selected.title + "\n\n" + selected.body + "\n\nPublisher source\n" + selected.url);
}
