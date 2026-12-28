#include "studybuddy.h"

#include <QTextStream>

int main() {
    StudyBuddy buddy;
    QTextStream out(stdout);
    int failures = 0;
    auto check = [&](bool condition, const char *label) {
        out << (condition ? "PASS " : "FAIL ") << label << Qt::endl;
        failures += !condition;
    };
    check(buddy.respond(StudyEvent::Chapter, "John 3").contains("John 3"), "chapter rule uses explicit reference");
    check(buddy.respond(StudyEvent::Chapter, "John 3").isEmpty(), "deduplicate repeated event");
    check(buddy.respond(StudyEvent::Chapter, "John 4").contains("John 4"), "new chapter produces new tip");
    for (auto event : {StudyEvent::Book, StudyEvent::Verse, StudyEvent::Search, StudyEvent::Module,
                       StudyEvent::Bookmark, StudyEvent::Note, StudyEvent::Connections, StudyEvent::Atlas, StudyEvent::Research})
        check(!buddy.respond(event, "fixture").isEmpty(), "defined event has deterministic tip");
    buddy.contextual = false;
    check(buddy.respond(StudyEvent::Search, "faith").isEmpty(), "contextual tips can be turned off");
    buddy.contextual = true;
    buddy.enabled = false;
    check(buddy.respond(StudyEvent::Search, "faith").isEmpty(), "Study Buddy can be disabled");
    check(StudyBuddy::workspaceHint("Atlas").contains("certainty") &&
          StudyBuddy::workspaceHint("Bulletin Boards").contains("fingerprint") &&
          StudyBuddy::workspaceHint("unknown")==StudyBuddy::welcome(),"deterministic workspace guidance and fallback");
    check(StudyBuddy::poseForEvent(StudyEvent::Chapter) == BuddyPose::Read &&
          StudyBuddy::poseForEvent(StudyEvent::Note) == BuddyPose::Write &&
          StudyBuddy::poseForEvent(StudyEvent::Search) == BuddyPose::Think &&
          StudyBuddy::poseForEvent(StudyEvent::Atlas) == BuddyPose::Explain &&
          StudyBuddy::poseForWorkspace("Home") == BuddyPose::Welcome, "deterministic pose mapping");
    check(StudyBuddy::modernWorkspaceHint("Home").contains("Scripture reference") &&
          StudyBuddy::modernWorkspaceHint("Study").contains("Journal") &&
          StudyBuddy::modernWorkspaceHint("Study").contains("Research") &&
          StudyBuddy::modernWorkspaceHint("Fellowship").contains("Channels"),
          "Modern contextual guidance follows implemented controls");
    return failures ? 1 : 0;
}
