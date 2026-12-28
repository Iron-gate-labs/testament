#!/usr/bin/env python3
"""Add the eBible.org Noah Webster Bible."""
from import_ylt import ROOT, build_snapshot

if __name__ == "__main__":
    base = ROOT / "data/scripture/scripture-web-asv-ylt-darby.sqlite"
    build_snapshot(base, base.with_name("scripture-web-asv-ylt-darby-webster.sqlite"),
                   ROOT / "resources/sources/webster/engwebster_vpl.zip",
                   "402240da209b017c67a31b63773b42471ef7e2513aa76ef067f34af907537270",
                   "engwebster", "Noah Webster Bible",
                   "https://ebible.org/find/show.php?id=engwebster", 31102)
