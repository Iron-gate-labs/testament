# Runtime dependencies

The release packages contain the Testament program and its content, but not the system libraries it links. These must come from your distribution. Check a package before first launch:

```sh
./testament-1.0.0-beta.6-<variant>-linux-x86_64/bin/testament-check-dependencies
```

It is read-only. It lists any missing library with its Arch/CachyOS package name, and warns when an installed library is older than the build. `DEPENDENCIES-MANIFEST.txt` lists every library the binary needs, the package and version it was built against, and the minimum version.

## Arch Linux / CachyOS

The portable archives and the Arch package were built on a fully updated Arch Linux in December 2026, with **Qt 6.12.1**. Qt must be **6.12.1 or newer**. Arch does not support partial upgrades, so install with a full system upgrade.

Browser-disabled package:

```sh
sudo pacman -Syu --needed qt6-base qt6-svg qt6-webengine qxmpp libtorrent-rasterbar libssh libsodium libsecret libarchive curl openssl libvlc vlc-plugins-all
```

Arch ships Qt PDF, which both variants use for PDF reading copies, inside `qt6-webengine`. The Browser-disabled variant does not use the web engine itself.

Browser-enabled package (the same libraries):

```sh
sudo pacman -Syu --needed qt6-base qt6-svg qt6-webengine qxmpp libtorrent-rasterbar libssh libsodium libsecret libarchive curl openssl libvlc vlc-plugins-all
```

`vlc-plugins-all` provides the audio and video decoders that Media playback uses through libVLC. A smaller plugin set also works if it covers your files. Optional external tools: `lrzsz` (BBS XMODEM/YMODEM/ZMODEM) and `par2cmdline` (Usenet repair).

## What each library is for

| Library (package) | Needed by | Required |
| --- | --- | --- |
| Qt 6.12.1+ Core/Gui/Widgets/Sql/Network/Concurrent/Xml/Qml/Quick/OpenGL/PrintSupport (`qt6-base`, `qt6-declarative`) | the whole application | yes, both variants |
| Qt PDF (part of `qt6-webengine` on Arch) | Library PDF reading copies | yes, both variants (linked) |
| Qt SVG plugin (`qt6-svg`) | SVG images in the Gallery | recommended |
| Qt WebEngine, WebChannel, Positioning (`qt6-webengine`, `qt6-webchannel`, `qt6-positioning`) | Browser workspace | yes for the **enabled** variant only |
| QXmpp (`qxmpp`, `libQXmppQt6.so.11`) | XMPP in Fellowship | yes, both variants (linked) |
| libtorrent-rasterbar 2.1 (`libtorrent-rasterbar`) | torrent downloads | yes, both variants (linked) |
| libVLC (`libvlc`, plugins from `vlc-plugins-*`) | Media playback | yes (linked); plugins for decoding |
| libssh, libcurl, OpenSSL, libarchive, libsodium, libsecret | SSH BBS, Mail/HTTP/TLS, archives, catalogue signatures, keyring | yes (linked) |

No account, cloud service or network connection is needed for local reading and study.

## Debian 13

Use the Debian package, which is built on Debian 13. `apt` installs its dependencies. The portable archives do not run on Debian 13, because its Qt is older.

## Other distributions

The portable archives need libraries at the versions listed in the manifest. If your distribution has older ones, build Testament from source (`BUILD.md`).
