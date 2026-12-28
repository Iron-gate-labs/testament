# Testament

Testament is a local-first Bible study application from Iron Gate Labs. It is a place to read Scripture, study biblical history, keep personal notes, and use optional fellowship tools. It does not require an account, a cloud subscription, advertising, or a commercial AI service.

**Version:** 1.0.0-beta.6  
**License:** GPL-3.0-or-later for the application source. Content, artwork, fonts and libraries keep their own terms. See `LICENSE.md`.

![The Living Monastery welcome](docs/images/home.jpg)

| Scriptures | Atlas | Library |
| --- | --- | --- |
| ![Reading Scripture](docs/images/scriptures.jpg) | ![The offline Atlas](docs/images/atlas.jpg) | ![The local Library](docs/images/library.jpg) |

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

## Status and known limitations

This is a public beta for Debian 13 and up-to-date Arch Linux, x86_64.

- Installation, start-up and the test suite were checked in clean Debian 13 and Arch Linux systems with a virtual display. Testing on physical desktops is still limited.
- Audio playback has not been independently tested.
- Public IRC, XMPP, Usenet, bulletin board and mail services have not been qualified.
- In the Library, the lower buttons are crowded in a 1440×900 window.
- Windows and macOS builds are not available.
- Resources whose redistribution terms are still under review are not in this repository or in the packages.

`packaging/release-docs/RELEASE-NOTES.md` lists the limits of individual features.

## Report a problem

Open an issue at https://github.com/Iron-gate-labs/testament/issues, or write in the Testament forum at https://irongatelabs.net/community/forum/testament/. Say which file you installed, your system, what you did and what happened. Leave out passwords, mail contents and private notes. Report security problems privately, as `SECURITY.md` explains.
