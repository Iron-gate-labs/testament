# Building Testament from source

Build from the source archive `testament-<version>-src.tar.xz`. It contains the program, the artwork and every source file the library is built from. A Git checkout lacks the large source files; copy them in first with `python3 tools/content/fetch-sources.py testament-<version>-src.tar.xz`.

## Packages to install

Arch Linux:

```sh
sudo pacman -S --needed base-devel cmake ninja python boost qt6-base qt6-webengine qxmpp libtorrent-rasterbar libssh libsodium libsecret libarchive curl openssl libvlc
```

Debian 13:

```sh
sudo apt install build-essential cmake ninja-build python3 pkg-config libboost-dev qt6-base-dev qt6-pdf-dev qt6-webengine-dev libqt6sql6-sqlite libqxmppqt6-dev libtorrent-rasterbar-dev libssh-dev libsodium-dev libsecret-1-dev libarchive-dev libcurl4-openssl-dev libssl-dev libvlc-dev
```

## Library content

```sh
python3 tools/content/build-content.py
```

This checks every source file against `resources/SOURCES.tsv`, then builds the databases in `data/`. It takes about a minute, needs about 600 MB of disk space and does not use the network. See `tools/content/README.md`.

## Program

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

Options:

- `-DTESTAMENT_BROWSER=OFF` builds without the Browser workspace and without Qt WebEngine.
- `-DBUILD_TESTING=OFF` leaves out the tests.
- `-DTESTAMENT_CATALOGUE_PUBLIC_KEY=` takes the 64-digit Ed25519 **public** key for signed catalogues. Never pass a private key.
- `TESTAMENT_EXPERIMENTAL_SWORD` must stay OFF for packages that you distribute.

## Release packages

`tools/build-release.sh` builds one variant and assembles the portable archive, including its notices and checksums. It needs the tests enabled, because two test programs also prepare the release library. `packaging/arch/PKGBUILD` and `tools/make-deb.py` turn an assembled folder into an Arch or a Debian package. None of these tools uses the network.
