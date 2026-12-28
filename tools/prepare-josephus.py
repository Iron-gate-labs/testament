#!/usr/bin/env python3
"""Prepare the Josephus pack for distribution under the Project Gutenberg License. Offline.

Testament keeps the Project Gutenberg attribution and ships the complete license.
The PG License requires (1.E.1) its notice sentence wherever the work is displayed, (1.E.4) the
full license to stay attached, and (1.E.6) access to the original plain text when a converted
format is distributed. This tool therefore:
  * prepends the 1.E.1 notice to every text resource of the pack,
  * adds the complete license as a resource of the same pack,
  * marks the pack redistributable, and
  * writes the original plain-text eBook and the license file beside the pack.
"""
import argparse
import base64
import hashlib
import json
import re
import shutil
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pack", type=Path)
    parser.add_argument("original", type=Path, help="original plain-text eBook (2848.txt)")
    parser.add_argument("license", type=Path, help="complete Project Gutenberg License text")
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    license_text = args.license.read_text(encoding="utf-8")
    for marker in ("THE FULL PROJECT GUTENBERG", "Section 1.", "1.E.1.", "1.F.6.", "Section 5."):
        if marker not in license_text:
            raise SystemExit(f"The license file is incomplete (missing {marker!r})")
    match = re.search(r"\n(\s+This eBook is for the use of anyone anywhere.*?using this eBook\.)\n", license_text, re.S)
    if not match:
        raise SystemExit("Could not find the 1.E.1 notice sentence in the license")
    notice = "\n".join(line.strip() for line in match.group(1).splitlines())
    if args.output.exists():
        raise SystemExit("Refusing to overwrite an existing output folder")
    args.output.mkdir(parents=True)
    pack = json.loads(args.pack.read_text(encoding="utf-8"))
    if pack.get("format") != "testament-resource-pack" or pack.get("version") != 2:
        raise SystemExit("Unsupported pack format")
    header = notice + "\n\nThe full Project Gutenberg License is included in this pack as \"Project Gutenberg License\".\n\n"

    def entry(manifest, text):
        payload = text.encode("utf-8")
        manifest = dict(manifest)
        manifest["sha256"] = hashlib.sha256(payload).hexdigest()
        return {"manifest": manifest, "size": len(payload), "data": base64.b64encode(payload).decode("ascii")}

    resources = []
    for item in pack["resources"]:
        manifest = dict(item["manifest"])
        text = base64.b64decode(item["data"]).decode("utf-8")
        manifest["license"] = "Public domain in the United States; distributed with the full Project Gutenberg License (included in this pack)."
        manifest["redistribution"] = "allowed"
        resources.append(entry(manifest, header + text))
    first = pack["resources"][0]["manifest"]
    license_manifest = dict(first)
    license_manifest.update({"id": "josephus-antiquities-license", "name": "Antiquities of the Jews — Project Gutenberg License",
                             "description": "The complete Project Gutenberg License that accompanies this eBook.",
                             "license": "Project Gutenberg License", "redistribution": "allowed"})
    license_manifest.pop("dependencies", None)
    resources.append(entry(license_manifest, license_text))
    pack["resources"] = resources
    pack["description"] = "The Antiquities of the Jews (Whiston), Project Gutenberg eBook #2848, with the full Project Gutenberg License."
    (args.output / "josephus-antiquities.tpack").write_text(json.dumps(pack, ensure_ascii=False, separators=(",", ":")), encoding="utf-8")
    shutil.copyfile(args.original, args.output / "2848.txt")
    shutil.copyfile(args.license, args.output / "PROJECT-GUTENBERG-LICENSE.txt")
    print(f"{len(resources)} resources; notice added to {len(resources) - 1}; license resource appended")


if __name__ == "__main__":
    main()
