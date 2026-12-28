#include "lexiconworkspace.h"
#include "lexicon.h"
#include "reviewedcollections.h"

#include <QComboBox>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <memory>

LexiconWorkspace::LexiconWorkspace(const QString &database, QWidget *parent) : QWidget(parent) {
    auto *layout = new QGridLayout(this);
    auto *input = new QLineEdit;
    input->setMaxLength(128);
    input->setAccessibleName("Lexicon search");
    input->setPlaceholderText("Strong’s number, lemma, transliteration or definition");
    auto *language = new QComboBox;
    language->addItem("All languages", "");
    for (const auto &name : {"Hebrew", "Aramaic", "Greek", "Proper name"}) language->addItem(name, name);
    auto *lookup = new QPushButton("Look up");
    auto *status = new QLabel("Enter a Strong’s number or search a lexical term.");
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    auto *entries = new QListWidget;
    entries->setAccessibleName("Lexicon entries");
    auto *lemma = new QLabel;
    lemma->setTextFormat(Qt::PlainText);
    lemma->setFont(QFont("serif", 20));
    lemma->setAlignment(Qt::AlignHCenter);
    lemma->setAccessibleName("Original script");
    auto *detail = new QPlainTextEdit;
    detail->setReadOnly(true);
    layout->addWidget(input, 0, 0, 1, 2);
    layout->addWidget(language, 0, 2);
    layout->addWidget(lookup, 0, 3);
    layout->addWidget(status, 1, 0, 1, 4);
    layout->addWidget(entries, 2, 0, 2, 1);
    layout->addWidget(lemma, 2, 1, 1, 3);
    layout->addWidget(detail, 3, 1, 1, 3);
    auto *save = new QPushButton("Save entry to Study");
    save->setEnabled(false);
    layout->addWidget(save, 4, 2, 1, 2);
    layout->setColumnStretch(1, 2);
    layout->setColumnStretch(2, 1);
    layout->setRowStretch(3, 1);

    const auto result = std::make_shared<LexiconResults>();
    const bool allowManaged = qEnvironmentVariableIsEmpty("TESTAMENT_LEXICON_DATASET");
    auto refresh = [=] {
        entries->clear();
        const auto managed = allowManaged ? managedCollectionPath("step-greek") : QString{};
        *result = findLexicalEntries(managed.isEmpty() ? database : managed, input->text(), language->currentData().toString());
        status->setText(result->error.isEmpty() ? QString("%1 entries shown • dictionary source text").arg(result->entries.size())
                                               : result->error);
        for (const auto &entry : result->entries)
            entries->addItem(entry.id + "  " + entry.lemma + "  " + entry.transliteration);
        if (entries->count()) entries->setCurrentRow(0);
    };
    searchEntries=[=](const QString &term,const QString &scope) {
        const QSignalBlocker blocker(language);
        language->setCurrentIndex(qMax(0,language->findData(scope)));
        input->setText(term);
        refresh();
    };
    openEntry = [=](const QString &id) {
        language->setCurrentIndex(0);
        input->setText(id);
        refresh();
        return !result->entries.isEmpty() && result->entries.first().id == id;
    };
    connect(input, &QLineEdit::returnPressed, this, refresh);
    connect(lookup, &QPushButton::clicked, this, refresh);
    connect(language, &QComboBox::currentIndexChanged, this, refresh);
    connect(entries, &QListWidget::currentRowChanged, this, [=](int row) {
        save->setEnabled(row >= 0 && row < result->entries.size());
        if (row < 0 || row >= result->entries.size()) {
            lemma->clear();
            detail->clear();
            return;
        }
        const auto &entry = result->entries.at(row);
        lemma->setLayoutDirection(entry.language == "Greek" ? Qt::LeftToRight : Qt::RightToLeft);
        lemma->setText(entry.lemma);
        detail->setPlainText(entry.id + " • " + entry.language + "\n" + entry.transliteration +
            (entry.morphology.isEmpty() ? QString{} : "\nSource part of speech • " + entry.morphology) +
            "\n\nDictionary definition\n" + (entry.definition.isEmpty() ? "No definition supplied." : entry.definition) +
            "\n\nDerivation\n" + entry.derivation + "\n\nPublisher usage gloss\n" + entry.gloss +
            "\n\n" + entry.attribution + "\n" + entry.license + "\n" + entry.url +
            "\nRevision • " + entry.version + "\n\nEdition-specific Scripture occurrences are unqualified.");
    });
    connect(save, &QPushButton::clicked, this, [=] {
        const auto row = entries->currentRow();
        if (row < 0 || row >= result->entries.size() || !saveResearch) return;
        const auto &entry = result->entries.at(row);
        saveResearch({"Lexicon", entry.id, entry.id + " " + entry.lemma,
                      entry.attribution + "\n" + entry.version + "\n" + entry.license + "\n" + entry.url});
    });
}
