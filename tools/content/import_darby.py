#!/usr/bin/env python3
from import_ylt import ROOT, build_snapshot

if __name__ == "__main__":
    base = ROOT / "data/scripture/scripture-web-asv-ylt.sqlite"
    build_snapshot(base, base.with_name("scripture-web-asv-ylt-darby.sqlite"),
                   ROOT / "resources/sources/darby/engDBY_vpl.zip",
                   "7eb1df2a434f5bbd831591aa96c08e94b900b1458fda74ccf1d1739d5af73619",
                   "engDBY", "Darby Translation", "https://ebible.org/find/show.php?id=engDBY", 31099)
