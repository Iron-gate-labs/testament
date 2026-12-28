#include "connectionsworkspace.h"

#include <QDialog>
#include <QFormLayout>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>

ConnectionsWorkspace::ConnectionsWorkspace(ScriptureEngine &scripture, const QString &path, QWidget *parent)
    : QWidget(parent), engine(scripture) {
    store.open(path);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    heading = new QLabel;
    status = new QLabel;
    for (auto *label : {heading, status}) {
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        layout->addWidget(label);
    }
    list = new QListWidget;
    list->setAccessibleName("Related passages");
    layout->addWidget(list, 2);
    auto *explain = new QPushButton("Show connection details");
    explain->setCheckable(true);
    layout->addWidget(explain);
    details = new QPlainTextEdit;
    details->setReadOnly(true);
    details->hide();
    layout->addWidget(details, 1);
    connect(explain, &QPushButton::toggled, details, &QWidget::setVisible);
    auto *actions = new QHBoxLayout;
    add = new QPushButton("Add personal connection");
    open = new QPushButton("Open related passage");
    compare = new QPushButton("Compare passages");
    for (auto *action : {add, open, compare}) actions->addWidget(action);
    layout->addLayout(actions);
    save = new QPushButton("Save connection to collection");
    layout->addWidget(save);
    connect(save, &QPushButton::clicked, this, [this] {
        const auto row = list->currentRow();
        if (row >= 0 && row < related.size() && saveConnection) saveConnection(related.at(row));
    });
    connect(add, &QPushButton::clicked, this, &ConnectionsWorkspace::create);
    connect(open, &QPushButton::clicked, this, [this] {
        const int row = list->currentRow();
        if (row >= 0 && row < related.size() && openPassage) openPassage(related.at(row).target);
    });
    connect(compare, &QPushButton::clicked, this, &ConnectionsWorkspace::comparePassages);
    connect(list, &QListWidget::currentRowChanged, this, [this](int row) {
        const bool selected = row >= 0 && row < related.size();
        open->setEnabled(selected);
        compare->setEnabled(selected);
        save->setEnabled(selected);
        if (!selected) { details->clear(); return; }
        const auto &entry = related.at(row);
        details->setPlainText(entry.category + "\n" + entry.attribution + "\n" + entry.verification +
            (entry.datasetVersion.isEmpty() ? QString{} : "\nDataset • " + entry.datasetVersion) +
            "\nLicense • " + entry.license +
            (entry.evidence.isEmpty() ? QString{} : "\n\nEvidence\n" + entry.evidence) +
            (entry.editorialNotes.isEmpty() ? QString{} : "\n\nNotes\n" + entry.editorialNotes));
    });
}

void ConnectionsWorkspace::setPassage(const StudyPassage &passage) {
    source = passage;
    refresh();
}

void ConnectionsWorkspace::refresh() {
    list->clear();
    details->clear();
    open->setEnabled(false);
    compare->setEnabled(false);
    save->setEnabled(false);
    heading->setText(source.chapter > 0 ? citation(source) : "Open Scripture to select a passage.");
    related = store.related(source);
    if (!store.ready()) status->setText("Connections database unavailable. " + store.error());
    else if (related.isEmpty()) status->setText("No connections for this passage. No sourced dataset is installed.");
    else status->setText(QString("%1 connections").arg(related.size()));
    add->setEnabled(store.ready() && source.chapter > 0);
    for (const auto &entry : related)
        list->addItem(citation(entry.target) + "\n" + entry.category);
    if (!related.isEmpty()) list->setCurrentRow(0);
}

void ConnectionsWorkspace::create() {
    QDialog dialog(this);
    dialog.setWindowTitle("Add personal connection");
    auto *form = new QFormLayout(&dialog);
    auto *target = new QLineEdit;
    target->setMaxLength(256);
    target->setPlaceholderText("For example, Rom 8:28–39");
    auto *notes = new QPlainTextEdit;
    form->addRow("Related passage", target);
    form->addRow("Personal explanation", notes);
    auto *actions = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    form->addRow(actions);
    connect(actions, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(actions, &QDialogButtonBox::accepted, &dialog, [&] {
        const auto parsed = engine.reference(target->text());
        const auto available = engine.passage(source.translation, parsed);
        if (!parsed.chapter || !available.error.isEmpty()) {
            QMessageBox::warning(&dialog, "Related passage", parsed.problem.isEmpty()
                ? (available.error.isEmpty() ? QString("Enter a passage present in the current translation.")
                                             : available.error) : parsed.problem);
            return;
        }
        if (store.addPersonal(source, studyPassage(source.translation, parsed), notes->toPlainText())) dialog.accept();
        else QMessageBox::warning(&dialog, "Save connection", store.error());
    });
    if (dialog.exec() == QDialog::Accepted) refresh();
}

void ConnectionsWorkspace::comparePassages() {
    const int row = list->currentRow();
    if (row < 0 || row >= related.size()) return;
    const auto connection = related.at(row);
    QDialog dialog(this);
    dialog.setWindowTitle("Compare connected passages");
    auto *layout = new QHBoxLayout(&dialog);
    for (const auto &passage : {connection.source, connection.target}) {
        auto *panel = new QPlainTextEdit(citation(passage) + "\n\n" + text(passage));
        panel->setReadOnly(true);
        panel->setObjectName("studyPaper");
        layout->addWidget(panel);
    }
    dialog.resize(680, 450);
    dialog.exec();
}

QString ConnectionsWorkspace::text(const StudyPassage &p) {
    const auto passage = engine.passage(p.translation, scriptureReference(p));
    if (!passage.error.isEmpty()) return "Passage unavailable. " + passage.error;
    QStringList paragraphs;
    int chapter = p.chapter;
    for (const auto &verse : passage.verses) {
        paragraphs.append((verse.chapter != chapter ? QString::number(verse.chapter) + ':' : QString{}) +
                          verse.label + "  " + verse.text);
        chapter = verse.chapter;
    }
    return paragraphs.join("\n\n");
}
