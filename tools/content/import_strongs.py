#!/usr/bin/env python3
"""Stage Strong's lexicons from two pinned publisher XML editions."""
import hashlib
import os
import sqlite3
import tempfile
import unicodedata
import xml.etree.ElementTree as ET
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "resources/sources/strongs"
XML_LANG = "{http://www.w3.org/XML/1998/namespace}lang"
EDITIONS = [
    ("strongs-greek", "strongsgreek.xml", "Strong’s Greek Dictionary in XML • Ulrik Sandborg-Petersen",
     "dd6758b82f46b620804a8ea677d715844679eea1", "CC0 1.0",
     "https://github.com/morphgnt/strongs-dictionary-xml",
     "91474213b208a4e487d35f85c10e5c90737acc69082dad15dec5431406003545", 5624),
    ("strongs-hebrew", "HebrewStrong.xml", "Open Scriptures Hebrew Bible Project",
     "21c9add13bc727d3a951361778e97e3ff7afd1ce", "CC BY 4.0 (XML edition)",
     "https://github.com/openscriptures/HebrewLexicon",
     "a628f4f89f8bdaf2483fd3faf1abc8653cc6717758dfc9f24beb7571d9bdd0c4", 8674),
]


def fold(value):
    return "".join(c for c in unicodedata.normalize("NFD", value.casefold())
                   if not unicodedata.category(c).startswith("M"))


def value(element):
    if element is None:
        return ""
    parts = [element.text or ""]
    for child in element:
        if child.tag == "strongsref":
            prefix = {"GREEK": "G", "HEBREW": "H"}.get(child.get("language"), "")
            parts.append(prefix + child.get("strongs", ""))
        elif child.tag == "greek":
            parts.append(child.get("unicode", ""))
        elif child.tag == "w" and child.get("src"):
            parts.append(child.get("src"))
        else:
            parts.append(value(child))
        parts.append(child.tail or "")
    return " ".join("".join(parts).split())


def rows(source_id, data):
    root = ET.fromstring(data)
    for node in root.iter():
        node.tag = node.tag.rsplit("}", 1)[-1]
    for entry in root.iter("entry"):
        if source_id == "strongs-greek":
            identifier = "G" + str(int(entry.attrib["strongs"]))
            word = entry.find("greek")
            script = word.get("unicode", "") if word is not None else ""
            translit = word.get("translit", "") if word is not None else ""
            language = "Greek"
            morphology = ""
            definition, origin, gloss = (value(entry.find(tag)) for tag in ("strongs_def", "strongs_derivation", "kjv_def"))
        else:
            identifier = entry.attrib["id"]
            word = entry.find("w")
            script = value(word)
            translit = word.get("xlit", "")
            language = {"heb": "Hebrew", "arc": "Aramaic", "x-pn": "Proper name"}[word.attrib[XML_LANG]]
            morphology = word.get("pos", "")
            definition, origin, gloss = (value(entry.find(tag)) for tag in ("meaning", "source", "usage"))
        yield (identifier, source_id, language, script, translit, morphology, definition, origin, gloss,
               fold(script + " " + translit + " " + definition + " " + gloss))


def build(database):
    counts = Counter()
    with sqlite3.connect(database) as db:
        db.executescript("""
            PRAGMA application_id=1414746166;
            PRAGMA user_version=1;
            PRAGMA foreign_keys=ON;
            CREATE TABLE editions(id TEXT PRIMARY KEY, attribution TEXT NOT NULL, version TEXT NOT NULL,
                                  license TEXT NOT NULL, url TEXT NOT NULL, sha256 TEXT NOT NULL);
            CREATE TABLE entries(id TEXT PRIMARY KEY, edition TEXT NOT NULL REFERENCES editions(id),
                language TEXT NOT NULL, lemma TEXT NOT NULL, transliteration TEXT NOT NULL, morphology TEXT NOT NULL,
                definition TEXT NOT NULL, derivation TEXT NOT NULL, gloss TEXT NOT NULL, search_text TEXT NOT NULL);
            CREATE INDEX lexicon_language ON entries(language);
        """)
        for source_id, file, attribution, version, license_name, url, digest, expected in EDITIONS:
            data = (SOURCE / file).read_bytes()
            if hashlib.sha256(data).hexdigest() != digest:
                raise ValueError("lexicon digest differs from pinned edition")
            db.execute("INSERT INTO editions VALUES(?,?,?,?,?,?)", (source_id, attribution, version, license_name, url, digest))
            incoming = list(rows(source_id, data))
            if len(incoming) != expected:
                raise ValueError("lexicon entry count mismatch")
            db.executemany("INSERT INTO entries VALUES(?,?,?,?,?,?,?,?,?,?)", incoming)
            counts.update(entry[2] for entry in incoming)
        if db.execute("PRAGMA integrity_check").fetchall() != [("ok",)] or db.execute("PRAGMA foreign_key_check").fetchall():
            raise ValueError("lexicon integrity failure")
    print(dict(counts))


if __name__ == "__main__":
    destination = ROOT / "data/datasets/strongs-lexicon.sqlite"
    if destination.exists():
        raise SystemExit("Move existing database before rebuilding.")
    with tempfile.TemporaryDirectory(dir=destination.parent) as folder:
        staged = Path(folder) / "lexicon"
        build(staged)
        os.link(staged, destination)
