#!/usr/bin/env python3
"""Assemble an offline Testament release candidate from a staged install.

The tool never contacts the network and never publishes anything. It copies a `cmake --install`
staging tree, replaces the minimal content with the approved resources, adds license,
notice and user documentation files, checks that held resources are absent from every database,
probes each resource through the application's own classes, and writes checksums and an archive.

Content is selected per resource by packaging/resource-approvals.json: only resources marked
"approved" or "verified-default" are included, and "held" resources are audited out of every database.
"""
import argparse
import hashlib
import json
import shutil
import sqlite3
import subprocess
import tarfile
from pathlib import Path

TIER_A_BIBLES = ["engwebp", "engwebpb", "eng-asv", "engylt", "engDBY", "engwebster", "enggnv", "fraLSG"]
TIER_B_BIBLES = ["sblgnt", "oshb"]
TIER_A_LEXICONS = ["strongs-greek"]
TIER_B_LEXICONS = ["strongs-hebrew", "step-tbesg"]
TIER_B_REFERENCE = ["henry"]
HELD_LEXICON_EDITIONS = {"step-tbesh"}
HELD_REFERENCE_MODULES = {"easton", "henry-concise", "smith", "wesley", "jfb"}

NOTICE_SOURCES = {
    "engwebp": "web/engwebp_about.htm", "engwebpb": "web/engwebpb_about.htm", "eng-asv": "asv/eng-asv_about.htm",
    "engylt": "ylt/engylt_about.htm", "engDBY": "darby/engDBY_about.htm", "engwebster": "webster/engwebster_about.htm",
    "enggnv": "geneva/enggnv_about.htm", "fraLSG": "segond/fraLSG_about.htm", "spaRV1909": "rv1909/spaRV1909_about.htm",
    "strongs-greek": "strongs/strongsgreek.xml.license.md", "strongs-hebrew": "strongs/HebrewStrong.xml.license.md",
    "sblgnt": "sblgnt/SBLGNT-LICENSE.txt", "oshb": "oshb/LICENSE.md", "morphgnt": "sblgnt/MorphGNT-README.md",
}
ATTRIBUTION = {
    "sblgnt": "SBL Greek New Testament, edited by Michael W. Holmes. © 2010 Society of Biblical Literature and Logos Bible Software. CC BY 4.0. Converted to Testament's database format; text unchanged.",
    "oshb": "Original work of the Open Scriptures Hebrew Bible available at https://github.com/openscriptures/morphhb. WLC text public domain; OSHB lemma and morphology annotations CC BY 4.0.",
    "strongs-hebrew": "Strong's Hebrew Dictionary XML, Open Scriptures HebrewLexicon (https://github.com/openscriptures/HebrewLexicon). XML edition CC BY 4.0; underlying text public domain. Converted to Testament's database format.",
    "step-tbesg": "Translators Brief lexicon of Extended Strongs for Greek (TBESG), STEP Bible and Tyndale House Cambridge, https://github.com/STEPBible/STEPBible-Data, CC BY 4.0. Changes: normalized identifiers, markup removed, search text rebuilt.",
    "openbible": "Cross references and Bible geocoding data from OpenBible.info (https://www.openbible.info/), CC BY 4.0. Adapted: indexed, five structurally unresolved cross-reference rows quarantined, non-point locations separated.",
    "henry": "Matthew Henry, Commentary on the Whole Bible (1706–1721), from the Christian Classics Ethereal Library ThML edition (https://www.ccel.org/ccel/henry/mhc.html), marked by CCEL \"Public domain. May be copied and distributed freely.\" Markup converted to plain text.",
    "morphgnt": "MorphGNT: SBLGNT Edition, version 6.12, James K. Tauber, https://github.com/morphgnt/sblgnt. Morphological parsing and lemmatization CC BY-SA 3.0. Testament's Greek token table is an adaptation under the same CC BY-SA 3.0 license, separate from the application license.",
}
SPDX = ["LGPL-3.0-only", "LGPL-2.1-or-later", "GPL-3.0-only", "GPL-2.0-or-later", "Apache-2.0", "BSD-2-Clause",
        "BSD-3-Clause", "ISC", "BSL-1.0", "Zlib", "curl", "OFL-1.1", "MPL-2.0"]
