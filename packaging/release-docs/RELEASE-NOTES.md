# Testament 1.0.0-beta.6 — release notes

Testament is a local-first Bible reading and study environment for the Linux desktop. Everything in this package works offline. Network features (Mail, Fellowship, Browser, Downloads, Library updates) only run when you configure and start them.

## Changes in 1.0.0-beta.6

- Word and phrase searches are fast again on Debian 13. Its older SQLite needed up to several seconds for some searches.
- The Debian and Arch packages now require the SVG and media plugins that Testament uses, and Debian package files belong to root.
- The bundled network directory no longer includes entries that were on hold and could not be connected.
- The reading paper and the Modern Mail icon are redrawn. The rest of the artwork is unchanged.
- Artwork, content and library notices are complete, and each package names its maintainer.
- The source archive contains everything needed to build the program and its library.

## Changes in 1.0.0-beta.5

- Linux packages load the installed Scripture library and keep notes in the user profile.
- Fellowship room discovery works with Debian 13's QXmpp 1.10 as well as newer versions.

## Changes in 1.0.0-beta.4

- Ornate Cathedral chrome is used across the study workspaces. Illuminated titles remain readable.
- Living Monastery draws a courtyard foreground. David is shown with a lyre.
- XMPP rooms can be discovered, joined and left, with occupants and topics.
- Usenet loads large groups one overview page at a time.
- Mail can watch a folder with IMAP IDLE, and checks on a timer when IDLE is unavailable.
- Library keeps the UTF-8 reading copy and can open a formatted Markdown, HTML, EPUB or PDF view. Scripts and remote document resources stay blocked.
- PAR2 recovery looks for `par2` on `PATH`, beside the application, or at `TESTAMENT_PAR2`, and explains how to install par2cmdline when it is missing.

## Changes since 1.0 Beta

- Ornate Cathedral is the default theme. Modern Cathedral remains available as the lightweight charcoal-and-gold alternative.
- Common Scripture abbreviations such as `Jn 3:16` are accepted.
- Settings can back up and restore personal study data. Passwords and keyring secrets are excluded.
- Optional local AI study assistance can be enabled against a local endpoint. It stays off until configured, and generated text is labeled as AI, not Scripture.
- Settings now scroll so backup, restore and AI controls remain reachable.
- Study → Journal is a private journal. Entries stay on this computer and are not sent to AI or uploaded.
- The Browser start page follows the Cathedral parchment colours and lists optional research links that open only when chosen.
- Library can import personal TXT, Markdown, HTML, EPUB and PDF files as local UTF-8 reading copies. Scripts and remote content are not kept.
- Formatted viewing is separate from that text copy. PDF page rendering is available when Qt PDF widgets are present.

## License

The Testament application is free software under the GNU General Public License, version 3 or (at your option) any later version (`COPYING`). Biblical content, artwork, fonts and third-party libraries keep their own terms (`LICENSE.md` and `share/testament/notices/`).

## What is included

- Scriptures: reader with four reading surfaces, parallel reading, search, Go to Reference, and cross-chapter passages (for example John 3:35–4:3) that you can select, copy, save to Study and export.
- Research: the resources listed in `notices/CONTENT-NOTICES.md` for this package.
- Study: notes, bookmarks, highlights, collections, reading plan (Gospel of John), and filtered export with Scripture text.
- Library: install, archive and restore local resources; signed catalogue verification.
- Fellowship: IRC (verified TLS, SASL PLAIN, NickServ identification, server passwords, alternate servers and nicknames, and a copyable connection log with passwords and message text redacted), XMPP (TLS required; incoming files only after your approval, size-limited and hash-checked), Usenet, and BBS over Telnet or SSH.
- Mail: IMAP, POP3 and SMTP with TLS, international folder names, and an Outbox that never resends a message whose delivery is uncertain.
- Browser (enabled variant), Downloads with verified staging, and Media playback through libVLC.

## Fellowship directory

The bundled directory lists IRC networks, XMPP services, text Usenet servers and Christian bulletin boards, each with its source, verification date and method. An entry marked "documented, not yet tested" comes from the provider's own documentation; Testament has not yet connected to it. Unverified entries are shown for reference but cannot be connected until they are verified. Networks that document no TLS port are marked unencrypted, and Testament asks before every unencrypted connection. Nothing connects, registers, joins or posts until you choose to. Your own entries, favourites and hidden entries are kept when the directory is updated.

## Known limitations

- The portable archives use your system's libraries. Run `bin/testament-check-dependencies` first. On Arch and CachyOS, Qt 6.12.1 or newer and the packages listed in `DEPENDENCIES.md` are required.
- This is a beta. Native desktop acceptance, physical audio and real-service interoperability (Gmail, Outlook, IRC, XMPP, NNTP and BBS providers) are still being qualified.
- Scripture passages cannot continue into another book. Highlights work verse by verse.
- XMPP incoming files: up to 8 MiB, with no encrypted (OMEMO/XEP-0448) sharing and no resume of interrupted transfers.
- Mail: folder names containing quotes, backslashes or wildcards are not supported. MOVE and targeted delete need server support. Gmail and Outlook OAuth need your own application registration.
- Downloads started inside the Browser resume only within the same session. Use **Queue as recoverable download** for restart-safe HTTPS downloads.
- BBS file transfers use the external `lrzsz` tools (XMODEM, YMODEM, ZMODEM).
- Catalogue signing keys cannot yet be revoked inside the application. See the project's signing documentation.
- Some resources are held back for licensing review, including STEP Hebrew definitions, several dictionaries and commentaries and the historical maps.
