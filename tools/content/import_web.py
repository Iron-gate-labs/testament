#!/usr/bin/env python3
"""Import the World English Bible: read XML, cross-check the verse-per-line text, publish SQLite."""
import argparse, hashlib, io, re, sqlite3, tempfile, os, zipfile
from pathlib import Path
import xml.etree.ElementTree as ET

BOOKS = '''GEN|Genesis
EXO|Exodus
LEV|Leviticus
NUM|Numbers
DEU|Deuteronomy
JOS|Joshua
JDG|Judges
RUT|Ruth
1SA|1 Samuel
2SA|2 Samuel
1KI|1 Kings
2KI|2 Kings
1CH|1 Chronicles
2CH|2 Chronicles
EZR|Ezra
NEH|Nehemiah
EST|Esther
JOB|Job
PSA|Psalms
PRO|Proverbs
ECC|Ecclesiastes
SNG|Song of Solomon
ISA|Isaiah
JER|Jeremiah
LAM|Lamentations
EZK|Ezekiel
DAN|Daniel
HOS|Hosea
JOL|Joel
AMO|Amos
OBA|Obadiah
JON|Jonah
MIC|Micah
NAM|Nahum
HAB|Habakkuk
ZEP|Zephaniah
HAG|Haggai
ZEC|Zechariah
MAL|Malachi
MAT|Matthew
MRK|Mark
LUK|Luke
JHN|John
ACT|Acts
ROM|Romans
1CO|1 Corinthians
2CO|2 Corinthians
GAL|Galatians
EPH|Ephesians
PHP|Philippians
COL|Colossians
1TH|1 Thessalonians
2TH|2 Thessalonians
1TI|1 Timothy
2TI|2 Timothy
TIT|Titus
PHM|Philemon
HEB|Hebrews
JAS|James
1PE|1 Peter
2PE|2 Peter
1JN|1 John
2JN|2 John
3JN|3 John
JUD|Jude
REV|Revelation'''
BOOKS = [tuple(x.split('|')) for x in BOOKS.splitlines()]
def require(ok, msg):
    if not ok: raise ValueError(msg)
