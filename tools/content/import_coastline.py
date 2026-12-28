#!/usr/bin/env python3
"""Convert the pinned Natural Earth PolyLine geometry to bounded JSON."""
import hashlib
import json
import os
import struct
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "resources/sources/natural-earth/ne_110m_coastline.zip"
SHA256 = "664449b39070027e882abb295974d182afec18ca21107273d17e9e8bf6f64817"


def polylines(data):
    if len(data) < 100 or struct.unpack_from(">i", data)[0] != 9994:
        raise ValueError("invalid shapefile header")
    if struct.unpack_from(">i", data, 24)[0] * 2 != len(data) or struct.unpack_from("<ii", data, 28) != (1000, 3):
        raise ValueError("invalid shapefile format or length")
    start = 100
    while start < len(data):
        _, words = struct.unpack_from(">ii", data, start)
        length = words * 2
        record = data[start+8:start+8+length]
        if length < 44 or len(record) != length or struct.unpack_from("<i", record)[0] != 3:
            raise ValueError("invalid PolyLine record")
        parts, count = struct.unpack_from("<ii", record, 36)
        if not 1 <= parts <= count <= 20000 or length != 44 + 4 * parts + 16 * count:
            raise ValueError("invalid parts or points")
        cuts = struct.unpack_from(f"<{parts}i", record, 44) + (count,)
        if cuts[0] != 0 or any(b-a < 2 for a, b in zip(cuts, cuts[1:])):
            raise ValueError("invalid PolyLine partition")
        points = list(struct.iter_unpack("<dd", record[44+4*parts:]))
        if any(not (-180.000001 <= x <= 180.000001 and -90 <= y <= 90) for x, y in points):
            raise ValueError("invalid coastline coordinates")
        # The source has four floating-point overshoots within 1 microdegree of the antimeridian.
        display_points = [(max(-180, min(180, x)), y) for x, y in points]
        for a, b in zip(cuts, cuts[1:]):
            yield display_points[a:b]
        start += 8 + length


if __name__ == "__main__":
    if hashlib.sha256(SOURCE.read_bytes()).hexdigest() != SHA256:
        raise SystemExit("unexpected coastline snapshot")
    with zipfile.ZipFile(SOURCE) as archive:
        if archive.read("ne_110m_coastline.VERSION.txt").strip() != b"4.1.0":
            raise SystemExit("unexpected coastline version")
        info = archive.getinfo("ne_110m_coastline.shp")
        if info.file_size > 300000:
            raise SystemExit("coastline geometry too large")
        paths = list(polylines(archive.read(info)))
    destination = ROOT / "resources/research/natural-earth-coastline.json"
    with tempfile.TemporaryDirectory(dir=destination.parent) as temp:
        staged = Path(temp) / "coastline"
        staged.write_text(json.dumps({"version": "4.1.0", "polylines": paths}, separators=(",", ":")))
        os.link(staged, destination)
    print(f"{len(paths)} polylines, {sum(map(len, paths))} vertices")
