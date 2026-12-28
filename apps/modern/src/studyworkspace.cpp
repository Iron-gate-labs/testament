#include <QTabBar>
#include <QListView>
#include "studyworkspace.h"
#include <QCheckBox>

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QMenu>
#include <QSignalBlocker>

StudyWorkspace::StudyWorkspace(PersonalStore &data, QWidget *parent)
    : QWidget(parent), store(data) {
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *filterRow = new QHBoxLayout;
    kind = new QComboBox;
    kind->addItem("Bookmarks", "bookmark");
    kind->addItem("Favorites", "favorite");
    kind->addItem("Highlights", "highlight");
    kind->addItem("Notes", "note");
    kind->addItem("Collections", "collection");
    kind->addItem("Research references", "research");
    kind->addItem("Recently studied", "history");
    kind->addItem("Journal", "journal");
    collection = new QComboBox;
    search = new QLineEdit;
    search->setPlaceholderText("Search notes");
    tag = new QLineEdit;
    tag->setPlaceholderText("Exact tag");
    auto *tabs=new QTabBar;
    tabs->setAccessibleName("Study sections");
    for (const auto &title : {"Notes","Bookmarks","Journal","Research"}) tabs->addTab(title);
    layout->addWidget(tabs);
    const auto categoriesFor=[](int section) {
        switch (section) {
        case 0: return QStringList{"note"};
        case 1: return QStringList{"bookmark","favorite","highlight","history"};
        case 2: return QStringList{"journal"};
        default: return QStringList{"research","collection"};
        }
    };
    connect(tabs,&QTabBar::currentChanged,this,[=,this](int section) {
        const auto keys=categoriesFor(section);
        if (!keys.contains(kind->currentData().toString())) kind->setCurrentIndex(kind->findData(keys.first()));
        for (int row=0;row<kind->count();++row)
            static_cast<QListView *>(kind->view())->setRowHidden(row,!keys.contains(kind->itemData(row).toString()));
        kind->setVisible(keys.size()>1);
    });
    connect(kind,&QComboBox::currentIndexChanged,this,[=,this] {
        for (int i=0;i<tabs->count();++i)
            if (categoriesFor(i).contains(kind->currentData().toString())) tabs->setCurrentIndex(i);
    });
    tabs->setCurrentIndex(1);
    filterRow->addWidget(kind);
    filterRow->addWidget(collection, 1);
    filterRow->addWidget(search, 1);
    filterRow->addWidget(tag, 1);
    layout->addLayout(filterRow);
    status = new QLabel;
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    layout->addWidget(status);
    list = new QListWidget;
    list->setAccessibleName("Saved Study entries");
    layout->addWidget(list, 2);
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(list, &QWidget::customContextMenuRequested, this, [this](const QPoint &position) {
        if (auto *item = list->itemAt(position)) list->setCurrentItem(item);
        const auto id = collection->isVisible() ? collection->currentData().toLongLong() : 0;
        const int row = list->currentRow();
        const auto entry = entries.value(row);
        const bool reference = row >= 0 && row < research.size();
        const auto selected = research.value(row);
        QMenu menu;
        QAction *view = nullptr, *rename = nullptr, *drop = nullptr, *remove = nullptr, *move = nullptr;
        if (id > 0) {
            view = menu.addAction("Open collection");
            rename = menu.addAction("Rename collection…");
            drop = menu.addAction("Remove collection…");
            if (reference) remove = menu.addAction("Remove selected research reference…");
        }
        if (entry.id > 0) {
            remove = menu.addAction("Remove selected Study entry…");
            if (entry.kind == "collection") move = menu.addAction("Move passage to another collection…");
        }
        if (menu.isEmpty()) return;
        const auto *choice = menu.exec(list->viewport()->mapToGlobal(position));
        if (!choice) return;
        if (choice == view && openStudyItem) openStudyItem(id,false);
        if (choice == rename) {
            bool ok;
            const auto name = QInputDialog::getText(this,"Rename collection","Name",
                QLineEdit::Normal,collection->currentText(),&ok);
            if (ok && !store.renameCollection(id,name)) QMessageBox::warning(this,"Collection",store.error());
        }
        if (choice == drop) {
            const auto contents = store.entries("collection", {}, {}, id).size() + store.research(id).size();
            if (!contents) {
                if (QMessageBox::question(this,"Remove collection","Remove this empty collection?",
                        QMessageBox::Yes | QMessageBox::No,QMessageBox::No) == QMessageBox::Yes &&
                    !store.removeEmptyCollection(id)) QMessageBox::warning(this,"Collection",store.error());
            } else if (QMessageBox::question(this,"Remove collection",
                    QString("This collection holds %1 saved item(s). Move them to another collection and then "
                            "remove this one? Nothing is deleted.").arg(contents),
                    QMessageBox::Yes | QMessageBox::No,QMessageBox::No) == QMessageBox::Yes) {
                const auto destination = chooseCollection(id);
                if (destination && !store.mergeCollection(id,destination))
                    QMessageBox::warning(this,"Remove collection",store.error());
            }
        }
        if (choice == move) {
            const auto destination = chooseCollection(entry.collection);
            if (destination && !store.moveCollectionEntry(entry.id,destination))
                QMessageBox::warning(this,"Move passage",store.error());
        }
        if (choice == remove && QMessageBox::question(this,"Remove Study entry","Remove this saved item?",
                QMessageBox::Yes | QMessageBox::No,QMessageBox::No) == QMessageBox::Yes) {
            const bool removed = reference ? store.removeResearch(id,selected.kind,selected.id) :
                                             store.removeEntry(entry.id,entry.kind);
            if (!removed) QMessageBox::warning(this,"Study",store.error());
            if (removed && !reference && noteSaved) noteSaved(entry.passage);
        }
        refresh();
    });
    collection->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(collection,&QWidget::customContextMenuRequested,this,[this](const QPoint &point) {
        QMetaObject::invokeMethod(list,"customContextMenuRequested",
            Q_ARG(QPoint,list->viewport()->mapFromGlobal(collection->mapToGlobal(point))));
    });
    detail = new QPlainTextEdit;
    detail->setReadOnly(true);
    layout->addWidget(detail, 1);

    auto *actions = new QHBoxLayout;
    auto *jump = new QPushButton("Open passage");
    edit = new QPushButton("Edit note");
    auto *create = new QPushButton("New collection");
    journal = new QPushButton("New journal entry");
    journal->setObjectName("newJournalEntry");
    journal->setVisible(false);
    auto *exportButton = new QPushButton("Export current view…");
    for (auto *button : {jump, edit, create, journal, exportButton}) actions->addWidget(button);
    includeText = new QCheckBox("Include Scripture text");
    includeText->setToolTip("Add the saved passage text, including cross-chapter ranges, to the exported file.");
    actions->addWidget(includeText);
    layout->addLayout(actions);

    connect(kind, &QComboBox::currentIndexChanged, this, [this] { filter(); });
    connect(collection, &QComboBox::currentIndexChanged, this, [this] { filter(); });
    connect(search, &QLineEdit::textChanged, this, [this] { filter(); });
    connect(tag, &QLineEdit::textChanged, this, [this] { filter(); });
    connect(list, &QListWidget::currentRowChanged, this, [this, jump](int row) {
        const bool selected = row >= 0 && row < entries.size();
        jump->setEnabled(selected || (row >= 0 && row < research.size()));
        jump->setText(research.isEmpty() ? "Open passage" : "Open research");
        edit->setEnabled(selected && (entries.at(row).kind == "note" || entries.at(row).kind == "journal"));
        if (row >= 0 && row < research.size()) {
            const auto &item = research.at(row);
            detail->setPlainText(item.title + "\n" + item.kind + " • " + item.id + "\n" + item.source);
            return;
        }
        if (!selected) { detail->clear(); return; }
        const auto &entry = entries.at(row);
        QString text = (entry.kind == "journal" ? QString("Private journal • ") : QString{})
                       + citation(entry.passage) + "\n" + entry.content +
                       (entry.tags.isEmpty() ? QString{} : "\nTags • " + entry.tags.join(", "));
        if (entry.kind == "journal")
            text += "\n\nThis journal stays on this computer. It is never uploaded or sent to AI automatically.";
        if (passageText && entry.kind != "history") {
            const auto scripture = passageText(entry.passage);
            if (!scripture.isEmpty()) text += "\n\n" + scripture;
        }
        detail->setPlainText(text);
    });
    auto open = [this] {
        const int row = list->currentRow();
        if (openResearch && row >= 0 && row < research.size()) openResearch(research.at(row));
        else if (openPassage && row >= 0 && row < entries.size()) openPassage(entries.at(row).passage);
    };
    connect(jump, &QPushButton::clicked, this, open);
    connect(list, &QListWidget::itemActivated, this, open);
    connect(edit, &QPushButton::clicked, this, [this] {
        const int row = list->currentRow();
        if (row >= 0 && row < entries.size()) {
            if (openStudyItem) openStudyItem(entries.at(row).id, true);
            else editEntry(entries.at(row));
        }
    });
    connect(create, &QPushButton::clicked, this, [this] {
        bool ok;
        const auto name = QInputDialog::getText(this, "New collection", "Collection name",
                                               QLineEdit::Normal, {}, &ok);
        if (!ok) return;
        if (store.createCollection(name)) refresh();
        else QMessageBox::warning(this, "Collection", store.error());
    });
    connect(journal, &QPushButton::clicked, this, [this] { newJournalEntry(); });
    connect(exportButton, &QPushButton::clicked, this, &StudyWorkspace::exportNotes);
    jump->setEnabled(false);
    edit->setEnabled(false);
}

