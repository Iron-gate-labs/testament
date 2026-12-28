#!/usr/bin/env python3
"""Convert Project Gutenberg eBook #2848 (Josephus, Antiquities, Whiston) to a draft resource pack.

tools/prepare-josephus.py then adds the Project Gutenberg notice and the complete license, which are
required before the pack may be distributed.
"""
import base64
import hashlib
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "resources/sources/gutenberg/2848.txt"
DIGEST = "a95ef77f4a3c57b71e23548623e144783cb23a2fcd45659438dab14706ae1ded"
sha = lambda data: hashlib.sha256(data).hexdigest()


def convert():
    raw = SOURCE.read_bytes()
    if sha(raw) != DIGEST:
        raise SystemExit("Josephus source differs from the pinned eBook revision")
    book_links=("Genesis 1","Genesis 42","Exodus 19","Numbers 13","Joshua 1","1 Samuel 8","1 Samuel 16","1 Kings 1",
                "1 Kings 18","2 Kings 17","Ezra 1","Daniel 11","Daniel 11","Daniel 11","Matthew 2","Matthew 2",
                "Matthew 2","Luke 3","Acts 12","Acts 24")
    source_url="https://www.gutenberg.org/ebooks/2848"
    text=raw.decode("utf-8-sig").lstrip("\ufeff").replace("\r\n","\n")
    start=re.search(r"^\*\*\* START OF THE PROJECT GUTENBERG.*$",text,re.M)
    end=re.search(r"^\*\*\* END OF THE PROJECT GUTENBERG.*$",text,re.M)
    assert start and end
    body=text[start.end():end.start()].strip()
    romans=["I","II","III","IV","V","VI","VII","VIII","IX","X","XI","XII","XIII","XIV","XV","XVI","XVII","XVIII","XIX","XX"]
    matches=list(re.finditer(r"^BOOK ([IVX]+)\.",body,re.M))
    first=[m for m in matches if m.group(1)=="I"][1]
    segments=[]
    offset=first.start()-1
    for roman in romans:
        next_book=next(m for m in matches if m.start()>offset and m.group(1)==roman)
        offset=next_book.start()
        segments.append(offset)
    parts=[(0,"Contents and preface",body[:segments[0]].strip(),"")]
    for index,start_book in enumerate(segments):
        stop=segments[index+1] if index+1<len(segments) else len(body)
        parts.append((index+1,"Book "+romans[index],body[start_book:stop].strip(),book_links[index]))
    resources=[]
    for index,title,body_text,reference in parts:
        note=f"Flavius Josephus • William Whiston, translator\nProject Gutenberg ebook #2848\n"
        if reference:
            note+=f"Editorial reading reference: {reference}:1\n"
        data=(note+"\n"+body_text+"\n").encode()
        assert len(data)<=2*1024*1024
        manifest={"version":1,"type":"utf8-text","id":f"josephus-antiquities-{index:02}",
                  "category":"Historical resources","name":"Antiquities of the Jews — "+title,
                  "edition":"Project Gutenberg eBook 2848, 2024-01-30 revision","language":"English",
                  "publisher":"Project Gutenberg","source":source_url,"license":"Public domain in the United States; Project Gutenberg terms for the source copy retained separately.",
                  "attribution":"Flavius Josephus; translated by William Whiston. Digital edition prepared by David Reed and David Widger.",
                  "description":"Historical work in the Whiston translation; chapter links are editorial context.",
                  "resourceVersion":"2024-01-30","redistribution":"review","payload":"text.txt","sha256":sha(data)}
        resources.append({"manifest":manifest,"size":len(data),"data":base64.b64encode(data).decode()})
    pack={"format":"testament-resource-pack","version":2,"id":"josephus-antiquities",
          "title":"Antiquities of the Jews — Whiston","publisher":"Project Gutenberg",
          "description":"Optional offline review of the 20-book work and front matter.","packVersion":"1",
          "created":"2026-12-03","resources":resources}
    return pack


if __name__ == "__main__":
    Path(sys.argv[1]).write_text(json.dumps(convert(), ensure_ascii=False, separators=(",", ":")), encoding="utf-8")
