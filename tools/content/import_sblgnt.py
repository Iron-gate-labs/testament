#!/usr/bin/env python3
"""Stage SBLGNT v1.2 text and independently matched MorphGNT annotations."""
from collections import defaultdict
import hashlib
import os
from pathlib import Path
import re
import sqlite3
import tarfile
import tempfile
import xml.etree.ElementTree as ET

from import_ylt import ROOT
from import_web import BOOKS, require

SOURCE = ROOT / "resources/sources/sblgnt"
REV = "d7f35adca9ec410e1d1499c63b4dd989d76c8d4d"
PUBLISHER = "3db73c0966021a84376b274a15243c463bfc29cd4641530923d759d61173e872"
MORPH = "a4cc8ac8d5c5fc6e5c8a190ec9b2d00ab31e691f82e33fa0049e795d8cbcea0d"
NAMES = ("Matt Mark Luke John Acts Rom 1Cor 2Cor Gal Eph Phil Col 1Thess 2Thess "
         "1Tim 2Tim Titus Phlm Heb Jas 1Pet 2Pet 1John 2John 3John Jude Rev").split()
EDITION = "sblgnt"


def checked_archive(filename, digest):
    path = SOURCE / filename
    require(hashlib.sha256(path.read_bytes()).hexdigest() == digest, f"changed source: {filename}")
    return tarfile.open(path, "r:gz")


def member(archive, name):
    item = archive.getmember(name)
    require(item.isfile() and item.size < 5_000_000, f"invalid archive member: {name}")
    return archive.extractfile(item).read()


def load_sources():
    verses, tokens, audit = [], [], []
    with checked_archive("publisher.tar.gz", PUBLISHER) as pub, checked_archive("morphgnt-6.12.tar.gz", MORPH) as morph:
        prefix = f"SBLGNT-{REV}/data/sblgnt"
        for index, (name, (code, _)) in enumerate(zip(NAMES, BOOKS[-27:], strict=True), 1):
            plain = member(pub, f"{prefix}/text/{name}.txt").decode("utf-8-sig").splitlines()[1:]
            xml = member(pub, f"{prefix}/xml/{name}.xml")
            require(b"<!DOCTYPE" not in xml, "unexpected XML DTD")
            words = {}
            key = None
            for node in ET.fromstring(xml).iter():
                if node.tag == "verse-number":
                    ref = re.search(r" ([1-9]\d*):([1-9]\d*)$", node.attrib["id"])
                    require(ref is not None, f"unrecognized XML ID in {name}")
                    key = ref.groups()
                    require(key not in words, f"duplicate publisher reference: {name} {key}")
                    words[key] = []
                elif node.tag in ("w", "prefix", "suffix"):
                    require(key is not None and not len(node), "invalid XML text element")
                    words[key].append((node.tag, node.text or ""))
            mname, = [entry for entry in morph.getnames() if entry.startswith(f"sblgnt-6.12/{index+60}-")]
            morphology = defaultdict(list)
            for line in member(morph, mname).decode("utf-8").splitlines():
                fields = line.split()
                require(len(fields) == 7 and re.fullmatch(r"\d{6}", fields[0]) and
                        int(fields[0][:2]) == index and re.fullmatch(r"[A-Z1-3-]{8}", fields[2]),
                        f"invalid morphology record in {mname}")
                ref = tuple(str(int(value)) for value in (fields[0][2:4], fields[0][4:6]))
                require(ref in words, f"unknown morphology reference: {name} {ref}")
                morphology[ref].append(fields[1:])
            seen = set()
            matched = 0
            for line in plain:
                ref, text = line.split("\t", 1)
                book, label = ref.split()
                key = tuple(label.split(":"))
                require(book == name and key in words and key not in seen, f"unqualified reference: {ref}")
                seen.add(key)
                ordered = words[key]
                word_list = [value for tag, value in ordered if tag == "w"]
                # XML encodes spacing and punctuation separately. Compare semantic text
                # and editorial symbols with spaces removed; store the plain text unchanged.
                compact = lambda value: "".join(value.split())
                reconstructed = "".join(value for _, value in ordered)
                require(compact(text) == compact(reconstructed), f"publisher text disagreement: {ref}")
                annotations = morphology.get(key, [])
                published_tags_match = [row[3] for row in annotations] == word_list
                matched += published_tags_match
                chapter, verse = key
                order = len(verses) + 1
                verses.append((code, int(chapter), verse, order, text))
                for position, surface in enumerate(word_list, 1):
                    pos, parsing, _, _, normalized, lemma = annotations[position-1] if published_tags_match else ("",)*6
                    tokens.append((order, position, surface, pos, parsing, normalized, lemma))
            require(seen == words.keys(), f"publisher coverage mismatch: {name}")
            audit.append((code, len({c for c, _ in seen}), len(seen), matched))
    return verses, tokens, audit