void StudyWorkspace::refresh() {
    QSignalBlocker blocker(collection);
    const auto previous = collection->currentData();
    collection->clear();
    collection->addItem("All collections", 0);
    for (const auto &item : store.collections()) collection->addItem(item.second, item.first);
    collection->setCurrentIndex(qMax(0, collection->findData(previous)));
    filter();
}

void StudyWorkspace::filter() {
    const auto type = kind->currentData().toString();
    search->setPlaceholderText(type == "research" ? "Filter research references" :
                               type == "journal" ? "Search journal" : "Search notes");
    search->setVisible(type == "note" || type == "research" || type == "journal");
    tag->setVisible(type == "note" || type == "journal");
    collection->setVisible(type == "collection" || type == "research");
    if (journal) journal->setVisible(type == "journal");
    list->clear();
    research.clear();
    if (type == "research") {
        entries.clear();
        research = store.research(collection->currentData().toLongLong());
        const auto needle = search->text().trimmed();
        research.removeIf([&](const auto &item) {
            return !needle.isEmpty() && !item.title.contains(needle,Qt::CaseInsensitive) &&
                   !item.source.contains(needle,Qt::CaseInsensitive);
        });
        status->setText(!store.ready() ? "Personal database unavailable." :
                        research.isEmpty() ? "No saved research references." : QString("%1 references").arg(research.size()));
        for (const auto &item : research) list->addItem(item.title);
        if (list->count()) list->setCurrentRow(0);
        return;
    }
    entries = store.entries(type, (type == "note" || type == "journal") ? search->text() : QString{},
                            (type == "note" || type == "journal") ? tag->text().trimmed() : QString{},
                            type == "collection" ? collection->currentData().toLongLong() : 0);
    if (!store.ready()) {
        status->setText("Personal database unavailable. " + store.error());
        return;
    }
    status->setText(entries.isEmpty()
                    ? (type == "journal" ? "No journal entries yet. Journal writing stays private on this computer."
                                         : "No matching study entries.")
                    : QString("%1 entries").arg(entries.size()));
    for (const auto &entry : entries) {
        if (entry.kind == "journal") {
            const auto preview = entry.content.simplified().left(72);
            list->addItem((entry.modified.isEmpty() ? QString{} : entry.modified + " • ") + preview);
        } else list->addItem(citation(entry.passage));
    }
    if (!entries.isEmpty()) list->setCurrentRow(0);
}

