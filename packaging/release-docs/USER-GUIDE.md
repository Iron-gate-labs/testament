# Testament user guide

Testament 1.0.0-beta.6 is a local Bible study program. You can read and search installed Scripture without an internet connection. Mail, Fellowship, Browser and Downloads stay unused until you set them up.

## Getting started

1. Install Testament using `INSTALL.md`.
2. Run the dependency check if you installed a portable archive.
3. Start Testament.
4. The Living Monastery courtyard is the welcome screen. Use the top buttons to open Scriptures, Research, Study, Library and the other workspaces.

You do not need to create an account.

## Choosing a Bible translation

1. Open **Scriptures**.
2. Use the translation menu under the chapter title.
3. Choose a book from the library list, then a chapter.
4. Use **Previous**, **Next**, or **Go to reference**.

References such as `John 3:16`, `Jn 3:16`, `Genesis 1`, `Romans 8:28-39`, `1 Corinthians 13` and `Psalm 23` are accepted. An unknown reference is rejected without changing the current passage.

## Searching Scripture

Open **Research** or the Scripture **Search** tab. Enter a word or phrase. Results stay on this computer and use the installed translations.

## Commentary, dictionary and original languages

- **Commentary** opens Matthew Henry for the current passage when that resource is installed.
- **Dictionary** opens a dictionary that you have installed yourself. This package does not include one.
- **Lexicon** looks up Strong's numbers and Greek or Hebrew entries.
- **Hebrew Scripture** shows the Hebrew text with available annotations.

If a resource is not installed, Testament says so. It does not invent missing entries.

## Notes, highlights, bookmarks and journal

Open **Study**.

- Notes and bookmarks attach to a passage.
- Highlights mark verses.
- **Journal** is a private notebook. Entries stay on this computer. They are not uploaded and they are not sent to optional AI.

## Library

Open **Library** to browse installed resources, favourites and recently opened works.

To add a personal file, choose **Install**, then:

- **Import personal UTF-8 text…** for a `.txt` file
- **Import personal document…** for TXT, Markdown, HTML, EPUB or PDF

Testament stores a local UTF-8 reading copy. Scripts and remote content from HTML or EPUB files are not kept. Password-protected PDFs are not opened.

Only install resources you have the right to use.

## Atlas

Open **Atlas** to search biblical places. Each location keeps its source and certainty. Traditional or disputed identifications are not presented as settled facts. Historical map images that remain under licensing review are not included in this package.

## Fellowship

Fellowship is optional. Nothing connects until you choose a server and connect.

- **IRC** needs a server, nickname and usually TLS.
- **Usenet** needs a news server. Do not post during ordinary testing unless you intend to publish.
- **XMPP** needs an account on a server you choose.
- **Bulletin boards** use Telnet or SSH.

Testament does not ship private account details. It does not join public channels on first launch.

## Mail

Mail is optional. Add an account only if you want Testament to read or send mail. Passwords belong in the desktop keyring when you allow that. Gmail and Outlook OAuth need your own application registration; this beta does not claim those flows are complete.

HTML mail is shown without scripts. Remote images stay blocked unless you allow them.

## Browser

The Browser workspace is present in the enabled package. It uses the system Qt WebEngine. Certificate errors are not ignored by default. You can leave Browser unused; Scripture and study still work.

## Themes

Open **Settings**.

- **Ornate Cathedral** is the default.
- **Modern Cathedral** is the lighter charcoal-and-gold theme.
- Scriptorium and Midnight Abbey remain available.

You can turn off courtyard animation, companions and Study Buddy. Appearance changes do not delete notes or journals.

## Backup and restore

Open **Settings**, scroll to **Backup, restore and optional local AI**, and choose **Back up personal study data**. Restore from the same place, then restart Testament.

Passwords and keyring secrets are not included in the backup. See `BACKUP.md`.

## Troubleshooting

- If Testament does not start, run `testament-check-dependencies` from a portable package.
- If a translation or commentary is missing, check Library and the content notices. Held resources are not in the public package.
- If a network workspace fails, read the connection log. Do not disable TLS verification to force a connection.
- If the window looks crowded, enlarge it or switch to Modern Cathedral.

This beta has not been qualified against live public IRC, XMPP, NNTP or commercial mail providers.
