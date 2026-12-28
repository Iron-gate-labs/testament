# Building the Testament library

`build-content.py` builds every database from the files in `resources/sources`. `resources/SOURCES.tsv` lists the large files with their size, SHA-256, terms and upstream address. The build stops if any file differs.

| Step | Script | Result |
| --- | --- | --- |
| Bibles | `import_web.py`, `import_asv.py`, `import_ylt.py`, `import_darby.py`, `import_webster.py`, `import_sblgnt.py`, `import_oshb_reader.py`, `import_segond.py`, `import_vpl.py` | `data/scripture/`, `data/release/scripture.sqlite` |
| Lexicons | `import_strongs.py`, `import_step_greek.py` | `data/datasets/strongs-lexicon.sqlite`, `data/release/lexicon.sqlite` |
| Commentary | `import_henry.py` | `data/datasets/ccel-reference.sqlite` |
| Cross-references and Atlas | `import_openbible.py`, `import_openbible_atlas.py` | `data/datasets/openbible-*.sqlite` |
| Josephus | `build_josephus.py`, `../prepare-josephus.py` | `data/release/josephus/` |

Each Bible is added to a copy of the previous database, and the test suite uses those steps. `tools/assemble-release.py` adds the Reina-Valera 1909 through Testament's own installer. `import_coastline.py` produced `resources/research/natural-earth-coastline.json`, which is included.

## If you have a Git checkout

Copy the large files from the source archive of the same release:

```sh
python3 tools/content/fetch-sources.py testament-<version>-src.tar.xz
```

You can also download each file from its upstream address and place it at the listed path. Publishers regenerate some downloads, so a new download may not match the pinned checksum. The source archive always does.
