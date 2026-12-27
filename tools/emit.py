"""Candidates of the recordings listed in a file, in the format of SVDRP DUPES."""
import sys
from pathlib import Path
import prototype as dupes
rs = dupes.load(Path(sys.argv[1])); ix = dupes.Index(rs)
byPath = {r.path[2:]: i for i, r in enumerate(rs)}
for line in open(sys.argv[2], encoding="utf-8", errors="surrogateescape"):
    path = line.rstrip("\n")
    print("== " + path)
    for score, cos, title, short, j in ix.candidates(byPath[path], 5):
        print("{:.3f} {:.3f} {} {}".format(score, cos, "-" if short is None else "{:.3f}".format(short), rs[j].path[2:]))
