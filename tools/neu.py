"""How the recordings in Neu/ match: best candidate, and title matches missed."""
import sys, re, random, collections
from pathlib import Path
import prototype as dupes
rs = dupes.load(Path(sys.argv[1])); ix = dupes.Index(rs)
threshold = float(sys.argv[2])
neu = [i for i, r in enumerate(rs) if r.folder == "Neu"]
byTitle = collections.defaultdict(list)
for j, r in enumerate(rs):
    byTitle[dupes.normalize(r.title).strip()].append(j)
stats = collections.Counter(); missed = []; gray = []; hits = []
for i in neu:
    r = rs[i]
    cands = ix.candidates(i, 10)
    above = [c for c in cands if c[0] >= threshold]
    where = lambda j: "Filme" if rs[j].folder.startswith("Filme") else ("Neu" if rs[j].folder == "Neu" else "sonst")
    if above:
        stats["Treffer in " + "+".join(sorted({where(c[4]) for c in above}))] += 1
        hits.append((r, above))
    else:
        stats["kein Treffer"] += 1
    for c in cands:
        if 0.2 <= c[0] < threshold:
            gray.append((c[0], c[1], r, rs[c[4]]))
    found = {c[4] for c in above}
    same = [j for j in byTitle[dupes.normalize(r.title).strip()] if j != i and j not in found and rs[j].folder.startswith("Filme")]
    for j in same:
        s = next((c for c in cands if c[4] == j), None)
        missed.append((s[0] if s else None, s[1] if s else None, r, rs[j]))
print(len(neu), "Aufnahmen in Neu:", dict(stats))
print("\n-- gleicher Titel in Filme, aber unter der Schwelle:", len(missed))
for s, cos, a, b in sorted(missed, key=lambda m: -(m[0] or 0))[:25]:
    print(f"  {'-' if s is None else f'{s:.2f}'} cos {'-' if cos is None else f'{cos:.2f}'}  {a.name[:30]:30} {a.short[:28]:28} | {b.folder[6:26]:20} {b.name[:26]:26} {b.short[:28]}")
print("\n-- Graubereich 0,2 bis Schwelle:", len(gray))
for s, cos, a, b in sorted(gray, key=lambda g: -g[0])[:20]:
    print(f"  {s:.2f} cos {cos:.2f}  {a.name[:30]:30} {a.short[:28]:28} | {b.folder[:20]:20} {b.name[:26]:26} {b.short[:28]}")
random.seed(1)
print("\n-- Stichprobe Treffer:")
for r, above in random.sample(hits, 12):
    s, cos, _, _, j = above[0]
    print(f"  {s:.2f} cos {cos:.2f}  {r.name[:30]:30} {r.short[:28]:28} | {rs[j].folder[:20]:20} {rs[j].name[:26]:26} {rs[j].short[:28]}")
