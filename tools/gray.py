import sys, re, collections
from pathlib import Path
import prototype as dupes
rs = dupes.load(Path(sys.argv[1])); ix = dupes.Index(rs)
pat = re.compile(sys.argv[2])
lo, hi = float(sys.argv[3]), float(sys.argv[4])
hist = collections.Counter(); gray = []; seen = set()
for i, r in enumerate(rs):
    if not pat.search(r.folder): continue
    for s, cos, ti, sh, j in ix.candidates(i, 10):
        key = (min(i, j), max(i, j))
        if key in seen: continue
        seen.add(key)
        hist[min(int(s * 10), 9)] += 1
        if lo <= s < hi: gray.append((s, r, rs[j]))
print("Paare je Score-Zehntel:", [hist[k] for k in range(10)])
gray.sort(key=lambda g: g[0])
for s, a, b in gray:
    la = (a.short or a.title)[:44]; lb = (b.short or b.title)[:44]
    print(f"{s:.2f}  {a.folder[-22:]:22} {a.name[:30]:30} | {b.folder[-22:]:22} {b.name[:30]}")
    print(f"      {'':22} {la:30} | {'':22} {lb}")