void StudyWorkspace::editNote(const StudyPassage &passage) {
    for (const auto &entry : store.entries("note")) {
        const auto &p = entry.passage;
        if (p.translation == passage.translation && p.book == passage.book && p.chapter == passage.chapter
            && p.firstVerse == passage.firstVerse && p.lastVerse == passage.lastVerse
            && p.endChapter == (passage.endChapter ? passage.endChapter : passage.chapter)) {
            editEntry(entry);
            return;
        }
    }
    editEntry({0, "note", passage, {}});
}

void StudyWorkspace::newJournalEntry() {
    StudyPassage passage = currentPassage ? currentPassage() : StudyPassage{"journal", "GEN", 1, {}, {}};
    if (passage.translation.isEmpty() || passage.book.isEmpty() || passage.chapter <= 0)
        passage = {"journal", "GEN", 1, {}, {}};
    kind->setCurrentIndex(kind->findData("journal"));
    editEntry({0, "journal", passage, {}, 0, {}, {}, {"journal"}});
}

void StudyWorkspace::editEntry(StudyEntry entry) {
    QDialog dialog(this);
    dialog.setWindowTitle(entry.kind == "journal" ? "Private journal entry" : "Personal note");
    auto *form = new QFormLayout(&dialog);
    auto *reference = new QLabel(citation(entry.passage));
    reference->setTextFormat(Qt::PlainText);
    form->addRow(reference);
    auto *text = new QPlainTextEdit(entry.content);
    auto *tags = new QLineEdit(entry.tags.join(", "));
    form->addRow(entry.kind == "journal" ? "Journal" : "Note", text);
    form->addRow("Tags (comma separated)", tags);
    if (entry.kind == "journal") {
        auto *privacy = new QLabel("Journal entries stay on this computer. They are not uploaded and are not sent to AI unless you copy them yourself.");
        privacy->setWordWrap(true);
        form->addRow(privacy);
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        entry.content = text->toPlainText();
        entry.tags = tags->text().split(',', Qt::SkipEmptyParts);
        if (store.save(entry)) dialog.accept();
        else QMessageBox::warning(&dialog, "Save note", store.error());
    });
    if (dialog.exec() == QDialog::Accepted) {
        filter();
        if (noteSaved) noteSaved(entry.passage);
    }
}

