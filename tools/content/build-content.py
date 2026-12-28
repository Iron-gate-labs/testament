#!/usr/bin/env python3
"""Build every Testament database from the pinned source files. Offline; downloads nothing.

Reads resources/sources (checked against resources/SOURCES.tsv) and writes:
  data/scripture, data/datasets   databases used by a development build and by the test suite
  data/release                    the complete library that tools/assemble-release.py packages
"""
import argparse
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def run(script, *arguments):
    started = time.monotonic()
    result = subprocess.run([sys.executable, script, *map(str, arguments)], cwd=ROOT, text=True,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if result.returncode:
        raise SystemExit(f"{Path(script).name} failed:\n{result.stdout}")
    print(f"{Path(script).name}: done in {time.monotonic() - started:.1f} s", flush=True)


def importer(name):
    run(HERE / f"import_{name}.py")


def josephus():
    draft = ROOT / "data/release/josephus-draft.tpack"
    run(HERE / "build_josephus.py", draft)
    gutenberg = ROOT / "resources/sources/gutenberg"
    run(ROOT / "tools/prepare-josephus.py", draft, gutenberg / "2848.txt", gutenberg / "2848-LICENSE.txt",
        ROOT / "data/release/josephus")
    draft.unlink()


def main():
    argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter).parse_args()
    if any((ROOT / "data" / name).exists() for name in ("scripture", "datasets", "release")):
        raise SystemExit("Move or remove data/scripture, data/datasets and data/release before rebuilding.")
    run(HERE / "fetch-sources.py", "--check")
    for name in ("scripture", "datasets", "release"):
        (ROOT / "data" / name).mkdir(parents=True)
    importer("web")
    with ThreadPoolExecutor() as pool:
        jobs = [pool.submit(josephus), pool.submit(importer, "strongs"), pool.submit(importer, "openbible_atlas")]
        importer("asv")
        jobs += [pool.submit(importer, "openbible"), pool.submit(importer, "henry")]
        for name in ("ylt", "darby", "webster", "sblgnt", "oshb_reader", "segond", "vpl"):
            importer(name)
        jobs[1].result()
        importer("step_greek")
        for job in jobs:
            job.result()
    print("All databases built from the pinned sources.")


if __name__ == "__main__":
    main()
