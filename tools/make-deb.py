#!/usr/bin/env python3
"""Build a real Debian binary package from an assembled Testament tree.

This does not claim the package was runtime-tested on Debian. The host that
built the binaries determines glibc, Qt and other library versions.
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import tarfile
import tempfile
from pathlib import Path


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def as_root(member):
    member.uid = member.gid = 0
    member.uname = member.gname = "root"
    return member


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--package-dir", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--version", default="1.0.0~beta.6-1")
    parser.add_argument("--variant", choices=("enabled", "disabled"), default="enabled")
    args = parser.parse_args()
    if args.output.exists():
        raise SystemExit("Refusing to overwrite an existing Debian package")
    depends = [
        "libc6", "libstdc++6", "libqt6core6t64 | libqt6core6", "libqt6gui6",
        "libqt6widgets6", "libqt6sql6", "libqt6network6", "libqt6concurrent6",
        "libqt6xml6", "libqt6qml6", "libqt6quick6", "libqt6opengl6",
        "libqt6printsupport6", "libqt6pdf6", "libqt6pdfwidgets6", "libqt6sql6-sqlite",
        "libqt6svg6", "qt6-svg-plugins", "libqxmppqt6-5", "libtorrent-rasterbar2.0t64",
        "libvlc5", "vlc-plugin-base", "libssh-4", "libcurl4t64", "libssl3t64",
        "libarchive13t64", "libsodium23", "libsecret-1-0", "zlib1g",
    ]
    if args.variant == "enabled":
        depends += ["libqt6webenginewidgets6", "libqt6webenginecore6", "libqt6webchannel6"]
    with tempfile.TemporaryDirectory() as scratch:
        root = Path(scratch)
        data = root / "data"
        control = root / "control"
        prefix = data / "usr"
        (prefix / "bin").mkdir(parents=True)
        (prefix / "share").mkdir(parents=True)
        shutil.copytree(args.package_dir / "share", prefix / "share", dirs_exist_ok=True)
        docs = prefix / "share/doc/testament"
        docs.mkdir(parents=True)
        for name in ("COPYING", "LICENSE.md", "RELEASE-NOTES.md", "INSTALL.md", "DEPENDENCIES.md",
                     "BUILD.md", "BACKUP.md"):
            source = args.package_dir / name
            if source.is_file():
                shutil.copyfile(source, docs / name)
        (docs / "copyright").write_text(
            "Testament is copyright Iron Gate Labs and is free software under the GNU General Public\n"
            "License, version 3 or (at your option) any later version. On Debian systems the full text is in\n"
            "/usr/share/common-licenses/GPL-3.\n\n"
            "Artwork, Bible texts, study resources, fonts and libraries keep their own terms. See\n"
            "/usr/share/doc/testament/LICENSE.md and /usr/share/testament/notices/.\n")
        desktop = prefix / "share/applications/org.irongatelabs.Testament.desktop"
        desktop.write_text(desktop.read_text().replace("Exec=testament", "Exec=/usr/bin/testament"))
        wrapper = prefix / "bin/testament"
        if wrapper.exists():
            wrapper.unlink()
        wrapper.write_text("#!/bin/sh\nexec /usr/lib/testament/testament \"$@\"\n")
        wrapper.chmod(0o755)
        libexec = prefix / "lib/testament"
        libexec.mkdir(parents=True)
        shutil.copyfile(args.package_dir / "bin/testament", libexec / "testament")
        (libexec / "testament").chmod(0o755)
        shutil.copyfile(args.package_dir / "bin/testament-check-dependencies", libexec / "testament-check-dependencies")
        (libexec / "testament-check-dependencies").chmod(0o755)
        qt_minimum = args.package_dir / "bin/qt-minimum"
        if qt_minimum.is_file():
            shutil.copyfile(qt_minimum, libexec / "qt-minimum")
        control.mkdir()
        (control / "control").write_text(
            "Package: testament\n"
            f"Version: {args.version}\n"
            "Section: education\n"
            "Priority: optional\n"
            "Architecture: amd64\n"
            "Maintainer: Iron Gate Labs <irongate11@protonmail.com>\n"
            f"Installed-Size: {sum(p.stat().st_size for p in data.rglob('*') if p.is_file()) // 1024}\n"
            f"Depends: {', '.join(depends)}\n"
            "Homepage: https://irongatelabs.net/projects/testament/\n"
            "Description: Local-first Bible study and Christian computing environment\n"
            " Testament is an offline Scripture reader and study environment.\n"
            " Network features stay off until the user configures them.\n"
            f" This package is the Browser-{args.variant} Debian 13 build.\n"
        )
        (control / "postinst").write_text("#!/bin/sh\nset -e\nexit 0\n")
        (control / "prerm").write_text("#!/bin/sh\nset -e\nexit 0\n")
        (control / "postrm").write_text(
            "#!/bin/sh\nset -e\n"
            "# Personal study data in the user's home directory is preserved.\n"
            "exit 0\n"
        )
        for script in ("postinst", "prerm", "postrm"):
            (control / script).chmod(0o755)
        (root / "debian-binary").write_text("2.0\n")
        # dpkg rejects PAX headers. GNU tar is accepted and keeps long paths.
        with tarfile.open(root / "control.tar.xz", "w:xz", format=tarfile.GNU_FORMAT) as tar:
            for path in sorted(control.iterdir()):
                tar.add(path, arcname=path.name, filter=as_root)
        with tarfile.open(root / "data.tar.xz", "w:xz", format=tarfile.GNU_FORMAT) as tar:
            tar.add(data / "usr", arcname="usr", filter=as_root)
        subprocess.run(["ar", "rcs", str(args.output), "debian-binary", "control.tar.xz", "data.tar.xz"],
                       cwd=root, check=True)
    print(f"{sha256(args.output)}  {args.output.name}")


if __name__ == "__main__":
    main()
