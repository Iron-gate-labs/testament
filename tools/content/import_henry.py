#!/usr/bin/env python3
"""Build the commentary database: Matthew Henry, Commentary on the Whole Bible, volumes I-VI (CCEL ThML).

Only this work is read. Article identifiers start at 3965, as in every earlier Testament release, so
that saved research references keep pointing at the same article.
"""
import hashlib
import os
import re
import sqlite3
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path

from import_openbible import CODES

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "resources/sources/ccel"
FIRST_ID = 3965
HENRY = "6eb946647f806f46129001f83013d65c51e40ac59b939ac1c51404aa50375971"
BOOKS = {"Gen":"GEN", "Ex":"EXO", "Lev":"LEV", "Num":"NUM", "Deu":"DEU"}

VOLUMES = {
    2: ("673fcb4168ad946ab1e6923c0e331cc61e4adca4498fc0ee34cf1507285aa2f7",
        "Jos:JOS Jud:JDG Ru:RUT iSam:1SA iiSam:2SA iKi:1KI iiKi:2KI iCh:1CH iiCh:2CH Ez:EZR Neh:NEH Esth:EST"),
    3: ("8ba9779eba5d326acbfc9acaccf2ea1fa2d6b5c48b03ab86fc5e80b0bfa5b17e",
        "Job:JOB Ps:PSA Prov:PRO Ec:ECC Song:SNG"),
    4: ("7b6ea0800caa1daab6b0c807f5b95c7567fb5d880290bbe91d848048a80486b2",
        "Is:ISA Jer:JER Lam:LAM Ez:EZK Dan:DAN Hos:HOS Joel:JOL Amos:AMO Obad:OBA Jonah:JON Mic:MIC Nah:NAM Hab:HAB Zeph:ZEP Hag:HAG Zech:ZEC Mal:MAL"),
    5: ("8b0853b116e9a68215a594bafe29f45502d4c766e1f128cbf5fb050f45cf2518",
        "Matt:MAT Mark:MRK Luke:LUK John:JHN"),
    6: ("296195d09d4fbb1e7516ea77c100dbc87ce37542c3109f9f570c3cf155b594c1",
        "Acts:ACT Rom:ROM iCor:1CO iiCor:2CO Gal:GAL Eph:EPH Phi:PHP Col:COL iTh:1TH iiTh:2TH iTim:1TI iiTim:2TI Tit:TIT Phm:PHM Heb:HEB Jam:JAS iPet:1PE iiPet:2PE iJo:1JN iiJo:2JN iiiJo:3JN Ju:JUD Rev:REV"),
}

def read(file, digest):
    raw = (SOURCE / file).read_bytes()
    if hashlib.sha256(raw).hexdigest() != digest:
        raise ValueError("unexpected source bytes")
    root = ET.fromstring(raw)
    rights = root.find(".//DC.Rights")
    if root.tag != "ThML" or rights is None or "public domain" not in (rights.text or "").lower():
        raise ValueError("missing public-domain declaration")
    return root


def text(node):
    out = [node.text or ""]
    for child in node:
        if child.tag in ("p", "h1", "h2", "h3", "h4", "blockquote", "br"):
            out += ["\n\n", text(child), "\n\n"]
        else:
            out.append(text(child))
        out.append(child.tail or "")
    return "".join(out)


def body(node):
    return "\n\n".join(" ".join(p.split()) for p in re.split(r"\n\s*\n", text(node)) if p.strip())


def commentary(root):
    for book in root.iter("div1"):
        code = BOOKS.get(book.get("id"))
        if not code:
            continue
        for section in book.findall("div2"):
            if not section.attrib["title"].startswith("Chapter "):
                continue
            refs = list(dict.fromkeys(item.get("osisRef","") for item in section.iter("scripCom")))
            match = re.fullmatch(r"Bible:[A-Za-z]+\.(\d+)", refs[0]) if refs else None
            if not match:
                raise ValueError(f"no explicit chapter marking: {section.attrib['id']}")
            yield ("henry", section.attrib["id"], book.attrib["title"] + " " + match[1],
                   body(section), code, int(match[1]), "\n".join(refs))


