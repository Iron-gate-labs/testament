# Changelog

## 1.0.0-beta.6 — 2026-12-28

- Word and phrase searches are fast again on Debian 13. Its older SQLite needed up to several seconds for some searches.
- The Debian and Arch packages now require the SVG and media plugins that Testament uses, and Debian package files belong to root.
- The bundled network directory no longer includes entries that were on hold and could not be connected.
- The reading paper and the Modern Mail icon are redrawn by a script in the source tree.
- Artwork, content and library notices are complete, and each package names its maintainer.
- Every database in the packages can be rebuilt from the published source archive with `tools/content/build-content.py`.

## 1.0.0-beta.5 — 2026-12-27

- Installed Linux packages now load Scripture and study resources from the package, and keep personal study data in the user profile.
- XMPP room discovery works with both the current QXmpp API and the QXmpp 1.10 API shipped by Debian 13.
- Torrent support can build against libtorrent-rasterbar 2.0 as well as 2.1.

## 1.0.0-beta.4 — 2026-12-27

- Ornate Cathedral chrome now covers the study workspaces, with readable illuminated titles.
- Living Monastery draws a courtyard foreground and shows David with a lyre.
- Fellowship adds XMPP room discovery, occupants and topics; Usenet overview paging; and IMAP IDLE with a polling fallback.
- Library keeps UTF-8 reading copies and adds formatted Markdown, HTML, EPUB and PDF viewing.
- PAR2 recovery reports when `par2` is missing and looks beside the application or at `TESTAMENT_PAR2`.

## 1.0.0-beta.3 — 2026-12-27

- Cross-references open the related verse, search follows combined publisher labels, and reading history can be removed.
- Scripture reading mode and full screen hide the study chrome.
- Held bundled dictionaries stay closed unless a managed collection is installed.
- IRC applies CASEMAPPING, channel keys, a persisted ignore list, and session-only authenticated reconnect.

## 1.0.0-beta.2 — 2026-12-27

- Ornate Cathedral is the default theme. Modern Cathedral remains available.
- Common Scripture abbreviations such as `Jn 3:16` are accepted.
- Settings can back up and restore personal study data. Secrets are excluded.
- Optional local AI study assistance can be enabled against a local endpoint. Generated text is labeled as AI, not Scripture.
- Study Journal is a private journal stored in the personal database.
- Library can import personal TXT, Markdown, HTML, EPUB and PDF files as local UTF-8 reading copies.
- Browser start page follows Cathedral parchment colours.

## 1.0 Beta

First complete version: Scriptures, research, Library, Atlas, Fellowship, Mail, Browser and Living Monastery.
