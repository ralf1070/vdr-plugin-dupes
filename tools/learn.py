#!/usr/bin/env python3
"""Learn the weights of the pair features from pairs labelled by the archive's structure.

Usage: learn.py DATA_DIR
"""

import random
import re
import sys
from collections import Counter
from pathlib import Path

import numpy as np

import prototype as dupes

FEATURES = ["cosine", "short", "shortMissing", "contained", "title", "titleLow",
            "sequel", "part", "yearDiff", "yearKnown", "cosShort", "cosYearDiff"]


def vector(f):
    short = f["short"] if f["short"] is not None else 0.0
    return [
        f["cosine"], short, float(f["short"] is None), float(f["contained"]), f["title"],
        float(f["titles"] and f["title"] < 0.2), float(f["sequel"]), float(f["part"]),
        float(f["yearDiff"]), float(f["yearKnown"]),
        f["cosine"] * short, f["cosine"] * float(f["yearDiff"]),
    ]


class Model:
    def __init__(self, weights):
        self.weights = weights

    def probability(self, f):
        x = np.array([1.0] + vector(f))
        return float(1 / (1 + np.exp(-x @ self.weights)))


def family(r):
    parts = r.folder.split("/")
    if parts[0] in ("Filme", "Neu"):
        return "FILM"
    if parts[0] == "Serien" and len(parts) >= 3:
        return re.sub(r"[:+].*$", "", parts[2]).strip()
    return r.folder


INDEX = None
CODE = re.compile(r"^%?(\d+x\d+|\d{1,3})\s+")


def code(r):
    match = CODE.match(r.name)
    return match.group(1) if r.edited and match else None


def nameKeys(r):
    """Ways the recording names its episode or film. For a series the title
    alone is the series' name, so it only counts for films."""
    keys = set()
    if r.edited:
        keys.add(CODE.sub("", r.name.lstrip("%")))
    if ": " in r.title:
        keys.add(r.title.split(": ", 1)[1])
    if family(r) == "FILM":
        keys.add(r.title)
    if r.short:
        keys.add(re.split(r",| [A-ZÄÖÜ][a-zäöü]+, | \(\d", r.short)[0])
    numbers = {"#part{}".format(r.part), "#sequel{}".format(r.sequel)}
    result = set()
    for k in keys:
        words = {t for t in dupes.labelTokens(k) if INDEX.labelDf[t] <= dupes.LABEL_MAX_DF}
        if words:
            result.add(frozenset(words | numbers))
    return result


def label(a, b):
    """1 duplicate, 0 not, None unknown."""
    fa, fb = family(a), family(b)
    if fa == fb and fa != "FILM" and code(a) and code(b):
        return 1 if code(a) == code(b) else 0          # different episodes of a series
    if not nameKeys(a) & nameKeys(b):
        return None
    if fa != fb:
        return 0                                       # same name, other series or film
    if not (a.edited or b.edited):
        return None                                    # neither has been sorted in yet
    if a.year and b.year and abs(a.year - b.year) > 1:
        return None                                    # maybe a remake
    return 1


def auc(scores, labels):
    order = np.argsort(scores)
    ranks = np.empty(len(scores))
    ranks[order] = np.arange(1, len(scores) + 1)
    pos = labels == 1
    return (ranks[pos].sum() - pos.sum() * (pos.sum() + 1) / 2) / (pos.sum() * (~pos).sum())


def best(scores, labels):
    """Threshold with the best F1, and precision/recall there."""
    result = (0, 0, 0, 0)
    for t in np.unique(np.round(scores, 3)):
        predicted = scores >= t
        tp = (predicted & (labels == 1)).sum()
        if not tp:
            continue
        p, r = tp / predicted.sum(), tp / (labels == 1).sum()
        f1 = 2 * p * r / (p + r)
        if f1 > result[0]:
            result = (f1, t, p, r)
    return result


def train(x, y, steps=3000, rate=0.5, l2=1e-3):
    x = np.hstack([np.ones((len(x), 1)), x])
    w = np.zeros(x.shape[1])
    weight = np.where(y == 1, 0.5 / (y == 1).mean(), 0.5 / (y == 0).mean())
    for _ in range(steps):
        p = 1 / (1 + np.exp(-x @ w))
        w -= rate * (x.T @ ((p - y) * weight) / len(y) + l2 * w)
    return w


def main():
    global INDEX
    recordings = dupes.load(Path(sys.argv[1]))
    index = INDEX = dupes.Index(recordings)
    rows = []
    seen = set()
    for i, r in enumerate(recordings):
        for _, _, _, _, j in index.candidates(i, 15):
            key = (min(i, j), max(i, j))
            if key in seen:
                continue
            seen.add(key)
            y = label(r, recordings[j])
            if y is not None:
                f = index.features(i, j)
                rows.append((family(r), vector(f), y, dupes.handScore(f)))
    kinds = Counter(y for _, _, y, _ in rows)
    print("{} labelled pairs: {} duplicates, {} not".format(len(rows), kinds[1], kinds[0]))

    families = sorted({fam for fam, _, _, _ in rows})
    random.seed(7)
    random.shuffle(families)
    test = set(families[: len(families) // 2])
    trainRows = [row for row in rows if row[0] not in test]
    testRows = [row for row in rows if row[0] in test]
    x = np.array([row[1] for row in trainRows])
    y = np.array([row[2] for row in trainRows])
    w = train(x, y)
    xt = np.array([row[1] for row in testRows])
    yt = np.array([row[2] for row in testRows])
    learned = 1 / (1 + np.exp(-(np.hstack([np.ones((len(xt), 1)), xt]) @ w)))
    hand = np.array([row[3] for row in testRows])
    print("test on {} pairs of other series ({} duplicates)".format(len(testRows), (yt == 1).sum()))
    for name, scores in (("hand-tuned", hand), ("learned", learned)):
        f1, t, p, r = best(scores, yt)
        print("  {:10}  AUC {:.3f}   best F1 {:.3f} at {:.2f}: precision {:.3f} recall {:.3f}".format(
            name, auc(scores, yt), f1, t, p, r))
    print("weights (trained on all labelled pairs):")
    w = train(np.array([row[1] for row in rows]), np.array([row[2] for row in rows]))
    for n, v in zip(["bias"] + FEATURES, w):
        print("  {:12} {:+.2f}".format(n, v))
    np.save(Path(sys.argv[1]) / "weights.npy", w)


if __name__ == "__main__":
    main()
