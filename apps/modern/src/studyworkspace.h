#pragma once

#include "personalstore.h"
#include <QWidget>
#include <functional>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QCheckBox;

class StudyWorkspace : public QWidget {
public:
    StudyWorkspace(PersonalStore &store, QWidget *parent);
    void refresh();
    bool showCollection(qint64 id);
    bool openNote(qint64 id);
    std::function<void(qint64, bool)> openStudyItem;
    void addResearch(const ResearchReference &reference);
    void editNote(const StudyPassage &passage);
    void addToCollection(const StudyPassage &passage, const QString &content = {},
                         const QString &connectionKey = {});
    std::function<void(const StudyPassage &)> openPassage;
    std::function<void(const ResearchReference &)> openResearch;
    std::function<void(const StudyPassage &)> noteSaved;
    std::function<StudyPassage()> currentPassage;
    std::function<QString(const StudyPassage &)> citation;
    // Returns the stored passage's Scripture text, or an availability explanation.
    std::function<QString(const StudyPassage &)> passageText;

private:
    PersonalStore &store;
    QComboBox *kind, *collection;
    QLineEdit *search, *tag;
    QListWidget *list;
    QLabel *status;
    QPlainTextEdit *detail;
    QPushButton *edit;
    QPushButton *journal = nullptr;
    QCheckBox *includeText = nullptr;
    QList<StudyEntry> entries;
    QList<ResearchReference> research;
    qint64 chooseCollection(qint64 excluded = 0);
    void filter();
    void editEntry(StudyEntry entry);
    void newJournalEntry();
    void exportNotes();
};