void StudyWorkspace::addToCollection(const StudyPassage &passage, const QString &content,
                                     const QString &connectionKey) {
    const auto id = chooseCollection();
    if (id && !store.save({0, "collection", passage, content, id, {}, {}, {}, connectionKey}))
        QMessageBox::warning(this, "Study collections", store.error());
}

void StudyWorkspace::addResearch(const ResearchReference &reference) {
    const auto id = chooseCollection();
    if (id && !store.saveResearch(id, reference)) QMessageBox::warning(this, "Study collections", store.error());
}

qint64 StudyWorkspace::chooseCollection(qint64 excluded) {
    auto choices = store.collections();
    choices.removeIf([excluded](const auto &item) { return excluded && item.first == excluded; });
    if (choices.isEmpty()) {
        QMessageBox::information(this, "Study collections", excluded ? QString("Create another collection in Study first.")
                                                                      : QString("Create a collection in Study first."));
        return 0;
    }
    QStringList labels;
    for (const auto &item : choices) labels.append(item.second);
    bool ok;
    const auto choice = QInputDialog::getItem(this, "Add to collection", "Collection", labels, 0, false, &ok);
    return ok ? choices.value(labels.indexOf(choice)).first : 0;
}

void StudyWorkspace::exportNotes() {
    const bool references = kind->currentData().toString() == "research";
    QString output;
    if (references) {
        for (const auto &item : research)
            output += item.title + "\n" + item.kind + " • " + item.id + "\n" + item.source + "\n\n";
    } else for (const auto &entry : entries) {
        output += citation(entry.passage) + '\n';
        if (includeText->isChecked() && passageText) {
            const auto scripture = passageText(entry.passage);
            if (!scripture.isEmpty()) output += scripture + '\n';
        }
        if (!entry.content.isEmpty()) output += entry.content + '\n';
        if (!entry.tags.isEmpty()) output += "Tags • " + entry.tags.join(", ") + '\n';
        output += '\n';
    }
    if (output.isEmpty()) {
        QMessageBox::information(this, "Export Study text",
            !store.ready() ? "The personal database is unavailable." :
            "There are no matching entries to export from the current view.");
        return;
    }
    const auto path = QFileDialog::getSaveFileName(this, "Export Study text",
                                                  references ? "testament-references.txt" : "testament-" + kind->currentData().toString() + ".txt",
                                                  "UTF-8 text (*.txt)");
    if (path.isEmpty()) return;
    QSaveFile file(path);
    const auto bytes = output.toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        QMessageBox::warning(this, "Export Study text", file.errorString());
}

bool StudyWorkspace::showCollection(qint64 id) {
    const int index = collection->findData(id);
    if (index < 0) return false;
    kind->setCurrentIndex(kind->findData("collection"));
    collection->setCurrentIndex(index);
    return true;
}

bool StudyWorkspace::openNote(qint64 id) {
    const auto notes = store.entries("note");
    for (const auto &note : notes) {
        if (note.id != id) continue;
        kind->setCurrentIndex(kind->findData("note"));
        editEntry(note);
        return true;
    }
    return false;
}