PACKAGE_LICENSES = ["qt6-base", "curl", "libarchive", "libsodium", "libssh2", "libtorrent-rasterbar", "openssl", "sqlite", "zlib", "icu"]


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def check(db):
    if db.execute("PRAGMA integrity_check").fetchall() != [("ok",)] or db.execute("PRAGMA foreign_key_check").fetchall():
        raise SystemExit("SQLite integrity check failed")


def build_scripture(collection, target, keep, morphology):
    shutil.copyfile(collection, target)
    with sqlite3.connect(target) as db:
        db.execute("PRAGMA foreign_keys=ON")
        marks = ",".join("?" * len(keep))
        if not morphology:
            db.execute("DELETE FROM original_tokens")
        db.execute(f"DELETE FROM original_tokens WHERE verse_id IN (SELECT id FROM verses WHERE translation_id NOT IN ({marks}))", keep)
        db.execute(f"DELETE FROM verses WHERE translation_id NOT IN ({marks})", keep)
        db.execute(f"DELETE FROM import_manifest WHERE translation_id NOT IN ({marks})", keep)
        db.execute(f"DELETE FROM translations WHERE id NOT IN ({marks})", keep)
        db.execute("INSERT INTO verse_fts(verse_fts) VALUES('rebuild')")
    with sqlite3.connect(target) as db:
        db.execute("VACUUM")
        check(db)


def build_filtered(source, target, table, column, keep, related=None):
    shutil.copyfile(source, target)
    with sqlite3.connect(target) as db:
        marks = ",".join("?" * len(keep))
        db.execute(f"DELETE FROM {table} WHERE {column} NOT IN ({marks})", keep)
        if related:
            db.execute(f"DELETE FROM {related[0]} WHERE {related[1]} NOT IN ({marks})", keep)
        if table == "articles":
            db.execute("INSERT INTO article_fts(article_fts) VALUES('rebuild')")
    with sqlite3.connect(target) as db:
        db.execute("VACUUM")
        check(db)


def audit_held(package, morphology, josephus=False):
    """Fail if any held material reached a database in the package."""
    problems = []
    for path in package.rglob("*.sqlite"):
        with sqlite3.connect(f"file:{path}?mode=ro", uri=True) as db:
            tables = {row[0] for row in db.execute("SELECT name FROM sqlite_master WHERE type='table'")}
            if "editions" in tables:
                held = [r[0] for r in db.execute("SELECT id FROM editions") if r[0] in HELD_LEXICON_EDITIONS]
                problems += [f"{path.name}: held lexicon {h}" for h in held]
                if db.execute("SELECT count(*) FROM entries WHERE edition NOT IN (SELECT id FROM editions)").fetchone()[0]:
                    problems.append(f"{path.name}: orphan lexicon entries")
            if "sources" in tables and "articles" in tables:
                held = [r[0] for r in db.execute("SELECT DISTINCT module FROM articles") if r[0] in HELD_REFERENCE_MODULES]
                problems += [f"{path.name}: held reference work {h}" for h in held]
            if "original_tokens" in tables and not morphology and db.execute("SELECT count(*) FROM original_tokens").fetchone()[0]:
                problems.append(f"{path.name}: MorphGNT tokens present without approval")
    for path in package.rglob("*"):
        if path.is_file() and path.suffix in {".tpack", ".tsv"} and ("TBESH" in path.name or ("josephus" in path.name.lower() and not josephus)):
            problems.append(f"held file {path.relative_to(package)}")
    if problems:
        raise SystemExit("Held material found:\n" + "\n".join(problems))


