# Testament

Testament is a local-first Bible study application from Iron Gate Labs. It is a place to read Scripture, study biblical history, keep personal notes, and use optional fellowship tools. It does not require an account, a cloud subscription, advertising, or a commercial AI service.

**Version:** 1.0.0-beta.6  
**License:** GPL-3.0-or-later for the application source. Content, artwork, fonts and libraries keep their own terms. See `LICENSE.md`.

## What this beta includes

- Scripture reading with translation, book, chapter and verse navigation
- Search, notes, bookmarks, highlights, a private journal, and a Gospel of John reading plan
- Research tools: commentary, Strong's lexicon, Hebrew Scripture, connections and Atlas
- A local Library, including personal TXT, Markdown, HTML, EPUB and PDF reading copies and a separate formatted view
- Living Monastery welcome and the Ornate Cathedral theme, with Modern Cathedral as a lighter alternative
- Optional Mail, Fellowship (IRC, XMPP, Usenet, BBS), Browser and Downloads
- Offline use of installed study content

Network features stay off until you configure them. Testament does not connect, register, join or post on first launch.

## Build

A Git checkout does not contain the Bible texts and other large source files. They are in the source archive published with each release (`testament-<version>-src.tar.xz`), which is also complete enough to build from directly.

```sh
python3 tools/content/fetch-sources.py testament-1.0.0-beta.6-src.tar.xz   # Git checkout only
python3 tools/content/build-content.py
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

`packaging/release-docs/BUILD.md` lists the packages to install first and explains each step.

## Install a prepared Linux package

See `packaging/release-docs/INSTALL.md`.

## Documentation

- User guide: `docs/user/USER-GUIDE.md`
- Backup and restore: `packaging/release-docs/BACKUP.md`
- Dependencies: `packaging/release-docs/DEPENDENCIES.md`
- Release notes: `packaging/release-docs/RELEASE-NOTES.md`

## Status

This is a beta. Testing against public IRC, XMPP, Usenet and mail services is still in progress. Resources whose redistribution terms are still under review are not in this repository or in the packages.
