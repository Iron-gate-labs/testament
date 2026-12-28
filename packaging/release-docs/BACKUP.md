# Personal data, backup and restoration

Application files live in the extracted folder. Personal data lives in your XDG folders:

| Data | Location |
| --- | --- |
| Settings, window layout, theme, reading appearance, Mail and Fellowship account settings (no passwords unless you chose to store them) | `~/.config/Iron Gate Labs/Testament.conf` |
| Study notes, bookmarks, highlights, collections, reading-plan progress, research references | `~/.local/share/Iron Gate Labs/Testament/` (personal and research databases) |
| Mail messages, IMAP mappings and cache, Fellowship history, download records and staged files, installed modules and reviewed collections, Browser profile (enabled variant) | `~/.local/share/Iron Gate Labs/Testament/` |
| Temporary caches (safe to delete) | `~/.cache/Iron Gate Labs/Testament/` |

Passwords and OAuth tokens are stored in the desktop keyring when you allow it. They are not in these folders and are not part of a file backup.

Journal entries are stored in the personal Study database and stay on this computer.

## Back up from Testament

Open **Settings**, scroll to **Backup, restore and optional local AI**, and choose **Back up personal study data**. The archive includes settings and personal application data. Passwords, secrets, tokens and key files are left out.

Restore from the same Settings section, then restart Testament.

## Back up from the command line

Quit Testament first (Ctrl+Q) so its SQLite databases are closed, then run:

```sh
tar -C ~ -czf testament-backup-$(date +%F).tar.gz ".config/Iron Gate Labs/Testament.conf" ".local/share/Iron Gate Labs/Testament"
sha256sum testament-backup-*.tar.gz > testament-backup.sha256
```

## Restore

Quit Testament, keep a copy of your current folders, then run:

```sh
sha256sum -c testament-backup.sha256
tar -C ~ -xzf testament-backup-YYYY-MM-DD.tar.gz
```

A newer Testament can open data from an older version. An older Testament may not be able to open data that a newer version has updated, so keep a backup before you upgrade.

## Remove personal data (irreversible)

Only after a backup, and only if you no longer want your study data:

```sh
rm -r "$HOME/.local/share/Iron Gate Labs/Testament" "$HOME/.cache/Iron Gate Labs/Testament" "$HOME/.config/Iron Gate Labs/Testament.conf"
```