ARCHIVE_DIGEST = "8970a1482027f9417305ed3a4ff5166548fb36ad2dcdad29c041de294c3ac506"
def digest(data): return hashlib.sha256(data).hexdigest()
def main():
    p=argparse.ArgumentParser(); p.add_argument('--root',type=Path,default=Path(__file__).resolve().parents[2]); a=p.parse_args()
    src=a.root/'resources/sources/web'; out=a.root/'data/scripture/scripture.sqlite'
    raw=(src/'engwebp_vpl.zip').read_bytes()
    require(digest(raw)==ARCHIVE_DIGEST,'WEB archive differs from the pinned edition')
    names=('engwebp_vpl.xml','engwebp_vpl.txt','engwebp_about.htm')
    with zipfile.ZipFile(io.BytesIO(raw)) as archive:
        for n in names: require(archive.getinfo(n).file_size<12_000_000,f'Oversized {n}')
        files={n:archive.read(n) for n in names}
    xml,txt,about=(files[n] for n in names)
    require(not out.exists(), f'Refusing to overwrite {out}')
    root=ET.fromstring(xml); require(root.tag=='verseFile','Unexpected XML root')
    rows=[]; seen=set(); order=[]
    for e in root:
        require(e.tag=='v' and not len(e),'Unexpected XML element')
        b,c,v=(e.attrib[k] for k in ('b','c','v'))
        require(c.isdecimal() and re.fullmatch(r'[0-9]+(?:[a-z]|-[0-9]+[a-z]?)?',v),f'Unsupported reference: {b} {c}:{v}')
        key=(b,int(c),v); require(key not in seen,f'Duplicate {key}'); seen.add(key)
        if not order or order[-1]!=b: order.append(b)
        rows.append((*key,e.text or ''))
    require(order==[b for b,n in BOOKS],f'Unexpected book sequence: {order}')
    lines=txt.decode('utf-8-sig').splitlines(); plain=[]
    for i,line in enumerate(lines,1):
        m=re.fullmatch(r'(\S+) (\d+):(\S+) (.*)',line)
        require(m is not None,f'Unrecognized text line {i}')
        b,c,v,t=m.groups(); plain.append(({'SOL': 'SNG', 'EZE': 'EZK', 'JOE': 'JOL', 'NAH': 'NAM', 'MAR': 'MRK', 'JOH': 'JHN', 'PHI': 'PHP', 'JAM': 'JAS', '1JO': '1JN', '2JO': '2JN', '3JO': '3JN'}.get(b,b),int(c),v,t))
    require(len(plain)==len(rows),f'Count mismatch: {len(plain)} vs {len(rows)}')
    for i,(x,y) in enumerate(zip(rows,plain),1):
        require(x[:3]==y[:3] and x[3].rstrip()==y[3].rstrip(),f'XML/text mismatch at record {i}: {x[:3]} vs {y[:3]}')
    out.parent.mkdir(parents=True,exist_ok=True)
    fd,tmp=tempfile.mkstemp(prefix='.scripture-',suffix='.sqlite',dir=out.parent); os.close(fd)
    try:
        with sqlite3.connect(tmp) as db:
            db.executescript('''PRAGMA foreign_keys=ON; PRAGMA user_version=1;
CREATE TABLE translations(id TEXT PRIMARY KEY,name TEXT NOT NULL,edition TEXT NOT NULL,license TEXT NOT NULL,source TEXT NOT NULL,about_html TEXT NOT NULL);
CREATE TABLE books(code TEXT PRIMARY KEY,name TEXT NOT NULL,testament TEXT NOT NULL,canonical_order INTEGER UNIQUE NOT NULL);
CREATE TABLE verses(id INTEGER PRIMARY KEY,translation_id TEXT NOT NULL REFERENCES translations(id),book_code TEXT NOT NULL REFERENCES books(code),chapter INTEGER NOT NULL CHECK(chapter>0),verse_label TEXT NOT NULL,source_order INTEGER NOT NULL,text TEXT NOT NULL,UNIQUE(translation_id,book_code,chapter,verse_label),UNIQUE(translation_id,source_order));
CREATE INDEX chapter_lookup ON verses(translation_id,book_code,chapter,source_order);
CREATE TABLE import_manifest(translation_id TEXT REFERENCES translations(id),filename TEXT,sha256 TEXT NOT NULL,PRIMARY KEY(translation_id,filename));
CREATE VIRTUAL TABLE verse_fts USING fts5(text,content='verses',content_rowid='id');
''')
            db.execute('INSERT INTO translations VALUES(?,?,?,?,?,?)',('engwebp','World English Bible','2020 stable text','Public domain; World English Bible is a trademark of eBible.org','https://ebible.org/details.php?id=engwebp',about.decode('utf-8')))
            db.executemany('INSERT INTO books VALUES(?,?,?,?)',[(b,n,'OT' if i<=39 else 'NT',i) for i,(b,n) in enumerate(BOOKS,1)])
            db.executemany('INSERT INTO verses(translation_id,book_code,chapter,verse_label,source_order,text) VALUES(?,?,?,?,?,?)',[('engwebp',b,c,v,i,t) for i,(b,c,v,t) in enumerate(rows,1)])
            db.executemany('INSERT INTO import_manifest VALUES(?,?,?)',[('engwebp',n,digest(files[n])) for n in names])
            db.execute("INSERT INTO verse_fts(verse_fts) VALUES('rebuild')")
            db.execute("INSERT INTO verse_fts(verse_fts,rank) VALUES('integrity-check',1)")
            require(db.execute('PRAGMA integrity_check').fetchall()==[('ok',)],'Integrity check failed')
            require(not db.execute('PRAGMA foreign_key_check').fetchall(),'Foreign key check failed')
            require(db.execute('SELECT count(*) FROM verses').fetchone()[0]==len(rows),'Database count mismatch')
            chapters=db.execute('SELECT count(*) FROM (SELECT DISTINCT book_code,chapter FROM verses)').fetchone()[0]
            hits=db.execute('SELECT count(*) FROM verse_fts WHERE verse_fts MATCH ?',('"faith"',)).fetchone()[0]
            require(hits>0,'Search smoke test failed')
        os.link(tmp,out)
        print(f'PASS: {len(order)} books, {chapters} chapters, {len(rows)} verse records')
        print(f'PASS: XML/VPL agreement, database integrity, foreign keys, FTS5 ({hits} faith matches)')
        print(out)
    finally:
        Path(tmp).unlink(missing_ok=True)
if __name__=='__main__': main()
