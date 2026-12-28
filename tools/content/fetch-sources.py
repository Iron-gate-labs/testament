#!/usr/bin/env python3
"""Check or install the pinned source files listed in resources/SOURCES.tsv.

  fetch-sources.py --check                     verify the files that are present
  fetch-sources.py testament-<version>-src.tar.xz
                                               copy them from a Testament source archive

A Git checkout leaves these files out because they are large. The source archive published with each
release contains all of them. Publishers regenerate their downloads from time to time, so a fresh
download may differ from the pinned file; the source archive always matches. This tool does not use
the network. The upstream address of every file is in resources/SOURCES.tsv.
"""
import argparse
import csv
import hashlib
import tarfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def manifest():
    with (ROOT / "resources/SOURCES.tsv").open(encoding="utf-8") as stream:
        return {row["path"]: row for row in csv.DictReader(stream, delimiter="\t")}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("archive", type=Path, nargs="?")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    rows = manifest()
    if args.archive:
        with tarfile.open(args.archive) as tar:
            for member in tar:
                relative = member.name.partition("/")[2]
                if relative not in rows or not member.isfile():
                    continue
                target = ROOT / relative
                if target.exists():
                    continue
                data = tar.extractfile(member).read()
                if hashlib.sha256(data).hexdigest() != rows[relative]["sha256"]:
                    raise SystemExit(f"checksum mismatch in archive: {relative}")
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(data)
    elif not args.check:
        parser.error("give a source archive, or --check")
    problems = []
    for relative, row in rows.items():
        path = ROOT / relative
        if not path.is_file():
            problems.append(f"missing  {relative}  (upstream: {row['upstream']})")
        elif hashlib.sha256(path.read_bytes()).hexdigest() != row["sha256"]:
            problems.append(f"changed  {relative}")
    if problems:
        raise SystemExit("\n".join(problems) + "\nSee tools/content/README.md.")
    print(f"{len(rows)} source files match resources/SOURCES.tsv")


if __name__ == "__main__":
    main()
