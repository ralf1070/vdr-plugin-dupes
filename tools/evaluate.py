"""Pairs above the threshold within the same series family vs. across families."""
import sys, re
from pathlib import Path
import prototype as dupes
rs = dupes.load(Path(sys.argv[1])); ix = dupes.Index(rs)
pat = re.compile(sys.argv[2]); threshold = float(sys.argv[3])
fam = lambda r: "tatort" if "tatort" in (r.folder + r.title).lower() else ("aktex" if "Akte X" in r.folder else r.folder)
seen = set(); counts = {"same+": 0, "other+": 0, "sameTitleBelow": 0}
examples = {"other+": [], "sameTitleBelow": []}
for i, r in enumerate(rs):
    if not pat.search(r.folder): continue
    for s, cos, ti, sh, j in ix.candidates(i, 10):
        key = (min(i, j), max(i, j))
        if key in seen: continue
        seen.add(key)
        same = fam(r) == fam(rs[j])
        if s >= threshold:
            k = "same+" if same else "other+"
            counts[k] += 1
            if k == "other+": examples[k].append((s, cos, r, rs[j]))
        elif same and sh is not None and sh > 0.99:
            counts["sameTitleBelow"] += 1
            examples["sameTitleBelow"].append((s, cos, r, rs[j]))
print(counts)
for k, xs in examples.items():
    print("--", k)
    for s, cos, a, b in sorted(xs, key=lambda x: -x[0])[:12]:
        print(f"  {s:.2f} cos {cos:.2f}  {a.folder[-24:]:24} {a.name[:28]:28} | {b.folder[-24:]:24} {b.name[:28]}")
