# Installing and removing Testament (Linux beta)

The portable archives run from their folder, without administrator rights. Packages for Debian 13 and Arch Linux are described at the end.

## Before you start

Run the dependency check after extracting. If it reports missing or older libraries, install them with the command for your system in `DEPENDENCIES.md`:

```sh
~/.local/opt/testament-<version>-<variant>/bin/testament-check-dependencies
```

## Install for one user

```sh
tar -xf testament-<version>-<variant>-linux-x86_64.tar.xz -C ~/.local/opt
~/.local/opt/testament-<version>-<variant>/bin/testament
```

To add Testament to the desktop menu, copy the desktop entry and icon:

```sh
install -Dm644 ~/.local/opt/testament-<version>-<variant>/share/applications/org.irongatelabs.Testament.desktop ~/.local/share/applications/org.irongatelabs.Testament.desktop
sed -i "s|^Exec=.*|Exec=$HOME/.local/opt/testament-<version>-<variant>/bin/testament|" ~/.local/share/applications/org.irongatelabs.Testament.desktop
install -Dm644 ~/.local/opt/testament-<version>-<variant>/share/icons/hicolor/256x256/apps/org.irongatelabs.Testament.png ~/.local/share/icons/hicolor/256x256/apps/org.irongatelabs.Testament.png
```

The `enabled` variant includes the Browser workspace (Qt WebEngine). The `disabled` variant leaves out the Browser and never starts Qt WebEngine. See `DEPENDENCIES.md`.

## Remove the application

```sh
rm -r ~/.local/opt/testament-<version>-<variant>
rm -f ~/.local/share/applications/org.irongatelabs.Testament.desktop ~/.local/share/icons/hicolor/256x256/apps/org.irongatelabs.Testament.png
```

Removing the application **does not** remove your personal data. Your notes, collections, mail, settings and installed resources stay where they are (see `BACKUP.md`). Delete them only if you are sure you want to, and only after a backup.

## Debian 13 package

```sh
sudo apt install ./testament-1.0.0-beta.6-debian13-amd64.deb
testament
```

To remove it, run `sudo apt remove testament`. Debian 12 and Ubuntu are not supported by this package.

## Arch Linux package

On an up-to-date Arch or CachyOS system:

```sh
sudo pacman -U testament-1.0.0.beta.6-1-x86_64.pkg.tar.zst
testament
```

To remove it, run `sudo pacman -R testament`.

Removing either package keeps your personal study data in your home folder. Both packages include the Browser workspace.