def build(base, output):
    require(not output.exists(), "refusing to overwrite snapshot")
    verses, tokens, audit = load_sources()
    chapters = sum(row[1] for row in audit)
    require(len(audit) == 27 and chapters == 260, "incomplete Greek New Testament")
    print(f"Books {len(audit)}, chapters {chapters}, verses {len(verses)}, words {len(tokens)}, "
          f"matched morphology verses {sum(row[3] for row in audit)}, annotated words {sum(bool(row[-1]) for row in tokens)}")
    for row in audit:
        print(*row)
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        stage = Path(tmp)/"scripture.sqlite"
        with sqlite3.connect(base.as_uri()+"?mode=ro", uri=True) as original, sqlite3.connect(stage) as db:
            original.backup(db)
            db.execute("PRAGMA foreign_keys=ON")
            db.executescript("""
                CREATE TABLE original_tokens(
                  verse_id INTEGER NOT NULL REFERENCES verses(id) ON DELETE CASCADE,
                  position INTEGER NOT NULL CHECK(position>0), surface TEXT NOT NULL,
                  pos TEXT NOT NULL, morphology TEXT NOT NULL, normalized TEXT NOT NULL,
                  lemma TEXT NOT NULL, PRIMARY KEY(verse_id,position)
                ) WITHOUT ROWID;
                CREATE INDEX original_token_lemma ON original_tokens(lemma) WHERE lemma<>'';
            """)
            db.execute("INSERT INTO translations VALUES(?,?,?,?,?,?)",
                       (EDITION, "SBL Greek New Testament", "SBLGNT v1.2 · MorphGNT v6.12",
                        "Text CC BY 4.0 · Morphology CC BY-SA 3.0", "https://github.com/Faithlife/SBLGNT",
                        "SBL Greek New Testament © 2010 Society of Biblical Literature and Logos Bible Software. "
                        "MorphGNT SBLGNT Edition v6.12, https://doi.org/10.5281/zenodo.376200."))
            previous_id = db.execute("SELECT MAX(id) FROM verses").fetchone()[0]
            db.executemany("INSERT INTO verses(translation_id,book_code,chapter,verse_label,source_order,text) "
                           "VALUES(?,?,?,?,?,?)", ((EDITION,*row) for row in verses))
            ids = dict(db.execute("SELECT source_order,id FROM verses WHERE translation_id=?", (EDITION,)))
            db.executemany("INSERT INTO original_tokens VALUES(?,?,?,?,?,?,?)",
                           ((ids[number], *row) for number, *row in tokens))
            db.executemany("INSERT INTO import_manifest VALUES(?,?,?)",
                           [(EDITION,"publisher.tar.gz",PUBLISHER), (EDITION,"morphgnt-6.12.tar.gz",MORPH)])
            db.execute("INSERT INTO verse_fts(verse_fts) VALUES('rebuild')")
            db.execute("INSERT INTO verse_fts(verse_fts,rank) VALUES('integrity-check',1)")
            query = "SELECT * FROM verses WHERE id<=? ORDER BY id"
            require(db.execute(query,(previous_id,)).fetchall() == original.execute(query,(previous_id,)).fetchall(),
                    "earlier editions changed")
            require(db.execute("SELECT book_code,chapter,verse_label,source_order,text FROM verses "
                               "WHERE translation_id=? ORDER BY source_order", (EDITION,)).fetchall() == verses,
                    "stored Greek differs from publisher plain text")
            require(db.execute("PRAGMA integrity_check").fetchall() == [("ok",)] and
                    not db.execute("PRAGMA foreign_key_check").fetchall(), "integrity check failed")
        os.link(stage, output)


if __name__ == "__main__":
    folder = ROOT/"data/scripture"
    build(folder/"scripture-web-asv-ylt-darby-webster.sqlite", folder/"scripture-sprint05.sqlite")
