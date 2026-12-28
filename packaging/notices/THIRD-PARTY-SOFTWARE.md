# Third-party software used by Testament

Testament links these libraries dynamically. The versions are those of the Arch Linux packages used for the portable and Arch builds. The Debian package links the versions in Debian 13. `DEPENDENCIES-MANIFEST.txt` in each portable archive lists the exact versions. Each library keeps its own license. Full license texts ship with each library's system package (usually `/usr/share/licenses/<package>/`), and a self-contained bundle must include them alongside this file.

| Component | Version built against | License | Variant |
| --- | --- | --- | --- |
| Qt 6 Base (Core, Gui, Widgets, Sql incl. SQLite plugin, Network, Concurrent, DBus, Xml) | 6.12.1 | LGPL-3.0-only (also GPL-3.0 / commercial) | both |
| Qt PDF | 6.140.0 | LGPL-3.0-only (also GPL-3.0 / commercial) | both, when present |
| Qt WebEngine, WebChannel, Quick, Qml, Positioning, PrintSupport, with Chromium | 6.140.0 | LGPL-3.0-only (also GPL-3.0); Chromium third-party notices apply | Browser-enabled only |
| SQLite | 3.54.1 | Public domain | both |
| libVLC / libvlccore | 3.0.24 | LGPL-2.1-or-later (some plugins GPL-2.0-or-later) | both, when present |
| QXmpp | 1.17.2 | LGPL-2.1-or-later | both |
| libcurl | 8.23.0 | curl license | both |
| libarchive | 3.8.11 | BSD-2-Clause (portions BSD-4-Clause-UC, Apache-2.0/CC0) | both |
| libssh | 0.12.2 | LGPL-2.1-or-later | both |
| libsodium | 1.0.22 | ISC | both |
| libsecret | 0.21.8.2 | LGPL-2.1-or-later | both, optional |
| libtorrent-rasterbar | 2.1.3 | BSD-3-Clause | both, optional |
| Boost (via libtorrent) | 1.92.0 | BSL-1.0 | both, optional |
| OpenSSL | 4.1.0 | Apache-2.0 | both |
| zlib | 1.4 | Zlib | both |

The LGPL libraries are dynamically linked, so users can replace them with modified versions. Testament does not include SWORD (GPL-2.0) unless built with the experimental `TESTAMENT_EXPERIMENTAL_SWORD` option. Separate utilities such as FFmpeg, par2cmdline or lrzsz are run as external programs only when the user has them installed, and they are not bundled.
