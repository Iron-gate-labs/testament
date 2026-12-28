#!/usr/bin/env python3
"""Stage the public-domain eBible.org Louis Segond 1910 edition."""
from import_ylt import ROOT, build_snapshot

if __name__ == "__main__":
    folder = ROOT / "data/scripture"
    build_snapshot(folder/"scripture-sprint05-oshb.sqlite", folder/"scripture-sprint05-segond.sqlite",
                   ROOT/"resources/sources/segond/fraLSG_vpl.zip",
                   "fcdeac5aa1ebf857835a41bfa11f8fe5685c31ea602418a2998d4c870488f54b",
                   "fraLSG", "Louis Segond 1910", "https://ebible.org/details.php?id=fraLSG", 31170, "foi")
