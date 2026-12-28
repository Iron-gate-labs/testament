#include "hebrewworkspace.h"
#include "scripturepresentation.h"

#include <QComboBox>
#include <QFileInfo>
#include <QLabel>
#include <QSet>
#include <QSignalBlocker>
#include <QPushButton>
#include <QTextBrowser>
#include <QUrl>
#include <QVBoxLayout>

HebrewWorkspace::HebrewWorkspace(const QString &path, QWidget *parent)
    : QWidget(parent), sourceDirectory(QFileInfo(path).absolutePath()) {
    auto *layout = new QVBoxLayout(this);
    auto *source = new QLabel("Open Scriptures Hebrew Bible • WLC text public domain • "
                              "Lemma and morphology CC BY 4.0 • github.com/openscriptures/morphhb");
    source->setTextFormat(Qt::PlainText);
    source->setWordWrap(true);
    layout->addWidget(source);
    books = new QComboBox;
    books->setAccessibleName("Hebrew book");
    for (const auto &book : hebrewBooks())
        if (QFileInfo::exists(sourceDirectory + '/' + book.osis + ".xml"))
            books->addItem(book.title, book.osis);
    layout->addWidget(books);
    chapters = new QComboBox;
    layout->addWidget(chapters);
    text = new ScriptureReader;
    text->setAccessibleName("Hebrew source text");
    styleScriptureBrowser(*text);
    text->document()->setDefaultFont(QFont("serif",18));
    text->setLayoutDirection(Qt::RightToLeft);
    layout->addWidget(text,1);
    detail = new QLabel;
    detail->setTextFormat(Qt::PlainText);
    detail->setWordWrap(true);
    layout->addWidget(detail);
    lookUp = new QPushButton("Open tagged Strong’s entry");
    lookUp->setEnabled(false);
    layout->addWidget(lookUp);
    connect(chapters,&QComboBox::currentIndexChanged,this,[this] { render(); });
    connect(text,&QTextBrowser::anchorClicked,this,[this](const QUrl &link) {
        if (link.scheme() != "token" || !displayed.contains(link.path())) return;
        const auto token = displayed.value(link.path());
        selectedStrong = token.strongs();
        const auto language = token.morphology.startsWith('A') ? "Aramaic" :
                              token.morphology.startsWith('H') ? "Hebrew" : "Unspecified";
        detail->setText(token.text + " • " + token.id + " • " + language + "\nPublisher lemma tags • " + token.lemma +
                        "\nPublisher morphology • " + token.morphology);
        lookUp->setEnabled(!selectedStrong.isEmpty());
    });
    connect(lookUp,&QPushButton::clicked,this,[this] {
        if (openLexical && !selectedStrong.isEmpty()) openLexical(selectedStrong);
    });
    books->setCurrentIndex(qMax(0, books->findData("Ruth")));
    connect(books, &QComboBox::currentIndexChanged, this, [this] { loadBook(); });
    loadBook();
}

void HebrewWorkspace::selectBook(const QString &osis) {
    const int index = books->findData(osis);
    if (index >= 0) books->setCurrentIndex(index);
}

void HebrewWorkspace::loadBook() {
    const QSignalBlocker blocker(chapters);
    verses.clear();
    chapters->clear();
    for (const auto &book : hebrewBooks()) {
        if (book.osis != books->currentData().toString()) continue;
        verses = readHebrewBook(sourceDirectory + '/' + book.osis + ".xml", book);
        QSet<int> added;
        for (const auto &verse : verses) {
            if (added.contains(verse.chapter)) continue;
            added.insert(verse.chapter);
            chapters->addItem(QString("%1 %2 • OSHB").arg(book.title).arg(verse.chapter), verse.chapter);
        }
        break;
    }
    chapters->setEnabled(available());
    render();
}

void HebrewWorkspace::selectChapter(int chapter) {
    const int index = chapters->findData(chapter);
    if (index >= 0) chapters->setCurrentIndex(index);
}

void HebrewWorkspace::selectVerse(const QString &label)
{
    if (!label.isEmpty()) text->scrollToAnchor("verse-"+label);
}

void HebrewWorkspace::render() {
    displayed.clear();
    selectedStrong.clear();
    lookUp->setEnabled(false);
    detail->setText(available()
        ? "Select a source word to see OSHB tags. This view uses publisher tokens without bilingual word alignment."
        : "The selected source book is missing or did not pass integrity validation.");
    QString html;
    for (const auto &verse : verses) {
        if (verse.chapter != chapters->currentData().toInt()) continue;
        html += "<p dir='rtl'><a name='verse-" + verse.label.toHtmlEscaped() + "'></a><b>(" + verse.label.toHtmlEscaped() + ")</b> ";
        for (const auto &token : verse.tokens) {
            if (token.word) {
                displayed.insert(token.id,token);
                html += "<a href='token:" + token.id.toHtmlEscaped() +
                        "'>" + token.text.toHtmlEscaped() + "</a> ";
            } else html += token.text.toHtmlEscaped() + ' ';
        }
        html += "</p>";
    }
    text->setHtml(html);
    static_cast<ScriptureReader *>(text)->updateReadingMargins();
}
