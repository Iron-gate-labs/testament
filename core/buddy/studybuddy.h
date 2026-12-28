#pragma once

#include <QHash>
#include <QString>

enum class StudyEvent { Book, Chapter, Verse, Search, Module, Bookmark, Note, Connections, Atlas, Research };

enum class BuddyPose { Idle, Welcome, Read, Write, Think, Explain };

class StudyBuddy {
public:
    bool enabled = true;
    bool contextual = true;
    QString respond(StudyEvent event, const QString &context);
    static QString welcome();
    static BuddyPose poseForEvent(StudyEvent event);
    static BuddyPose poseForWorkspace(const QString &workspace);
    static QString modernWorkspaceHint(const QString &workspace);
    static QString workspaceHint(const QString &name);
private:
    QHash<StudyEvent, QString> lastContext;
};
