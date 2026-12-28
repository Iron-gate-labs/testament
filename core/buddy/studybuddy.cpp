#include "studybuddy.h"

QString StudyBuddy::welcome() {
    return "Study Buddy shows local study actions as you browse. Manage contextual tips in Settings.";
}

QString StudyBuddy::respond(StudyEvent event, const QString &context) {
    if (!enabled || !contextual || (lastContext.contains(event) && lastContext.value(event) == context)) return {};
    lastContext.insert(event, context);
    switch (event) {
    case StudyEvent::Book: return "Opened " + context + ". Expand a book in the Scripture tree to choose a chapter.";
    case StudyEvent::Chapter: return "Reading " + context + ". Turn on Parallel Reading in Scriptures to compare installed translations.";
    case StudyEvent::Verse: return context + "\nUse the verse menu to bookmark it, add a note, or open Connections.";
    case StudyEvent::Search: return "Search complete. Open a result's reference to jump to that verse.";
    case StudyEvent::Module: return "Module installed. Select it in Library to inspect its source and license.";
    case StudyEvent::Bookmark: return "Bookmark saved. Find it in Study under Bookmarks.";
    case StudyEvent::Note: return "Personal note saved. Find it in Study under Notes.";
    case StudyEvent::Connections: return "Connection details show attribution and review status. Personal links are labeled as interpretations.";
    case StudyEvent::Research: return "Opened a local research reference. Use Back to return to the previous passage or workspace.";
    case StudyEvent::Atlas: return "Atlas place records include source attribution and location certainty.";
    }
    return {};
}

QString StudyBuddy::workspaceHint(const QString &name) {
    static const QHash<QString,QString> tips{
        {"Scriptures","Use the verse menu for study actions. Parallel Reading compares installed editions."},
        {"Search","Filter by edition, testament, or book, then open a result in Scriptures."},
        {"Connections","Toggle Graph to expand a related passage. Publisher votes can filter general cross-references without classifying their meaning."},
        {"Atlas","Choose a journey or search for places. Genesis stops open the exact WEB evidence. Check each stop’s location certainty before using its map point."},
        {"Lexicon","Search by lemma or Strong’s number. Entries display their source."},
        {"Genealogies","Select a genealogy account and follow its own relationships. Inspect the source passage before comparing names."},
        {"Chronicles","Switch to Timeline for relative narrative order. Select an event to inspect its evidence."},
        {"Downloads","Use Add transfer in Queue, then start it explicitly. Use Sources to inspect repositories. Review the staged file and its checksum before import."},
        {"Library","Use Discover for reviewed catalogs, Collections for packs, and Updates for newer versions. Queue a download explicitly, review its license and approve installation. Installed Scripture becomes available in the translation selectors. Search installed text from Library."},
        {"Study","Use the Study tabs to find notes, bookmarks, recent reading and collections. Saved references return to their source workspaces."},
        {"Gallery","Inspect artwork attribution before using it in a study collection."},
        {"Media","Use Audio and Video to register local recordings. Podcasts refresh on request and send selected enclosures to Downloads. Playlists keep file references. Playback requires working libVLC plugins."},
        {"Fellowship","Choose a protocol tab and select a destination. In IRC, use Join for the selected channel. In Usenet, suggested groups are available alongside local subscriptions. Open a saved newsgroup offline, or connect explicitly to refresh. Choose an attachment or queue a streamed article. Downloads can also preview multiple NZB files. Start each acquisition explicitly."},
        {"Bulletin Boards","Choose a board from Terminal. Directory lists shared destinations and their review status. Verify an SSH host fingerprint with the operator before accepting it. Telnet is unencrypted."},
        {"Commentary","Select an edition and review its attribution. Commentary is interpretation."},
        {"Dictionary","Search the historical dictionary and review the publisher citations."}
    };
    return tips.value(name,welcome());
}

BuddyPose StudyBuddy::poseForEvent(StudyEvent event) {
    switch (event) {
    case StudyEvent::Book:
    case StudyEvent::Chapter:
        return BuddyPose::Read;
    case StudyEvent::Bookmark:
    case StudyEvent::Note:
        return BuddyPose::Write;
    case StudyEvent::Search:
    case StudyEvent::Research:
        return BuddyPose::Think;
    default:
        return BuddyPose::Explain;
    }
}

BuddyPose StudyBuddy::poseForWorkspace(const QString &workspace) {
    if (workspace == "Home") return BuddyPose::Welcome;
    if (workspace == "Scriptures" || workspace == "Hebrew Scripture") return BuddyPose::Read;
    if (workspace == "Study") return BuddyPose::Write;
    if (workspace == "Search" || workspace == "Lexicon") return BuddyPose::Think;
    return BuddyPose::Explain;
}

QString StudyBuddy::modernWorkspaceHint(const QString &workspace) {
    static const QHash<QString, QString> tips{
        {"Home", "Select the Scripture reference to read its chapter, or use the refresh button for another excerpt."},
        {"Study", "Open Notes, Bookmarks, Journal or Research. Use the collection selector to filter saved items."},
        {"Library", "Use Discover to browse reviewed catalogs. Inspect an installed title for its source and license."},
        {"Atlas", "Choose a journey or search for a place. Read the source and location certainty in the place details."},
        {"Media", "Register a local recording in Audio or Video. Podcasts refresh only when requested."},
        {"Fellowship", "Select a protocol tab and a destination. In IRC, the Channels selector lists suggested channels for the chosen network."},
        {"Hebrew Scripture", "Choose a book and chapter. Select an annotated word to inspect its details."},
        {"Settings", "Enable Study Buddy and control contextual tips here. Use Menu to show the panel again after hiding it."}
    };
    const auto found = tips.constFind(workspace);
    return found == tips.cend() ? workspaceHint(workspace) : found.value();
}