def owning_package(soname):
    """Name and version of the system package that provides a library (Arch or Debian)."""
    if shutil.which("pacman"):
        owner = subprocess.run(["pacman", "-Qo", f"/usr/lib/{soname}"], capture_output=True, text=True).stdout.strip()
        if " is owned by " in owner:
            return owner.split(" is owned by ")[-1].split()[:2]
    elif shutil.which("dpkg-query"):
        found = subprocess.run(["dpkg-query", "-S", f"*/{soname}"], capture_output=True, text=True).stdout
        if found:
            package = found.split(": ")[0].split(",")[0]
            version = subprocess.run(["dpkg-query", "-W", "-f=${Version}", package], capture_output=True, text=True).stdout
            return [package, version]
    return ["unknown", "unknown"]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--approvals", type=Path, required=True, help="packaging/resource-approvals.json")
    parser.add_argument("--variant", choices=("enabled", "disabled"), required=True)
    parser.add_argument("--version", required=True)
    parser.add_argument("--stage", type=Path, required=True, help="cmake --install prefix")
    parser.add_argument("--source", type=Path, required=True, help="candidate source tree")
    parser.add_argument("--collections", type=Path, required=True, help="data/release from tools/content/build-content.py")
    parser.add_argument("--tests", type=Path, required=True, help="build tree with scriptureinstall-tests and sprint10-tests")
    parser.add_argument("--licenses", type=Path, default=Path("/usr/share/licenses"))
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--qt-minimum", help="oldest Qt version the binary accepts, when older than the default in testament-check-dependencies")
    parser.add_argument("--josephus", type=Path, help="folder holding josephus-antiquities.tpack and 2848.txt")
    args = parser.parse_args()
    name = f"testament-{args.version}-{args.variant}-linux-x86_64"
    package = args.output / name
    if package.exists():
        raise SystemExit("Refusing to overwrite an existing package directory")
    shutil.copytree(args.stage, package, symlinks=False)
    share = package / "share/testament"
    sources = args.source / "resources/sources"
    approvals = json.loads(args.approvals.read_text())["resources"]
    allowed = {key for key, row in approvals.items() if row["status"] in ("approved", "verified-default")}
    def ok(key):
        return key in allowed
    morphology = ok("morphology:morphgnt")

    # Scripture: reviewed translations, then RV1909 through the application's own reviewed installer.
    work = args.output / f".{name}.work"
    work.mkdir()
    bibles = [b for b in TIER_A_BIBLES + TIER_B_BIBLES if ok("scripture:" + b)]
    if morphology and "sblgnt" not in bibles:
        raise SystemExit("MorphGNT needs the SBLGNT text approved as well")
    build_scripture(args.collections / "scripture.sqlite", work / "baseline.sqlite", bibles, morphology)
    published = work / "scripture.sqlite"
    if ok("scripture:spaRV1909"):
        subprocess.run([args.tests / "scriptureinstall-tests", "--publish-rv1909", sources / "rv1909/spaRV1909_vpl.zip",
                        work / "baseline.sqlite", published], check=True)
    else:
        shutil.copyfile(work / "baseline.sqlite", published)
    with sqlite3.connect(published) as db:
        check(db)
    shutil.copyfile(published, share / "data/scripture/scripture.sqlite")
    datasets = share / "data/datasets"
    datasets.mkdir(parents=True, exist_ok=True)
    lexicons = [l for l in TIER_A_LEXICONS + TIER_B_LEXICONS if ok("lexicon:" + l)]
    build_filtered(args.collections / "lexicon.sqlite", datasets / "strongs-lexicon.sqlite", "entries", "edition",
                   lexicons, ("editions", "id"))
    included = ["scripture:" + b for b in bibles + (["spaRV1909"] if ok("scripture:spaRV1909") else [])] + \
               ["lexicon:" + l for l in lexicons]
    notices = share / "notices"
    content = notices / "content"
    content.mkdir(parents=True, exist_ok=True)
    attribution_lines = []
    if ok("reference:henry"):
        build_filtered(args.source / "data/datasets/ccel-reference.sqlite", datasets / "ccel-reference.sqlite",
                       "articles", "module", TIER_B_REFERENCE, ("sources", "id"))
        included.append("reference:henry")
        attribution_lines.append(ATTRIBUTION["henry"])
    if ok("dataset:openbible"):
        for dataset in ("openbible-connections.sqlite", "openbible-atlas.sqlite"):
            shutil.copyfile(args.source / "data/datasets" / dataset, datasets / dataset)
        included += ["dataset:openbible-connections", "dataset:openbible-atlas"]
        attribution_lines.append(ATTRIBUTION["openbible"])
    if ok("hebrew:oshb-xml"):
        oshb = share / "resources/sources/oshb"
        oshb.mkdir(parents=True, exist_ok=True)
        for xml in sorted((sources / "oshb").glob("*.xml")):
            shutil.copyfile(xml, oshb / xml.name)
        shutil.copyfile(sources / "oshb/LICENSE.md", oshb / "LICENSE.md")
        included.append("hebrew:oshb-xml")
    if ok("glossary:web"):
        reviewed = share / "resources/sources/reviewed"
        reviewed.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(sources / "reviewed/engwebp-glo01-20261124.htm", reviewed / "engwebp-glo01-20261124.htm")
        included.append("glossary:web (offline install through Library)")
    if ok("versification:maps"):
        versification = share / "resources/research/versification"
        versification.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(args.source / "resources/research/versification/oshb-VerseMap.xml", versification / "oshb-VerseMap.xml")
        included.append("versification:joel-v1,oshb-VerseMap")
        attribution_lines.append("OSHB VerseMap, Open Scriptures Hebrew Bible project, CC BY 4.0.")
    # Josephus (Project Gutenberg attribution plus the complete PG License). It is
    # eligible only when the complete license text is present locally; the original plain-text
    # eBook is shipped next to the converted pack, as the PG License requires for converted formats.
    josephus_license = sources / "gutenberg/2848-LICENSE.txt"
    josephus = False
    if ok("pack:josephus") and josephus_license.is_file():
        if args.josephus is None:
            raise SystemExit("--josephus <folder from tools/prepare-josephus.py> is required")
        target = share / "packs/josephus-antiquities"
        target.mkdir(parents=True, exist_ok=True)
        for pack_file in ("josephus-antiquities.tpack", "2848.txt"):
            shutil.copyfile(args.josephus / pack_file, target / pack_file)
        shutil.copyfile(josephus_license, target / "PROJECT-GUTENBERG-LICENSE.txt")
        josephus = True
        included.append("pack:josephus (install through Library → Install text pack)")
        attribution_lines.append("The Antiquities of the Jews by Flavius Josephus, translated by William Whiston. Project Gutenberg "
                                 "eBook #2848 (https://www.gutenberg.org/ebooks/2848), distributed free of charge with the complete "
                                 "Project Gutenberg License (`packs/josephus-antiquities/PROJECT-GUTENBERG-LICENSE.txt`). Converted to "
                                 "a Testament text pack; the original plain-text eBook is included as `2848.txt`.")
    for key in ("sblgnt", "oshb"):
        if key in bibles:
            attribution_lines.append(ATTRIBUTION[key])
    for key in ("strongs-hebrew", "step-tbesg"):
        if key in lexicons:
            attribution_lines.append(ATTRIBUTION[key])
    if morphology:
        included.append("morphology:morphgnt (CC BY-SA 3.0)")
        attribution_lines.append(ATTRIBUTION["morphgnt"])
    for key in bibles + (["spaRV1909"] if ok("scripture:spaRV1909") else []) + lexicons + (["morphgnt"] if morphology else []):
        if key in NOTICE_SOURCES:
            shutil.copyfile(sources / NOTICE_SOURCES[key], content / Path(NOTICE_SOURCES[key]).name)
    with (notices / "CONTENT-NOTICES.md").open("a") as stream:
        stream.write("\n## Resources in this package\n\n")
        if ok("scripture:spaRV1909"):
            stream.write("- Reina-Valera 1909 (spaRV1909). Public domain (eBible.org); notice in `content/spaRV1909_about.htm`.\n")
        for line in attribution_lines:
            stream.write(f"- {line}\n")
    licenses = notices / "licenses"
    licenses.mkdir(exist_ok=True)
    for text in sorted((args.source / "packaging/licenses").glob("*.txt")):
        shutil.copyfile(text, licenses / text.name)
    for identifier in SPDX:
        candidate = args.licenses / "spdx" / f"{identifier}.txt"
        if candidate.is_file():
            shutil.copyfile(candidate, licenses / candidate.name)
    for package_name in PACKAGE_LICENSES + (["qt6-webengine"] if args.variant == "enabled" else []):
        folder = args.licenses / package_name
        if folder.is_dir():
            shutil.copytree(folder, licenses / package_name)
    for doc in sorted((args.source / "packaging/release-docs").glob("*.md")):
        shutil.copyfile(doc, package / doc.name)
    for legal in ("COPYING", "LICENSE.md"):
        shutil.copyfile(args.source / legal, package / legal)
    shutil.copyfile(args.source / "packaging/notices/ARTWORK-NOTICE.md", notices / "ARTWORK-NOTICE.md")
    shutil.copyfile(args.source / "packaging/notices/ARTWORK-PROVENANCE.md", notices / "ARTWORK-PROVENANCE.md")
    if args.qt_minimum:
        (package / "bin/qt-minimum").write_text(args.qt_minimum + "\n")
    shutil.copyfile(args.approvals, package / "RESOURCE-APPROVALS.json")
    for size in (48, 256):
        icon = package / f"share/icons/hicolor/{size}x{size}/apps/org.irongatelabs.Testament.png"
        icon.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run([args.tests / "sprint10-tests", "--export-icon", icon, str(size)], check=True)
    audit_held(package, morphology, josephus)
    # Record the binary's library needs with the build system's owning package and version, so
    # hosts can be checked (bin/testament-check-dependencies) and documentation stays accurate.
    needed = subprocess.run(["readelf", "-d", package / "bin/testament"], check=True, capture_output=True, text=True).stdout
    sonames = sorted(line.split("[", 1)[1].rstrip("]") for line in needed.splitlines() if "(NEEDED)" in line)
    lines = ["# SONAME  package  built-against-version"]
    for soname in sonames:
        lines.append(f"{soname}  {'  '.join(owning_package(soname))}")
    (package / "DEPENDENCIES-MANIFEST.txt").write_text("\n".join(lines) + "\n")
    probe = subprocess.run([args.tests / "sprint10-tests", "--probe-release", share], check=True,
                           capture_output=True, text=True).stdout
    (package / "RESOURCES.txt").write_text(probe)
    manifest = {"format": "testament-release-candidate", "version": args.version, "variant": args.variant,
                "license": "GPL-3.0-or-later (application code)", "included": included,
                "notIncluded": {key: row["status"] for key, row in approvals.items()
                                if key not in allowed and not (key == "pack:josephus" and josephus)}}
    (package / "RELEASE.json").write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n")
    files = sorted(p for p in package.rglob("*") if p.is_file() and p.name != "SHA256SUMS")
    (package / "SHA256SUMS").write_text("".join(f"{sha256(p)}  {p.relative_to(package)}\n" for p in files))
    shutil.rmtree(work)
    archive = args.output / f"{name}.tar.xz"
    with tarfile.open(archive, "w:xz", preset=6) as tar:
        tar.add(package, arcname=name)
    (args.output / f"{name}.tar.xz.sha256").write_text(f"{sha256(archive)}  {archive.name}\n")
    print(json.dumps({"package": str(package), "archive": str(archive), "bytes": archive.stat().st_size,
                      "sha256": sha256(archive), "included": included}))
    print(probe, end="")


if __name__ == "__main__":
    main()