def section_rows(volume, root, books):
    for book in root.iter("div1"):
        code = books.get(book.get("id"))
        if not code:
            continue
        sections = [s for s in book.findall("div2") if s.attrib["title"].lower().startswith(("chapter ", "psalm "))]
        for chapter, section in enumerate(sections, 1):
            refs = list(dict.fromkeys(item.get("osisRef", "") for item in section.iter("scripCom")))
            marker = re.match(r"^Bible:([1-3]?[A-Za-z]+)\.(\d+)(?:\.|$)", refs[0]) if refs else None
            # These two printed chapter headings and section bodies identify the chapter.
            # The machine-readable CCEL citations are shifted and are stored as supplied.
            heading = {(2, "2CH", 28): "XXVIII", (2, "2CH", 29): "XXIX"}.get((volume, code, chapter))
            heading_verified = heading and section.attrib["title"] == f"Chapter {heading}" and (
                section.findtext("h3") or "").strip() == f"CHAP. {heading}."
            if not heading_verified and (not marker or int(marker[2]) != chapter or CODES.get(marker[1], (0, ""))[1] != code):
                raise ValueError(f"unqualified chapter {volume} {code} {chapter}: {refs[:2]}")
            content = body(section)
            if not content:
                raise ValueError(f"empty commentary section {section.attrib['id']}")
            yield ("henry", f"v{volume}:" + section.attrib["id"], f"{book.attrib['title']} {chapter}",
                   content, code, chapter, "\n".join(filter(None, refs)))


def build(path):
    with sqlite3.connect((ROOT / "data/scripture/scripture.sqlite").as_uri() + "?mode=ro", uri=True) as scriptures:
        canonical = set(scriptures.execute("SELECT DISTINCT book_code,chapter FROM verses"))
    articles = list(commentary(read("mhc1.xml", HENRY)))
    if len(articles) != 187:
        raise ValueError(f"unexpected volume I coverage: {len(articles)}")
    for volume, (digest, identifiers) in VOLUMES.items():
        articles.extend(section_rows(volume, read(f"mhc{volume}.xml", digest),
                                     dict(pair.split(":") for pair in identifiers.split())))
    if len(articles) != len(canonical) or {(row[4], row[5]) for row in articles} != canonical:
        raise ValueError("coverage differs from the 66-book chapter inventory")
    combined = hashlib.sha256((HENRY + "".join(d for d, _ in VOLUMES.values())).encode()).hexdigest()
    with sqlite3.connect(path) as db:
        db.executescript("""
          PRAGMA application_id=1414746167;
          PRAGMA user_version=1;
          PRAGMA foreign_keys=ON;
          CREATE TABLE sources(id TEXT PRIMARY KEY,title TEXT NOT NULL, author TEXT NOT NULL,
                edition TEXT NOT NULL, license TEXT NOT NULL, url TEXT NOT NULL, digest TEXT NOT NULL);
          CREATE TABLE articles(id INTEGER PRIMARY KEY, module TEXT NOT NULL REFERENCES sources(id),
                publisher_id TEXT NOT NULL,title TEXT NOT NULL,body TEXT NOT NULL,book TEXT NOT NULL,
                chapter INTEGER NOT NULL,source_refs TEXT NOT NULL, UNIQUE(module,publisher_id));
          CREATE INDEX article_chapter ON articles(module,book,chapter);
          CREATE VIRTUAL TABLE article_fts USING fts5(title,body,content=articles,content_rowid=id);
        """)
        db.execute("INSERT INTO sources VALUES(?,?,?,?,?,?,?)",
                   ("henry", "Commentary on the Whole Bible", "Matthew Henry", "Volumes I–VI • CCEL ThML",
                    "Public domain", "https://www.ccel.org/ccel/henry/mhc.html", combined))
        db.executemany("INSERT INTO articles VALUES(?,?,?,?,?,?,?,?)",
                       ((FIRST_ID + n, *row) for n, row in enumerate(articles)))
        db.execute("INSERT INTO article_fts(article_fts) VALUES('rebuild')")
        db.execute("INSERT INTO article_fts(article_fts,rank) VALUES('integrity-check',1)")
        if db.execute("PRAGMA integrity_check").fetchall() != [("ok",)] or db.execute("PRAGMA foreign_key_check").fetchall():
            raise ValueError("database integrity failure")
    print(f"{len(articles)} commentary chapters")


if __name__ == "__main__":
    output = ROOT / "data/datasets/ccel-reference.sqlite"
    if output.exists():
        raise SystemExit("Move the existing database before rebuilding.")
    with tempfile.TemporaryDirectory(dir=output.parent) as staged:
        path = Path(staged) / "reference.sqlite"
        build(path)
        os.link(path, output)
